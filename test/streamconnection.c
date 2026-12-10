// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

/*
 * Runs a real ChiakiStreamConnection against a minimal fake console on
 * loopback: the Takion handshake, BIG -> BANG (ECDH), STREAMINFO, then the
 * idle (heartbeat) state the client stays in while it streams. The fake
 * console speaks the wire format with its own small protobuf writer, so the
 * client's parsing is exercised as it is against a real console.
 *
 * POSIX only: the tests rely on a connected UDP socket reporting ICMP port
 * unreachable as ECONNREFUSED, which is what happens when a console closes
 * its Remote Play ports in the middle of a stream.
 */

#include <munit.h>

#ifndef _WIN32

#include <chiaki/session.h>
#include <chiaki/streamconnection.h>
#include <chiaki/ecdh.h>
#include <chiaki/gkcrypt.h>
#include <chiaki/takion.h>
#include <chiaki/thread.h>
#include <chiaki/time.h>
#include <chiaki/random.h>
#include <chiaki/audio.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

// Takion wire constants (lib/src/takion.c)
#define T_PACKET_CONTROL 0
#define T_CHUNK_DATA 0
#define T_CHUNK_INIT 1
#define T_CHUNK_INIT_ACK 2
#define T_CHUNK_DATA_ACK 3
#define T_CHUNK_COOKIE 0xa
#define T_CHUNK_COOKIE_ACK 0xb
#define T_HEADER_SIZE 0x10
#define T_COOKIE_SIZE 0x20
#define T_STREAMS 0x64

// tkproto.TakionMessage (lib/protobuf/takion.proto)
#define PB_TYPE_BANG 1
#define PB_TYPE_HEARTBEAT 3
#define PB_TYPE_DISCONNECT 8
#define PB_TYPE_STREAMINFO 13

#define CONNECT_TIMEOUT_MS 10000
// How long the client may take to notice that the console is gone and return.
#define END_TIMEOUT_MS 5000
// Like a PS5: resend unacknowledged DATA every 200 ms, give up after 25 tries.
#define RESEND_INTERVAL_MS 200
#define RESEND_TRIES 25
// TAKION_DATA_HOLE_TIMEOUT_MS in lib/src/takion.c
#define DATA_HOLE_TIMEOUT_MS 2000

/* ---------------------------------------------------------------------------
 * Unaligned big-endian access
 */

static void put_u32(uint8_t *p, uint32_t v) { v = htonl(v); memcpy(p, &v, sizeof(v)); }
static void put_u16(uint8_t *p, uint16_t v) { v = htons(v); memcpy(p, &v, sizeof(v)); }
static uint32_t get_u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, sizeof(v)); return ntohl(v); }

/* ---------------------------------------------------------------------------
 * Minimal protobuf writer
 */

typedef struct
{
	uint8_t buf[512];
	size_t size;
} PB;

static void pb_raw_varint(PB *pb, uint64_t v)
{
	do
	{
		uint8_t b = v & 0x7f;
		v >>= 7;
		pb->buf[pb->size++] = b | (v ? 0x80 : 0);
	} while(v);
}

static void pb_varint(PB *pb, uint32_t field, uint64_t v)
{
	pb_raw_varint(pb, (field << 3) | 0);
	pb_raw_varint(pb, v);
}

static void pb_bytes(PB *pb, uint32_t field, const void *data, size_t size)
{
	pb_raw_varint(pb, (field << 3) | 2);
	pb_raw_varint(pb, size);
	memcpy(pb->buf + pb->size, data, size);
	pb->size += size;
}

/* ---------------------------------------------------------------------------
 * Log capture
 */

typedef struct
{
	atomic_uint send_raw_failed; // "Takion failed to send raw"
	atomic_uint recv_failed;     // "Takion recv failed"
	bool print;
} LogStats;

static void log_cb(ChiakiLogLevel level, const char *msg, void *user)
{
	LogStats *stats = user;
	if(strstr(msg, "Takion failed to send raw"))
		atomic_fetch_add(&stats->send_raw_failed, 1);
	if(strstr(msg, "Takion recv failed"))
		atomic_fetch_add(&stats->recv_failed, 1);
	if(stats->print)
		fprintf(stderr, "[client %c] %s\n", chiaki_log_level_char(level), msg);
}

/* ---------------------------------------------------------------------------
 * Fake console
 */

typedef enum
{
	CONSOLE_STAGE_FULL,           // handshake, BANG, STREAMINFO, then serve
	CONSOLE_STAGE_STOP_AFTER_BANG, // handshake and BANG only, then serve
	CONSOLE_STAGE_REFUSE           // no console: its port is closed from the start
} ConsoleStage;

typedef struct
{
	chiaki_socket_t sock;
	ChiakiSession *session; // the client, for its handshake key and ECDH public key
	ChiakiLog *log;
	ConsoleStage stage;

	uint32_t tag_local;  // also the console's initial DATA seq num
	uint32_t tag_remote; // the client's tag
	uint32_t seq_num_local;
	uint64_t key_pos_local;
	ChiakiECDH ecdh;
	ChiakiGKCrypt *gkcrypt_local; // index 3, the client's remote crypt

	ChiakiThread thread;
	atomic_bool stop;
	atomic_bool vanish;          // close the socket: the client then gets ECONNREFUSED
	atomic_bool send_disconnect; // send a DISCONNECT message once
	atomic_bool ready;           // handshake done and STREAMINFO (or BANG) sent
	atomic_uint data_received;

	atomic_uint lose_data;       // skip this many seq nums, as if the console had given up on them
	atomic_bool send_heartbeat;  // send a HEARTBEAT message once
	atomic_bool resend_last;     // resend the last DATA once more, as if our ack was lost
	atomic_uint acks_received;   // DATA_ACKs from the client
	atomic_uint last_ack;        // the seq num of the last one
	atomic_bool hold_next_data;  // the next DATA is delayed on the way: release_held sends it
	atomic_bool release_held;    // send the delayed DATA now
	atomic_bool pause_resend;    // resends are lost on the way (until release_held)

	// The delayed DATA (console thread only)
	uint8_t held_data[1500];
	size_t held_data_size;

	// The last DATA sent, resent until the client acknowledges it (console thread only)
	uint8_t last_data[1500];
	size_t last_data_size;
	uint32_t last_data_seq_num;
	uint64_t last_data_sent_ms;
	unsigned int last_data_tries;
} Console;

static void write_header(uint8_t *buf, uint32_t tag, uint32_t key_pos, uint8_t chunk_type, uint8_t chunk_flags, size_t payload_size)
{
	buf[0] = T_PACKET_CONTROL;
	put_u32(buf + 1, tag);
	memset(buf + 5, 0, 4); // gmac
	put_u32(buf + 9, key_pos);
	buf[0xd] = chunk_type;
	buf[0xe] = chunk_flags;
	put_u16(buf + 0xf, (uint16_t)(payload_size + 4));
}

static void console_send(Console *c, uint8_t *buf, size_t size, uint32_t key_pos)
{
	if(c->gkcrypt_local)
		munit_assert_int(chiaki_takion_packet_mac(c->gkcrypt_local, buf, size, key_pos, NULL, NULL), ==, CHIAKI_ERR_SUCCESS);
	ssize_t r = send(c->sock, buf, size, 0);
	(void)r;
}

static uint32_t console_next_key_pos(Console *c, size_t size)
{
	if(!c->gkcrypt_local)
		return 0;
	uint32_t key_pos = (uint32_t)c->key_pos_local;
	c->key_pos_local += size + size % CHIAKI_GKCRYPT_BLOCK_SIZE;
	return key_pos;
}

static void console_send_data(Console *c, const PB *pb)
{
	uint8_t buf[1 + T_HEADER_SIZE + 9 + sizeof(pb->buf)];
	size_t payload_size = 9 + pb->size;
	uint32_t key_pos = console_next_key_pos(c, pb->size);
	write_header(buf, c->tag_remote, key_pos, T_CHUNK_DATA, 1, payload_size);
	uint8_t *payload = buf + 1 + T_HEADER_SIZE;
	c->seq_num_local += atomic_exchange(&c->lose_data, 0);
	uint32_t seq_num = c->seq_num_local++;
	put_u32(payload + 0, seq_num);
	put_u16(payload + 4, 1); // channel
	put_u16(payload + 6, 0);
	payload[8] = CHIAKI_TAKION_MESSAGE_DATA_TYPE_PROTOBUF;
	memcpy(payload + 9, pb->buf, pb->size);
	size_t size = 1 + T_HEADER_SIZE + payload_size;

	if(atomic_exchange(&c->hold_next_data, false))
	{
		// Sent, but it arrives only when the test releases it. Its resends are
		// lost, so it is not tracked as last_data.
		if(c->gkcrypt_local)
			munit_assert_int(chiaki_takion_packet_mac(c->gkcrypt_local, buf, size, key_pos, NULL, NULL), ==, CHIAKI_ERR_SUCCESS);
		munit_assert_size(size, <=, sizeof(c->held_data));
		memcpy(c->held_data, buf, size);
		c->held_data_size = size;
		return;
	}

	console_send(c, buf, size, key_pos);

	munit_assert_size(size, <=, sizeof(c->last_data));
	memcpy(c->last_data, buf, size); // with its MAC
	c->last_data_size = size;
	c->last_data_seq_num = seq_num;
	c->last_data_sent_ms = chiaki_time_now_monotonic_ms();
	c->last_data_tries = 0;
}

static void console_resend_data(Console *c)
{
	if(!c->last_data_size)
		return;
	ssize_t r = send(c->sock, c->last_data, c->last_data_size, 0);
	(void)r;
	c->last_data_sent_ms = chiaki_time_now_monotonic_ms();
	c->last_data_tries++;
}

static bool console_last_data_acked(Console *c)
{
	return atomic_load(&c->acks_received) > 0
		&& !chiaki_seq_num_32_lt((ChiakiSeqNum32)atomic_load(&c->last_ack), c->last_data_seq_num);
}

static void console_send_heartbeat(Console *c)
{
	PB msg = { 0 };
	pb_varint(&msg, 1, PB_TYPE_HEARTBEAT);
	console_send_data(c, &msg);
}

static void console_send_data_ack(Console *c, uint32_t seq_num)
{
	uint8_t buf[1 + T_HEADER_SIZE + 0xc];
	uint32_t key_pos = console_next_key_pos(c, sizeof(buf));
	write_header(buf, c->tag_remote, key_pos, T_CHUNK_DATA_ACK, 0, 0xc);
	uint8_t *payload = buf + 1 + T_HEADER_SIZE;
	put_u32(payload + 0, seq_num);
	put_u32(payload + 4, 0x19000);
	put_u16(payload + 8, 0);
	put_u16(payload + 0xa, 0);
	console_send(c, buf, sizeof(buf), key_pos);
}

static void console_send_bang(Console *c)
{
	uint8_t pub[128], sig[32];
	size_t pub_size = sizeof(pub), sig_size = sizeof(sig);
	munit_assert_int(chiaki_ecdh_get_local_pub_key(&c->ecdh, pub, &pub_size, c->session->handshake_key, sig, &sig_size), ==, CHIAKI_ERR_SUCCESS);

	// The console's half of the key exchange. A real console reads the client's
	// key from BIG; the test takes it from the client directly.
	uint8_t client_pub[128], client_sig[32];
	size_t client_pub_size = sizeof(client_pub), client_sig_size = sizeof(client_sig);
	munit_assert_int(chiaki_ecdh_get_local_pub_key(&c->session->ecdh, client_pub, &client_pub_size, c->session->handshake_key, client_sig, &client_sig_size), ==, CHIAKI_ERR_SUCCESS);
	uint8_t secret[CHIAKI_ECDH_SECRET_SIZE];
	munit_assert_int(chiaki_ecdh_derive_secret(&c->ecdh, secret, client_pub, client_pub_size, c->session->handshake_key, client_sig, client_sig_size), ==, CHIAKI_ERR_SUCCESS);

	PB bang = { 0 };
	pb_varint(&bang, 1, 1);               // server_version
	pb_varint(&bang, 2, 1);               // token
	pb_varint(&bang, 3, 1);               // encrypted_key_accepted
	pb_varint(&bang, 4, 1);               // version_accepted
	pb_bytes(&bang, 5, "", 0);            // session_key
	pb_bytes(&bang, 8, pub, pub_size);    // ecdh_pub_key
	pb_bytes(&bang, 9, sig, sig_size);    // ecdh_sig
	PB msg = { 0 };
	pb_varint(&msg, 1, PB_TYPE_BANG);
	pb_bytes(&msg, 3, bang.buf, bang.size);
	console_send_data(c, &msg); // sent before the client has keys: no MAC

	c->gkcrypt_local = chiaki_gkcrypt_new(c->log, CHIAKI_GKCRYPT_KEY_BUF_BLOCKS_DEFAULT, 3, c->session->handshake_key, secret);
	munit_assert_not_null(c->gkcrypt_local);
}

static void console_send_streaminfo(Console *c)
{
	static const uint8_t video_header[] = { 0, 0, 0, 1, 0x67, 0x4d, 0x40, 0x32, 0, 0, 0, 1, 0x68, 0xee };
	uint8_t audio_header[CHIAKI_AUDIO_HEADER_SIZE] = { 2, 16, 0, 0, 0xbb, 0x80, 0, 0, 1, 0xe0, 0, 0, 0, 0 };

	PB resolution = { 0 };
	pb_varint(&resolution, 1, 1280);
	pb_varint(&resolution, 2, 720);
	pb_bytes(&resolution, 3, video_header, sizeof(video_header));
	PB info = { 0 };
	pb_bytes(&info, 1, resolution.buf, resolution.size);
	pb_bytes(&info, 2, audio_header, sizeof(audio_header));
	PB msg = { 0 };
	pb_varint(&msg, 1, PB_TYPE_STREAMINFO);
	pb_bytes(&msg, 15, info.buf, info.size);
	console_send_data(c, &msg);
}

static void console_send_disconnect(Console *c)
{
	PB disconnect = { 0 };
	static const char reason[] = "Server shutting down";
	pb_bytes(&disconnect, 1, reason, strlen(reason));
	PB msg = { 0 };
	pb_varint(&msg, 1, PB_TYPE_DISCONNECT);
	pb_bytes(&msg, 10, disconnect.buf, disconnect.size);
	console_send_data(c, &msg);
}

/** Receives one packet. Returns its CONTROL chunk type, or -1 for none or another packet type. */
static int console_recv(Console *c, uint8_t *buf, size_t *size, int timeout_ms)
{
	struct pollfd pfd = { .fd = c->sock, .events = POLLIN };
	if(poll(&pfd, 1, timeout_ms) <= 0)
		return -1;
	ssize_t r = recv(c->sock, buf, *size, 0);
	if(r < 1 + T_HEADER_SIZE || buf[0] != T_PACKET_CONTROL)
		return -1;
	*size = (size_t)r;
	if(buf[0xd] == T_CHUNK_DATA && r >= 1 + T_HEADER_SIZE + 4)
	{
		// Acknowledge every DATA so the client never retransmits.
		atomic_fetch_add(&c->data_received, 1);
		console_send_data_ack(c, get_u32(buf + 1 + T_HEADER_SIZE));
	}
	else if(buf[0xd] == T_CHUNK_DATA_ACK && r >= 1 + T_HEADER_SIZE + 4)
	{
		atomic_store(&c->last_ack, get_u32(buf + 1 + T_HEADER_SIZE));
		atomic_fetch_add(&c->acks_received, 1);
	}
	return buf[0xd];
}

static bool console_expect(Console *c, int chunk_type, uint8_t *buf, size_t *size)
{
	uint64_t deadline = chiaki_time_now_monotonic_ms() + CONNECT_TIMEOUT_MS;
	size_t cap = *size;
	while(chiaki_time_now_monotonic_ms() < deadline && !atomic_load(&c->stop))
	{
		*size = cap;
		if(console_recv(c, buf, size, 100) == chunk_type)
			return true;
	}
	return false;
}

static void *console_thread_func(void *user)
{
	Console *c = user;
	uint8_t buf[1500];
	size_t size = sizeof(buf);

	if(c->stage == CONSOLE_STAGE_REFUSE)
	{
		close(c->sock);
		c->sock = -1;
		return NULL;
	}

	// INIT -> INIT_ACK
	if(!console_expect(c, T_CHUNK_INIT, buf, &size))
		return NULL;
	c->tag_remote = get_u32(buf + 1 + T_HEADER_SIZE);
	uint8_t ack[1 + T_HEADER_SIZE + 0x10 + T_COOKIE_SIZE];
	write_header(ack, c->tag_remote, 0, T_CHUNK_INIT_ACK, 0, 0x10 + T_COOKIE_SIZE);
	uint8_t *pl = ack + 1 + T_HEADER_SIZE;
	put_u32(pl + 0, c->tag_local);
	put_u32(pl + 4, 0x19000);
	put_u16(pl + 8, T_STREAMS);
	put_u16(pl + 0xa, T_STREAMS);
	put_u32(pl + 0xc, c->tag_local);
	memset(pl + 0x10, 0x42, T_COOKIE_SIZE);
	console_send(c, ack, sizeof(ack), 0);

	// COOKIE -> COOKIE_ACK
	size = sizeof(buf);
	if(!console_expect(c, T_CHUNK_COOKIE, buf, &size))
		return NULL;
	uint8_t cookie_ack[1 + T_HEADER_SIZE];
	write_header(cookie_ack, c->tag_remote, 0, T_CHUNK_COOKIE_ACK, 0, 0);
	console_send(c, cookie_ack, sizeof(cookie_ack), 0);

	// BIG -> BANG, STREAMINFO
	size = sizeof(buf);
	if(!console_expect(c, T_CHUNK_DATA, buf, &size))
		return NULL;
	console_send_bang(c);
	if(c->stage == CONSOLE_STAGE_FULL)
		console_send_streaminfo(c);
	atomic_store(&c->ready, true);

	// Serve (acknowledge DATA) until told otherwise.
	while(!atomic_load(&c->stop))
	{
		if(atomic_load(&c->vanish))
		{
			// The console closes its Remote Play port: from now on the kernel
			// answers the client's packets with ICMP port unreachable.
			close(c->sock);
			c->sock = -1;
			return NULL;
		}
		if(atomic_exchange(&c->send_disconnect, false))
			console_send_disconnect(c);
		if(atomic_exchange(&c->send_heartbeat, false))
			console_send_heartbeat(c);
		if(atomic_exchange(&c->release_held, false) && c->held_data_size)
		{
			ssize_t r = send(c->sock, c->held_data, c->held_data_size, 0);
			(void)r;
			c->held_data_size = 0;
			atomic_store(&c->pause_resend, false);
		}
		if(atomic_exchange(&c->resend_last, false))
			console_resend_data(c);
		else if(!atomic_load(&c->pause_resend) && !console_last_data_acked(c) && c->last_data_tries < RESEND_TRIES
				&& chiaki_time_now_monotonic_ms() - c->last_data_sent_ms >= RESEND_INTERVAL_MS)
			console_resend_data(c);
		size = sizeof(buf);
		console_recv(c, buf, &size, 20);
	}
	return NULL;
}

/* ---------------------------------------------------------------------------
 * Client under test
 */

typedef struct
{
	ChiakiSession session;
	ChiakiLog log;
	LogStats log_stats;
	chiaki_socket_t sock;

	ChiakiThread thread;
	ChiakiMutex mutex;
	ChiakiCond cond;
	bool connected;
	bool done;
	ChiakiErrorCode result;
	uint64_t done_ms;
} Client;

static void event_cb(ChiakiEvent *event, void *user)
{
	Client *client = user;
	if(event->type != CHIAKI_EVENT_CONNECTED)
		return;
	chiaki_mutex_lock(&client->mutex);
	client->connected = true;
	chiaki_mutex_unlock(&client->mutex);
	chiaki_cond_signal(&client->cond);
}

static void *client_thread_func(void *user)
{
	Client *client = user;
	ChiakiErrorCode err = chiaki_stream_connection_run(&client->session.stream_connection, &client->sock);
	chiaki_mutex_lock(&client->mutex);
	client->result = err;
	client->done = true;
	client->done_ms = chiaki_time_now_monotonic_ms();
	chiaki_mutex_unlock(&client->mutex);
	chiaki_cond_signal(&client->cond);
	return NULL;
}

static bool pred_connected(void *user) { return ((Client *)user)->connected || ((Client *)user)->done; }
static bool pred_done(void *user) { return ((Client *)user)->done; }

typedef struct
{
	Client client;
	Console console;
} Fixture;

static chiaki_socket_t udp_loopback_socket(struct sockaddr_in *addr)
{
	chiaki_socket_t sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_int(sock, >=, 0);
	memset(addr, 0, sizeof(*addr));
	addr->sin_family = AF_INET;
	addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	munit_assert_int(bind(sock, (struct sockaddr *)addr, sizeof(*addr)), ==, 0);
	socklen_t len = sizeof(*addr);
	munit_assert_int(getsockname(sock, (struct sockaddr *)addr, &len), ==, 0);
	return sock;
}

static void *fixture_setup(ConsoleStage stage)
{
	Fixture *f = calloc(1, sizeof(Fixture));
	munit_assert_not_null(f);
	Client *client = &f->client;
	Console *console = &f->console;

	client->log_stats.print = getenv("CHIAKI_TEST_VERBOSE") != NULL;
	chiaki_log_init(&client->log, CHIAKI_LOG_ALL & ~CHIAKI_LOG_VERBOSE, log_cb, &client->log_stats);
	chiaki_mutex_init(&client->mutex, false);
	chiaki_cond_init(&client->cond);

	ChiakiConnectInfo info;
	memset(&info, 0, sizeof(info));
	info.ps5 = true;
	info.host = "127.0.0.1";
	info.video_profile.width = 1280;
	info.video_profile.height = 720;
	info.video_profile.max_fps = 60;
	info.video_profile.bitrate = 10000;
	info.video_profile.codec = CHIAKI_CODEC_H264;
	munit_assert_int(chiaki_session_init(&client->session, &info, &client->log), ==, CHIAKI_ERR_SUCCESS);
	chiaki_session_set_event_cb(&client->session, event_cb, client);

	// What the session thread does before it runs the stream connection.
	client->session.mtu_in = 1454;
	client->session.mtu_out = 1454;
	client->session.rtt_us = 1000;
	client->session.dontfrag = false;
	munit_assert_int(chiaki_random_bytes_crypt(client->session.handshake_key, sizeof(client->session.handshake_key)), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_ecdh_init(&client->session.ecdh), ==, CHIAKI_ERR_SUCCESS);

	// A connected socket pair, like the one hole punching hands over.
	struct sockaddr_in client_addr, console_addr;
	client->sock = udp_loopback_socket(&client_addr);
	console->sock = udp_loopback_socket(&console_addr);
	munit_assert_int(connect(client->sock, (struct sockaddr *)&console_addr, sizeof(console_addr)), ==, 0);
	munit_assert_int(connect(console->sock, (struct sockaddr *)&client_addr, sizeof(client_addr)), ==, 0);

	console->session = &client->session;
	console->log = &client->log;
	console->stage = stage;
	console->tag_local = 0x1000 + (munit_rand_uint32() & 0xffff);
	console->seq_num_local = console->tag_local;
	munit_assert_int(chiaki_ecdh_init(&console->ecdh), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_thread_create(&console->thread, console_thread_func, console), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_thread_create(&client->thread, client_thread_func, client), ==, CHIAKI_ERR_SUCCESS);
	return f;
}

static void *setup_streaming(const MunitParameter params[], void *user_data)
{
	(void)params; (void)user_data;
	return fixture_setup(CONSOLE_STAGE_FULL);
}

static void *setup_until_bang(const MunitParameter params[], void *user_data)
{
	(void)params; (void)user_data;
	return fixture_setup(CONSOLE_STAGE_STOP_AFTER_BANG);
}

static void *setup_refuse(const MunitParameter params[], void *user_data)
{
	(void)params; (void)user_data;
	return fixture_setup(CONSOLE_STAGE_REFUSE);
}

/** Waits for the stream connection to return, stopping it if it does not on its own. */
static bool client_wait_done(Client *client, uint64_t timeout_ms)
{
	chiaki_mutex_lock(&client->mutex);
	chiaki_cond_timedwait_pred(&client->cond, &client->mutex, timeout_ms, pred_done, client);
	bool done = client->done;
	chiaki_mutex_unlock(&client->mutex);
	if(!done)
	{
		chiaki_stream_connection_stop(&client->session.stream_connection);
		chiaki_mutex_lock(&client->mutex);
		chiaki_cond_timedwait_pred(&client->cond, &client->mutex, CONNECT_TIMEOUT_MS, pred_done, client);
		chiaki_mutex_unlock(&client->mutex);
	}
	return done;
}

static void fixture_tear_down(void *data)
{
	Fixture *f = data;
	Client *client = &f->client;
	Console *console = &f->console;
	client_wait_done(client, 0);
	chiaki_thread_join(&client->thread, NULL);
	atomic_store(&console->stop, true);
	chiaki_thread_join(&console->thread, NULL);
	if(console->sock >= 0)
		close(console->sock);
	chiaki_gkcrypt_free(console->gkcrypt_local);
	chiaki_ecdh_fini(&console->ecdh);
	chiaki_ecdh_fini(&client->session.ecdh);
	chiaki_session_fini(&client->session);
	chiaki_cond_fini(&client->cond);
	chiaki_mutex_fini(&client->mutex);
	free(f);
}

static void client_wait_connected(Client *client)
{
	chiaki_mutex_lock(&client->mutex);
	chiaki_cond_timedwait_pred(&client->cond, &client->mutex, CONNECT_TIMEOUT_MS, pred_connected, client);
	bool connected = client->connected;
	chiaki_mutex_unlock(&client->mutex);
	munit_assert_true(connected);
}

/* ---------------------------------------------------------------------------
 * Tests
 */

/** The fake console is good enough to stream: stopping is a clean cancel. */
static MunitResult test_stop(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);
	chiaki_stream_connection_stop(&f->client.session.stream_connection);
	munit_assert_true(client_wait_done(&f->client, END_TIMEOUT_MS));
	munit_assert_int(f->client.result, ==, CHIAKI_ERR_CANCELED);
	return MUNIT_OK;
}

/** A console that says goodbye ends the stream as remotely disconnected. */
static MunitResult test_remote_disconnect(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);
	atomic_store(&f->console.send_disconnect, true);
	munit_assert_true(client_wait_done(&f->client, END_TIMEOUT_MS));
	munit_assert_int(f->client.result, ==, CHIAKI_ERR_DISCONNECTED);
	munit_assert_string_equal(f->client.session.stream_connection.remote_disconnect_reason, "Server shutting down");
	return MUNIT_OK;
}

/**
 * A console that disappears while streaming (its Remote Play ports close, or
 * the NAT mapping is gone and the router rejects) ends Takion's receive
 * thread with ECONNREFUSED. The stream connection must end too, instead of
 * sending heartbeats on a closed socket forever.
 */
static MunitResult test_console_vanishes_while_streaming(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);
	uint64_t vanished_ms = chiaki_time_now_monotonic_ms();
	atomic_store(&f->console.vanish, true);

	bool ended = client_wait_done(&f->client, END_TIMEOUT_MS);
	munit_logf(MUNIT_LOG_INFO, "ended on its own: %s after %llu ms; \"Takion failed to send raw\" logged %u times",
			ended ? "yes" : "no",
			(unsigned long long)(f->client.done_ms - vanished_ms),
			atomic_load(&f->client.log_stats.send_raw_failed));
	munit_assert_uint(atomic_load(&f->client.log_stats.recv_failed), >=, 1);
	munit_assert_true(ended);
	munit_assert_int(f->client.result, !=, CHIAKI_ERR_SUCCESS);
	munit_assert_int(f->client.result, !=, CHIAKI_ERR_CANCELED);
	return MUNIT_OK;
}

/** The same before STREAMINFO: the client must not wait for a message that cannot come. */
static MunitResult test_console_vanishes_before_streaminfo(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	uint64_t deadline = chiaki_time_now_monotonic_ms() + CONNECT_TIMEOUT_MS;
	while(!atomic_load(&f->console.ready) && chiaki_time_now_monotonic_ms() < deadline)
		usleep(10 * 1000);
	munit_assert_true(atomic_load(&f->console.ready));
	uint64_t vanished_ms = chiaki_time_now_monotonic_ms();
	atomic_store(&f->console.vanish, true);

	// Without a reaction to the lost Takion it ends only by the streaminfo timeout.
	munit_assert_true(client_wait_done(&f->client, END_TIMEOUT_MS));
	munit_logf(MUNIT_LOG_INFO, "ended after %llu ms", (unsigned long long)(f->client.done_ms - vanished_ms));
	munit_assert_int(f->client.result, !=, CHIAKI_ERR_SUCCESS);
	munit_assert_int(f->client.result, !=, CHIAKI_ERR_CANCELED);
	munit_assert_uint64(f->client.done_ms - vanished_ms, <, 2000);
	return MUNIT_OK;
}

static void wait_console_acked(Console *c, unsigned int acks_before)
{
	uint64_t deadline = chiaki_time_now_monotonic_ms() + 1000;
	while(atomic_load(&c->acks_received) <= acks_before && chiaki_time_now_monotonic_ms() < deadline)
		usleep(10 * 1000);
	munit_assert_uint(atomic_load(&c->acks_received), >, acks_before);
}

/**
 * The console gave up on a DATA packet (it resent it until its retry limit
 * while the path was down) and goes on with the next ones. The client must not
 * wait for the lost packet forever: everything after it, here a DISCONNECT,
 * would never be delivered or acknowledged.
 */
static MunitResult test_lost_data(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);
	uint64_t start_ms = chiaki_time_now_monotonic_ms();
	atomic_store(&f->console.lose_data, 1);
	atomic_store(&f->console.send_disconnect, true);

	bool ended = client_wait_done(&f->client, END_TIMEOUT_MS);
	munit_logf(MUNIT_LOG_INFO, "DISCONNECT delivered: %s after %llu ms", ended ? "yes" : "no",
			(unsigned long long)(f->client.done_ms - start_ms));
	munit_assert_true(ended);
	munit_assert_int(f->client.result, ==, CHIAKI_ERR_DISCONNECTED);
	return MUNIT_OK;
}

/** The same after a longer outage: the next packet is beyond the reorder window. */
static MunitResult test_lost_data_burst(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);
	uint64_t start_ms = chiaki_time_now_monotonic_ms();
	atomic_store(&f->console.lose_data, 40);
	atomic_store(&f->console.send_disconnect, true);

	bool ended = client_wait_done(&f->client, END_TIMEOUT_MS);
	munit_logf(MUNIT_LOG_INFO, "DISCONNECT delivered: %s after %llu ms", ended ? "yes" : "no",
			(unsigned long long)(f->client.done_ms - start_ms));
	munit_assert_true(ended);
	munit_assert_int(f->client.result, ==, CHIAKI_ERR_DISCONNECTED);
	return MUNIT_OK;
}

/**
 * A missing packet that arrives late, after the queue has been stuck for the
 * hole timeout, must be delivered, not skipped as if it had been lost: here
 * the console's DISCONNECT is delayed on the way, the next packet arrives
 * before it, and then nothing arrives for longer than the timeout.
 */
static MunitResult test_late_data_delivered(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);
	atomic_store(&f->console.pause_resend, true);
	atomic_store(&f->console.hold_next_data, true);
	atomic_store(&f->console.send_disconnect, true);
	atomic_store(&f->console.send_heartbeat, true);

	usleep((DATA_HOLE_TIMEOUT_MS + 500) * 1000);
	munit_assert_false(atomic_load(&f->console.hold_next_data));
	uint64_t start_ms = chiaki_time_now_monotonic_ms();
	atomic_store(&f->console.release_held, true);

	bool ended = client_wait_done(&f->client, END_TIMEOUT_MS);
	munit_logf(MUNIT_LOG_INFO, "DISCONNECT delivered: %s after %llu ms", ended ? "yes" : "no",
			(unsigned long long)(f->client.done_ms - start_ms));
	munit_assert_true(ended);
	munit_assert_int(f->client.result, ==, CHIAKI_ERR_DISCONNECTED);
	return MUNIT_OK;
}

/** A DATA packet received again (our ack was lost) is acknowledged again, so the console stops resending it. */
static MunitResult test_duplicate_data_acked(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	client_wait_connected(&f->client);

	unsigned int acks = atomic_load(&f->console.acks_received);
	atomic_store(&f->console.send_heartbeat, true);
	wait_console_acked(&f->console, acks);
	uint32_t acked = atomic_load(&f->console.last_ack);

	acks = atomic_load(&f->console.acks_received);
	atomic_store(&f->console.resend_last, true);
	wait_console_acked(&f->console, acks);
	munit_assert_uint32(atomic_load(&f->console.last_ack), ==, acked);
	return MUNIT_OK;
}

/** A console that refuses the Takion handshake fails the stream connection at once, as an error. */
static MunitResult test_console_refuses_handshake(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	uint64_t start_ms = chiaki_time_now_monotonic_ms();
	munit_assert_true(client_wait_done(&f->client, END_TIMEOUT_MS + 1000));
	munit_logf(MUNIT_LOG_INFO, "ended after %llu ms", (unsigned long long)(f->client.done_ms - start_ms));
	munit_assert_int(f->client.result, !=, CHIAKI_ERR_SUCCESS);
	munit_assert_int(f->client.result, !=, CHIAKI_ERR_CANCELED);
	munit_assert_false(f->client.connected);
	munit_assert_uint64(f->client.done_ms - start_ms, <, 2000);
	return MUNIT_OK;
}

MunitTest tests_stream_connection[] = {
	{ "/stop", test_stop, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/remote_disconnect", test_remote_disconnect, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/console_vanishes_while_streaming", test_console_vanishes_while_streaming, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/console_vanishes_before_streaminfo", test_console_vanishes_before_streaminfo, setup_until_bang, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/console_refuses_handshake", test_console_refuses_handshake, setup_refuse, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/lost_data", test_lost_data, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/lost_data_burst", test_lost_data_burst, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/late_data_delivered", test_late_data_delivered, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/duplicate_data_acked", test_duplicate_data_acked, setup_streaming, fixture_tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

#endif
