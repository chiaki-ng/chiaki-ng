// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include "test_log.h"

// check_candidates() is static.
#include "../lib/src/remote/holepunch.c"

#include <string.h>

/**
 * Fill the part of the stack the next call will use with a non-zero pattern,
 * so that reading an uninitialized local cannot pass by luck on a zeroed stack.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static void dirty_stack(void)
{
	volatile uint8_t buf[64 * 1024];
	memset((void *)buf, 0xff, sizeof(buf));
}

/**
 * The console can offer only candidates this client cannot send to: its LAN
 * address while a firewall blocks private ranges (sendto fails with EPERM), or
 * a console still waking up that knows no public address yet. Every sendto then
 * fails and check_candidates must return an error, not crash.
 */
static MunitResult test_check_candidates_all_sends_fail(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

#ifdef _WIN32
	// The unit test runner does not initialize Winsock.
	return MUNIT_SKIP;
#else
	Session session;
	memset(&session, 0, sizeof(session));
	session.log = get_test_log();
	session.stun_random_allocation = false;
	session.ipv6_sock = CHIAKI_INVALID_SOCKET;
	session.ipv4_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(session.ipv4_sock));

	Candidate local_candidates[2];
	memset(local_candidates, 0, sizeof(local_candidates));

	// Sending to the limited broadcast address without SO_BROADCAST fails on
	// every platform, so the request to this candidate is never sent.
	Candidate unreachable;
	memset(&unreachable, 0, sizeof(unreachable));
	unreachable.type = CANDIDATE_TYPE_LOCAL;
	strcpy(unreachable.addr, "255.255.255.255");
	unreachable.port = 9303;

	chiaki_socket_t out = CHIAKI_INVALID_SOCKET;
	Candidate out_candidate;
	memset(&out_candidate, 0, sizeof(out_candidate));

	dirty_stack();
	ChiakiErrorCode err = check_candidates(&session, local_candidates, &unreachable, 1, &out, &out_candidate);

	munit_assert_int(err, ==, CHIAKI_ERR_NETWORK);
	munit_assert_true(CHIAKI_SOCKET_IS_INVALID(out));
	// The failure path owns and closes the probing socket.
	munit_assert_true(CHIAKI_SOCKET_IS_INVALID(session.ipv4_sock));

	return MUNIT_OK;
#endif
}

MunitTest tests_holepunch[] = {
	{
		"/check_candidates_all_sends_fail",
		test_check_candidates_all_sends_fail,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
