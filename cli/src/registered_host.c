// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "registered_host.h"

#include <chiaki/discovery.h>
#include <chiaki/thread.h>

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <arpa/inet.h>
#include <netinet/in.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

#define FIND_ATTEMPTS 3
#define FIND_TIMEOUT_MS 2000

#ifdef __APPLE__

// Where QSettings puts the settings of the GUI
#define SETTINGS_DOMAIN CFSTR("com.chiaki.Chiaki")

static CFTypeRef copy_value(CFIndex index, const char *name, CFTypeID type)
{
	CFStringRef key = CFStringCreateWithFormat(NULL, NULL, CFSTR("registered_hosts.%ld.%s"), (long)index, name);
	if(!key)
		return NULL;
	CFTypeRef value = CFPreferencesCopyAppValue(key, SETTINGS_DOMAIN);
	CFRelease(key);
	if(value && CFGetTypeID(value) != type)
	{
		CFRelease(value);
		return NULL;
	}
	return value;
}

static bool copy_data(CFIndex index, const char *name, uint8_t *buf, CFIndex size)
{
	CFDataRef data = copy_value(index, name, CFDataGetTypeID());
	if(!data)
		return false;
	bool ok = CFDataGetLength(data) == size;
	if(ok)
		CFDataGetBytes(data, CFRangeMake(0, size), buf);
	CFRelease(data);
	return ok;
}

static bool nickname_equals(CFIndex index, const char *nickname)
{
	CFStringRef value = copy_value(index, "server_nickname", CFStringGetTypeID());
	if(!value)
		return false;
	char buf[256];
	bool equal = CFStringGetCString(value, buf, sizeof(buf), kCFStringEncodingUTF8) && !strcmp(buf, nickname);
	CFRelease(value);
	return equal;
}

bool registered_host_load(ChiakiLog *log, const char *nickname, RegisteredHost *host)
{
	Boolean valid = false;
	CFIndex count = CFPreferencesGetAppIntegerValue(CFSTR("registered_hosts.size"), SETTINGS_DOMAIN, &valid);
	if(!valid)
		count = 0;

	for(CFIndex i=1; i<=count; i++)
	{
		if(!nickname_equals(i, nickname))
			continue;

		memset(host, 0, sizeof(*host));
		int target = 0;
		CFNumberRef number = copy_value(i, "target", CFNumberGetTypeID());
		bool ok = number && CFNumberGetValue(number, kCFNumberIntType, &target);
		if(number)
			CFRelease(number);
		ok = ok && copy_data(i, "rp_regist_key", (uint8_t *)host->regist_key, CHIAKI_SESSION_AUTH_SIZE)
			&& copy_data(i, "rp_key", host->morning, sizeof(host->morning))
			&& copy_data(i, "server_mac", host->mac, sizeof(host->mac));
		if(!ok)
		{
			CHIAKI_LOGE(log, "Settings of \"%s\" are incomplete", nickname);
			return false;
		}
		host->ps5 = chiaki_target_is_ps5(target);
		return true;
	}

	CHIAKI_LOGE(log, "No registered console is called \"%s\"", nickname);
	return false;
}

#else

bool registered_host_load(ChiakiLog *log, const char *nickname, RegisteredHost *host)
{
	(void)nickname;
	(void)host;
	CHIAKI_LOGE(log, "Using a console by its nickname is only supported on macOS, specify host and keys instead");
	return false;
}

#endif

typedef struct find_context_t
{
	char host_id[13];
	char *addr;
	size_t addr_size;
	ChiakiBoolPredCond found;
} FindContext;

static void find_cb(ChiakiDiscoveryHost *host, void *user)
{
	FindContext *ctx = user;
	if(!host->host_id || !host->host_addr || strcasecmp(host->host_id, ctx->host_id) != 0)
		return;
	chiaki_bool_pred_cond_lock(&ctx->found);
	if(!ctx->found.pred)
		snprintf(ctx->addr, ctx->addr_size, "%s", host->host_addr);
	chiaki_bool_pred_cond_unlock(&ctx->found);
	chiaki_bool_pred_cond_signal(&ctx->found);
}

bool registered_host_find_addr(ChiakiLog *log, const RegisteredHost *host, char *addr, size_t addr_size)
{
	FindContext ctx = { 0 };
	const uint8_t *mac = host->mac;
	snprintf(ctx.host_id, sizeof(ctx.host_id), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	ctx.addr = addr;
	ctx.addr_size = addr_size;
	if(chiaki_bool_pred_cond_init(&ctx.found) != CHIAKI_ERR_SUCCESS)
		return false;

	bool found = false;
	ChiakiDiscovery discovery;
	ChiakiErrorCode err = chiaki_discovery_init(&discovery, log, AF_INET);
	if(err != CHIAKI_ERR_SUCCESS)
		goto cleanup_cond;
	ChiakiDiscoveryThread thread;
	err = chiaki_discovery_thread_start(&thread, &discovery, find_cb, &ctx);
	if(err != CHIAKI_ERR_SUCCESS)
		goto cleanup_discovery;

	ChiakiDiscoveryPacket packet = { 0 };
	packet.cmd = CHIAKI_DISCOVERY_CMD_SRCH;
	packet.protocol_version = host->ps5 ? CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS5 : CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS4;
	struct sockaddr_in dest = { 0 };
	dest.sin_family = AF_INET;
	dest.sin_addr.s_addr = htonl(INADDR_BROADCAST);
	dest.sin_port = htons(host->ps5 ? CHIAKI_DISCOVERY_PORT_PS5 : CHIAKI_DISCOVERY_PORT_PS4);

	// Broadcasts get lost easily, especially over Wi-Fi.
	for(int i=0; i<FIND_ATTEMPTS && !found; i++)
	{
		err = chiaki_discovery_send(&discovery, &packet, (struct sockaddr *)&dest, sizeof(dest));
		if(err != CHIAKI_ERR_SUCCESS)
			CHIAKI_LOGE(log, "Failed to send discovery packet: %s", chiaki_error_string(err));
		chiaki_bool_pred_cond_lock(&ctx.found);
		found = chiaki_bool_pred_cond_timedwait(&ctx.found, FIND_TIMEOUT_MS) == CHIAKI_ERR_SUCCESS;
		chiaki_bool_pred_cond_unlock(&ctx.found);
	}
	if(!found)
		CHIAKI_LOGE(log, "Console did not answer, is it in this network and not switched off?");

	chiaki_discovery_thread_stop(&thread);
cleanup_discovery:
	chiaki_discovery_fini(&discovery);
cleanup_cond:
	chiaki_bool_pred_cond_fini(&ctx.found);
	return found;
}
