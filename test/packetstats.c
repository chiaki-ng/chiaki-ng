// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/packetstats.h>
#include <chiaki/thread.h>

#include <stdint.h>

static MunitResult test_packet_stats_empty(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ChiakiPacketStats stats;
	ChiakiErrorCode err = chiaki_packet_stats_init(&stats);
	munit_assert_int(err, ==, CHIAKI_ERR_SUCCESS);

	uint64_t received = 999;
	uint64_t lost = 999;
	chiaki_packet_stats_get(&stats, false, &received, &lost);
	munit_assert_uint64(received, ==, 0);
	munit_assert_uint64(lost, ==, 0);

	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 0);
	munit_assert_uint64(lost, ==, 0);

	chiaki_packet_stats_fini(&stats);
	return MUNIT_OK;
}

static MunitResult test_packet_stats_first_packet_init(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ChiakiPacketStats stats;
	uint64_t received = 0;
	uint64_t lost = 0;

	// Starting at an arbitrary non-zero sequence number must not report seq_num lost packets
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_seq(&stats, 12345);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 1);
	munit_assert_uint64(lost, ==, 0);

	// Subsequent interval with no packets reports 0 received, 0 lost
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 0);
	munit_assert_uint64(lost, ==, 0);

	// Subsequent interval with 1 lost packet (12347 skipped)
	chiaki_packet_stats_push_seq(&stats, 12346);
	chiaki_packet_stats_push_seq(&stats, 12348);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 2);
	munit_assert_uint64(lost, ==, 1);
	chiaki_packet_stats_fini(&stats);

	// Starting at sequence number 0 must wrap seq_min cleanly to 65535
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_seq(&stats, 0);
	chiaki_packet_stats_get(&stats, false, &received, &lost);
	munit_assert_uint64(received, ==, 1);
	munit_assert_uint64(lost, ==, 0);

	chiaki_packet_stats_push_seq(&stats, 1);
	chiaki_packet_stats_push_seq(&stats, 3); // 2 skipped
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 3);
	munit_assert_uint64(lost, ==, 1);
	chiaki_packet_stats_fini(&stats);

	// Starting at 65535 and immediately wrapping to 0
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_seq(&stats, 65535);
	chiaki_packet_stats_push_seq(&stats, 0);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 2);
	munit_assert_uint64(lost, ==, 0);
	chiaki_packet_stats_fini(&stats);

	return MUNIT_OK;
}

static MunitResult test_packet_stats_wraparound(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ChiakiPacketStats stats;
	uint64_t received = 0;
	uint64_t lost = 0;

	// Clean wraparound from 65530 -> 5 (11 packets: 65531..65535, 0..5)
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_seq(&stats, 65530);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 1);
	munit_assert_uint64(lost, ==, 0);

	for(uint32_t i = 1; i <= 11; i++)
		chiaki_packet_stats_push_seq(&stats, (ChiakiSeqNum16)(65530 + i));

	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 11);
	munit_assert_uint64(lost, ==, 0);
	chiaki_packet_stats_fini(&stats);

	// Wraparound from 65530 -> 5 with 4 packets lost
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_seq(&stats, 65530);
	chiaki_packet_stats_get(&stats, true, &received, &lost);

	static const ChiakiSeqNum16 seqs_with_loss[] = { 65531, 65532, 65535, 0, 2, 4, 5 };
	for(size_t i = 0; i < sizeof(seqs_with_loss) / sizeof(seqs_with_loss[0]); i++)
		chiaki_packet_stats_push_seq(&stats, seqs_with_loss[i]);

	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 7);
	munit_assert_uint64(lost, ==, 4);
	chiaki_packet_stats_fini(&stats);

	return MUNIT_OK;
}

static MunitResult test_packet_stats_duplicates(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ChiakiPacketStats stats;
	uint64_t received = 0;
	uint64_t lost = 0;

	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_seq(&stats, 100);
	chiaki_packet_stats_get(&stats, true, &received, &lost);

	// seq_received (5) > seq_diff (2) must clamp lost to 0, never seq_diff
	chiaki_packet_stats_push_seq(&stats, 101);
	chiaki_packet_stats_push_seq(&stats, 101);
	chiaki_packet_stats_push_seq(&stats, 101);
	chiaki_packet_stats_push_seq(&stats, 102);
	chiaki_packet_stats_push_seq(&stats, 102);

	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 5);
	munit_assert_uint64(lost, ==, 0);

	// Late/out-of-order packets older than seq_min also push seq_received > seq_diff
	chiaki_packet_stats_push_seq(&stats, 99);
	chiaki_packet_stats_push_seq(&stats, 100);
	chiaki_packet_stats_push_seq(&stats, 103);

	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 3);
	munit_assert_uint64(lost, ==, 0);

	chiaki_packet_stats_fini(&stats);
	return MUNIT_OK;
}

static MunitResult test_packet_stats_combined(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ChiakiPacketStats stats;
	uint64_t received = 0;
	uint64_t lost = 0;

	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_packet_stats_push_generation(&stats, 200, 10);
	chiaki_packet_stats_push_seq(&stats, 500);
	chiaki_packet_stats_push_seq(&stats, 501);
	chiaki_packet_stats_push_seq(&stats, 504); // 502, 503 lost

	// Non-resetting read preserves counters
	chiaki_packet_stats_get(&stats, false, &received, &lost);
	munit_assert_uint64(received, ==, 203);
	munit_assert_uint64(lost, ==, 12);

	// Resetting read returns the same and clears for next window
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 203);
	munit_assert_uint64(lost, ==, 12);

	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 0);
	munit_assert_uint64(lost, ==, 0);

	chiaki_packet_stats_fini(&stats);
	return MUNIT_OK;
}

typedef struct
{
	ChiakiPacketStats *stats;
	uint32_t count;
	ChiakiSeqNum16 start_seq;
} ConcurrentPushCtx;

static void *concurrent_push_thread(void *user)
{
	ConcurrentPushCtx *ctx = user;
	for(uint32_t i = 0; i < ctx->count; i++)
		chiaki_packet_stats_push_seq(ctx->stats, (ChiakiSeqNum16)(ctx->start_seq + i));
	return NULL;
}

static MunitResult test_packet_stats_concurrent(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ChiakiPacketStats stats;
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);

	ConcurrentPushCtx ctx;
	ctx.stats = &stats;
	ctx.count = 20000;
	ctx.start_seq = 60000; // crosses 16-bit wraparound

	ChiakiThread thread;
	munit_assert_int(chiaki_thread_create(&thread, concurrent_push_thread, &ctx), ==, CHIAKI_ERR_SUCCESS);

	uint64_t total_received = 0;
	uint64_t total_lost = 0;
	for(int i = 0; i < 2000; i++)
	{
		uint64_t r = 0, l = 0;
		chiaki_packet_stats_get(&stats, true, &r, &l);
		total_received += r;
		total_lost += l;
	}

	munit_assert_int(chiaki_thread_join(&thread, NULL), ==, CHIAKI_ERR_SUCCESS);

	uint64_t r = 0, l = 0;
	chiaki_packet_stats_get(&stats, true, &r, &l);
	total_received += r;
	total_lost += l;

	munit_assert_uint64(total_received, ==, ctx.count);
	munit_assert_uint64(total_lost, ==, 0);

	chiaki_packet_stats_fini(&stats);
	return MUNIT_OK;
}

MunitTest tests_packet_stats[] = {
	{
		"/empty",
		test_packet_stats_empty,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/first_packet_init",
		test_packet_stats_first_packet_init,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/wraparound",
		test_packet_stats_wraparound,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/duplicates",
		test_packet_stats_duplicates,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/combined",
		test_packet_stats_combined,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/concurrent",
		test_packet_stats_concurrent,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
