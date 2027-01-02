// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CLI_REGISTERED_HOST_H
#define CHIAKI_CLI_REGISTERED_HOST_H

#include <chiaki/log.h>
#include <chiaki/session.h>

#include <stdbool.h>
#include <stdint.h>

typedef struct registered_host_t
{
	char regist_key[CHIAKI_SESSION_AUTH_SIZE + 1]; // null terminated
	uint8_t morning[0x10];
	uint8_t mac[6];
	bool ps5;
} RegisteredHost;

/**
 * Load a console that was registered in the GUI, by its nickname.
 * Only implemented on macOS so far.
 */
bool registered_host_load(ChiakiLog *log, const char *nickname, RegisteredHost *host);

/**
 * Find the current address of a registered console in the local network.
 */
bool registered_host_find_addr(ChiakiLog *log, const RegisteredHost *host, char *addr, size_t addr_size);

#endif
