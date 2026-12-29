// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki-cli.h>

#include "registered_host.h"

#include <chiaki/discovery.h>

#include <argp.h>

#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <netinet/in.h>

static char doc[] = "Send a PS4 or PS5 discovery request."
	"\vNICKNAME is the name of a console registered in the GUI. Its keys come from the settings of the GUI and it is searched in the local network if no host is given (macOS only).";

#define ARG_KEY_HOST 'h'
#define ARG_KEY_TIMEOUT 't'

static struct argp_option options[] = {
	{ "host", ARG_KEY_HOST, "Host", 0, "Host to send discovery request to", 0 },
	{ "timeout", ARG_KEY_TIMEOUT, "Timeout", 0, "Number of seconds to wait for request to return (default=2)", 0},
	{ 0 }
};

typedef struct arguments
{
	const char *nickname;
	const char *host;
	const char *timeout;
} Arguments;

static int parse_opt(int key, char *arg, struct argp_state *state)
{
	Arguments *arguments = state->input;

	switch(key)
	{
		case ARG_KEY_HOST:
			arguments->host = arg;
			break;
		case ARG_KEY_TIMEOUT:
			arguments->timeout = arg;
			break;
		case ARGP_KEY_ARG:
			if(state->arg_num > 0)
				argp_usage(state);
			arguments->nickname = arg;
			break;
		default:
			return ARGP_ERR_UNKNOWN;
	}

	return 0;
}

static struct argp argp = { options, parse_opt, "[NICKNAME]", doc, 0, 0, 0 };

typedef struct discover_context
{
	ChiakiLog *log;
	ChiakiBoolPredCond done;
} DiscoverContext;

static void discovery_cb(ChiakiDiscoveryHost *host, void *user)
{
	DiscoverContext *ctx = user;
	ChiakiLog *log = ctx->log;

	CHIAKI_LOGI(log, "--");
	CHIAKI_LOGI(log, "Discovered Host:");
	CHIAKI_LOGI(log, "State:                             %s", chiaki_discovery_host_state_string(host->state));

	if(host->system_version)
		CHIAKI_LOGI(log, "System Version:                    %s", host->system_version);

	if(host->device_discovery_protocol_version)
		CHIAKI_LOGI(log, "Device Discovery Protocol Version: %s", host->device_discovery_protocol_version);

	if(host->host_request_port)
		CHIAKI_LOGI(log, "Request Port:                      %hu", (unsigned short)host->host_request_port);

	if(host->host_name)
		CHIAKI_LOGI(log, "Host Name:                         %s", host->host_name);

	if(host->host_type)
		CHIAKI_LOGI(log, "Host Type:                         %s", host->host_type);

	if(host->host_id)
		CHIAKI_LOGI(log, "Host ID:                           %s", host->host_id);

	if(host->running_app_titleid)
		CHIAKI_LOGI(log, "Running App Title ID:              %s", host->running_app_titleid);

	if(host->running_app_name)
		CHIAKI_LOGI(log, "Running App Name:                  %s%s", host->running_app_name, (strcmp(host->running_app_name, "Persona 5") == 0 ? " (best game ever)" : ""));

	CHIAKI_LOGI(log, "--");

	chiaki_bool_pred_cond_signal(&ctx->done);
}

CHIAKI_EXPORT int chiaki_cli_cmd_discover(ChiakiLog *log, int argc, char *argv[])
{
	Arguments arguments = { 0 };
	float timeout_sec = 2;
	error_t argp_r = argp_parse(&argp, argc, argv, ARGP_IN_ORDER, NULL, &arguments);
	if(argp_r != 0)
		return 1;

	RegisteredHost registered;
	char addr[64];
	if(arguments.nickname)
	{
		if(!registered_host_load(log, arguments.nickname, &registered))
			return 1;
		if(!arguments.host)
		{
			if(!registered_host_find_addr(log, &registered, addr, sizeof(addr)))
				return 1;
			arguments.host = addr;
		}
	}

	if(!arguments.host)
	{
		fprintf(stderr, "No host specified, see --help.\n");
		return 1;
	}

	if(arguments.timeout)
	{
		timeout_sec = atof(arguments.timeout);
	}

	struct addrinfo *host_addrinfos;
	// make hostname use ipv4 for now
	struct addrinfo hints;
	memset(&hints, 0, sizeof(hints));
	hints.ai_socktype = SOCK_DGRAM;
	char *ipv6 = strchr(arguments.host, ':');
	if(ipv6)
		hints.ai_family = AF_INET6;
	else
		hints.ai_family = AF_INET;
	int r = getaddrinfo(arguments.host, NULL, &hints, &host_addrinfos);
	if(r != 0)
	{
		CHIAKI_LOGE(log, "getaddrinfo failed");
		return 1;
	}

	struct sockaddr *host_addr = NULL;
	socklen_t host_addr_len = 0;
	for(struct addrinfo *ai=host_addrinfos; ai; ai=ai->ai_next)
	{
		if(ai->ai_protocol != IPPROTO_UDP)
			continue;
		if(ai->ai_family != AF_INET && ai->ai_family != AF_INET6)
			continue;

		host_addr_len = ai->ai_addrlen;
		host_addr = (struct sockaddr *)malloc(host_addr_len);
		if(!host_addr)
			break;
		memcpy(host_addr, ai->ai_addr, host_addr_len);
		break;
	}
	freeaddrinfo(host_addrinfos);

	if(!host_addr)
	{
		CHIAKI_LOGE(log, "Failed to get addr for hostname");
		return 1;
	}

	ChiakiDiscoveryPacket packet;
	memset(&packet, 0, sizeof(packet));
	packet.cmd = CHIAKI_DISCOVERY_CMD_SRCH;
	packet.protocol_version = CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS4;
	if(host_addr->sa_family == AF_INET)
		((struct sockaddr_in *)host_addr)->sin_port = htons(CHIAKI_DISCOVERY_PORT_PS4);
	else
		((struct sockaddr_in6 *)host_addr)->sin6_port = htons(CHIAKI_DISCOVERY_PORT_PS4);

	ChiakiDiscovery discovery;
	ChiakiErrorCode err = chiaki_discovery_init(&discovery, log, host_addr->sa_family);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Discovery init failed");
		goto cleanup_host_addr;
	}

	DiscoverContext ctx = { 0 };
	ctx.log = log;
	err = chiaki_bool_pred_cond_init(&ctx.done);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Discovery cond init failed");
		goto cleanup;
	}

	ChiakiDiscoveryThread thread;
	err = chiaki_discovery_thread_start_oneshot(&thread, &discovery, discovery_cb, &ctx);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Discovery thread init failed");
		chiaki_bool_pred_cond_fini(&ctx.done);
		goto cleanup;
	}
	err = chiaki_discovery_send(&discovery, &packet, host_addr, host_addr_len);
	if(err != CHIAKI_ERR_SUCCESS)
		CHIAKI_LOGE(log, "Failed to send discovery packet for PS4: %s", chiaki_error_string(err));
	packet.protocol_version = CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS5;
	if(host_addr->sa_family == AF_INET)
		((struct sockaddr_in *)host_addr)->sin_port = htons(CHIAKI_DISCOVERY_PORT_PS5);
	else
		((struct sockaddr_in6 *)host_addr)->sin6_port = htons(CHIAKI_DISCOVERY_PORT_PS5);
	err = chiaki_discovery_send(&discovery, &packet, host_addr, host_addr_len);
	if(err != CHIAKI_ERR_SUCCESS)
		CHIAKI_LOGE(log, "Failed to send discovery packet for PS5: %s", chiaki_error_string(err));
	uint64_t timeout_ms=(timeout_sec * 1000);
	chiaki_bool_pred_cond_lock(&ctx.done);
	err = chiaki_bool_pred_cond_timedwait(&ctx.done, timeout_ms);
	chiaki_bool_pred_cond_unlock(&ctx.done);
	chiaki_discovery_thread_stop(&thread);
	chiaki_bool_pred_cond_fini(&ctx.done);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		if(err == CHIAKI_ERR_TIMEOUT)
			CHIAKI_LOGE(log, "Discovery request timed out after timeout: %.*f seconds", 1, timeout_sec);
		goto cleanup;
	}
	chiaki_discovery_fini(&discovery);
	free(host_addr);
	return 0;

cleanup:
	chiaki_discovery_fini(&discovery);
cleanup_host_addr:
	free(host_addr);
	return 1;
}
