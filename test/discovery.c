// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/discovery.h>
#include <chiaki/thread.h>

#include "test_log.h"

#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

static const char standby_response[] =
	"HTTP/1.1 620 Server Standby\r\n"
	"host-id:0123456789AB\r\n"
	"host-type:PS5\r\n"
	"host-name:TestConsole\r\n"
	"host-request-port:997\r\n"
	"system-version:09000000\r\n"
	"device-discovery-protocol-version:00030010\r\n"
	"\r\n";

typedef struct
{
	ChiakiMutex mutex;
	ChiakiCond cond;
	bool received;
	char host_addr[INET6_ADDRSTRLEN];
} DiscoveryTestState;

static void discovery_cb(ChiakiDiscoveryHost *host, void *user)
{
	DiscoveryTestState *state = user;
	chiaki_mutex_lock(&state->mutex);
	if(host->host_addr)
		strncpy(state->host_addr, host->host_addr, sizeof(state->host_addr) - 1);
	state->received = true;
	chiaki_cond_signal(&state->cond);
	chiaki_mutex_unlock(&state->mutex);
}

static bool received_pred(void *user)
{
	return ((DiscoveryTestState *)user)->received;
}

static MunitResult test_discovery_response_addr(const MunitParameter params[], void *user)
{
	bool ipv6 = strcmp(munit_parameters_get(params, "family"), "inet6") == 0;
	int family = ipv6 ? AF_INET6 : AF_INET;
	const char *loopback = ipv6 ? "::1" : "127.0.0.1";

	// skip if the family (e.g. IPv6) is not available on this machine
	chiaki_socket_t sender = socket(family, SOCK_DGRAM, IPPROTO_UDP);
	if(CHIAKI_SOCKET_IS_INVALID(sender))
		return MUNIT_SKIP;

	ChiakiDiscovery discovery;
	if(chiaki_discovery_init(&discovery, get_test_log(), (sa_family_t)family) != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_SOCKET_CLOSE(sender);
		return MUNIT_SKIP;
	}

	// find out which port discovery is bound to and send it a response from loopback
	struct sockaddr_storage bound;
	socklen_t bound_len = sizeof(bound);
	munit_assert_int(getsockname(discovery.socket, (struct sockaddr *)&bound, &bound_len), ==, 0);

	struct sockaddr_storage dst;
	memset(&dst, 0, sizeof(dst));
	socklen_t dst_len;
	if(ipv6)
	{
		struct sockaddr_in6 *a = (struct sockaddr_in6 *)&dst;
		a->sin6_family = AF_INET6;
		a->sin6_port = ((struct sockaddr_in6 *)&bound)->sin6_port;
		inet_pton(AF_INET6, loopback, &a->sin6_addr);
		dst_len = sizeof(*a);
	}
	else
	{
		struct sockaddr_in *a = (struct sockaddr_in *)&dst;
		a->sin_family = AF_INET;
		a->sin_port = ((struct sockaddr_in *)&bound)->sin_port;
		inet_pton(AF_INET, loopback, &a->sin_addr);
		dst_len = sizeof(*a);
	}

	DiscoveryTestState state;
	memset(&state, 0, sizeof(state));
	chiaki_mutex_init(&state.mutex, false);
	chiaki_cond_init(&state.cond);

	ChiakiDiscoveryThread thread;
	munit_assert_int(chiaki_discovery_thread_start(&thread, &discovery, discovery_cb, &state), ==, CHIAKI_ERR_SUCCESS);

	munit_assert_int((int)sendto(sender, standby_response, sizeof(standby_response) - 1, 0, (struct sockaddr *)&dst, dst_len), ==, (int)(sizeof(standby_response) - 1));

	chiaki_mutex_lock(&state.mutex);
	chiaki_cond_timedwait_pred(&state.cond, &state.mutex, 2000, received_pred, &state);
	bool received = state.received;
	chiaki_mutex_unlock(&state.mutex);

	chiaki_discovery_thread_stop(&thread);
	chiaki_discovery_fini(&discovery);
	CHIAKI_SOCKET_CLOSE(sender);
	chiaki_cond_fini(&state.cond);
	chiaki_mutex_fini(&state.mutex);

	munit_assert_true(received);
	// the full sender address must be reported, not a truncated one
	munit_assert_string_equal(state.host_addr, loopback);
	return MUNIT_OK;
}

static char *family_params[] = {
	"inet", "inet6", NULL
};

static MunitParameterEnum params[] = {
	{ "family", family_params },
	{ NULL, NULL }
};

MunitTest tests_discovery[] = {
	{
		"/response_addr",
		test_discovery_response_addr,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		params
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
