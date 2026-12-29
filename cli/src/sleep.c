// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki-cli.h>

#include "registered_host.h"

#include <chiaki/base64.h>
#include <chiaki/session.h>

#include <argp.h>
#include <string.h>

static char doc[] = "Connect to a PS4 or PS5 and put it into rest mode."
	"\vNICKNAME is the name of a console registered in the GUI. Its keys come from the settings of the GUI and it is searched in the local network if no host is given (macOS only).";

#define ARG_KEY_HOST 'h'
#define ARG_KEY_REGISTKEY 'r'
#define ARG_KEY_MORNING 'm'
#define ARG_KEY_PS4 '4'
#define ARG_KEY_PS5 '5'

#define CONNECT_TIMEOUT_MS 30000
#define REST_TIMEOUT_MS 10000

static struct argp_option options[] = {
	{ "host", ARG_KEY_HOST, "Host", 0, "Host to put into rest mode", 0 },
	{ "registkey", ARG_KEY_REGISTKEY, "RegistKey", 0, "Remote Play registration key (plaintext)", 0 },
	{ "morning", ARG_KEY_MORNING, "Morning", 0, "Remote Play key (base64)", 0 },
	{ "ps4", ARG_KEY_PS4, NULL, 0, "PlayStation 4", 0 },
	{ "ps5", ARG_KEY_PS5, NULL, 0, "PlayStation 5 (default)", 0 },
	{ 0 }
};

typedef struct arguments
{
	const char *nickname;
	const char *host;
	const char *registkey;
	const char *morning;
	bool ps5;
} Arguments;

static int parse_opt(int key, char *arg, struct argp_state *state)
{
	Arguments *arguments = state->input;

	switch(key)
	{
		case ARG_KEY_HOST:
			arguments->host = arg;
			break;
		case ARG_KEY_REGISTKEY:
			arguments->registkey = arg;
			break;
		case ARG_KEY_MORNING:
			arguments->morning = arg;
			break;
		case ARGP_KEY_ARG:
			if(state->arg_num > 0)
				argp_usage(state);
			arguments->nickname = arg;
			break;
		case ARG_KEY_PS4:
			arguments->ps5 = false;
			break;
		case ARG_KEY_PS5:
			arguments->ps5 = true;
			break;
		default:
			return ARGP_ERR_UNKNOWN;
	}

	return 0;
}

static struct argp argp = { options, parse_opt, "[NICKNAME]", doc, 0, 0, 0 };

typedef struct sleep_context
{
	ChiakiLog *log;
	ChiakiMutex mutex;
	ChiakiCond cond;
	bool connected;
	bool pin_requested;
	bool quit;
} SleepContext;

static void event_cb(ChiakiEvent *event, void *user)
{
	SleepContext *ctx = user;
	chiaki_mutex_lock(&ctx->mutex);
	switch(event->type)
	{
		case CHIAKI_EVENT_CONNECTED:
			ctx->connected = true;
			break;
		case CHIAKI_EVENT_LOGIN_PIN_REQUEST:
			ctx->pin_requested = true;
			break;
		case CHIAKI_EVENT_QUIT:
			CHIAKI_LOGI(ctx->log, "Session ended: %s", chiaki_quit_reason_string(event->quit.reason));
			ctx->quit = true;
			break;
		default:
			break;
	}
	chiaki_mutex_unlock(&ctx->mutex);
	chiaki_cond_signal(&ctx->cond);
}

static bool connect_pred(void *user)
{
	SleepContext *ctx = user;
	return ctx->connected || ctx->pin_requested || ctx->quit;
}

static bool quit_pred(void *user)
{
	SleepContext *ctx = user;
	return ctx->quit;
}

CHIAKI_EXPORT int chiaki_cli_cmd_sleep(ChiakiLog *log, int argc, char *argv[])
{
	Arguments arguments = { 0 };
	arguments.ps5 = true;
	error_t argp_r = argp_parse(&argp, argc, argv, ARGP_IN_ORDER, NULL, &arguments);
	if(argp_r != 0)
		return 1;

	RegisteredHost registered;
	char addr[64];
	if(arguments.nickname)
	{
		if(!registered_host_load(log, arguments.nickname, &registered))
			return 1;
		arguments.registkey = registered.regist_key;
		arguments.ps5 = registered.ps5;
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
	if(!arguments.nickname && (!arguments.registkey || !arguments.morning))
	{
		fprintf(stderr, "Both registkey and morning are required, see --help.\n");
		return 1;
	}

	ChiakiConnectInfo connect_info = { 0 };
	connect_info.ps5 = arguments.ps5;
	connect_info.host = arguments.host;
	connect_info.audio_video_disabled = CHIAKI_AUDIO_VIDEO_DISABLED;
	connect_info.video_profile_auto_downgrade = true;
	chiaki_connect_video_profile_preset(&connect_info.video_profile, CHIAKI_VIDEO_RESOLUTION_PRESET_360p, CHIAKI_VIDEO_FPS_PRESET_30);

	size_t registkey_len = strlen(arguments.registkey);
	if(registkey_len > sizeof(connect_info.regist_key))
	{
		fprintf(stderr, "Given registkey is too long.\n");
		return 1;
	}
	memcpy(connect_info.regist_key, arguments.registkey, registkey_len);

	ChiakiErrorCode err;
	if(arguments.nickname)
		memcpy(connect_info.morning, registered.morning, sizeof(connect_info.morning));
	else
	{
		size_t morning_size = sizeof(connect_info.morning);
		err = chiaki_base64_decode(arguments.morning, strlen(arguments.morning), connect_info.morning, &morning_size);
		if(err != CHIAKI_ERR_SUCCESS || morning_size != sizeof(connect_info.morning))
		{
			fprintf(stderr, "Given morning is invalid.\n");
			return 1;
		}
	}

	err = chiaki_lib_init();
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Chiaki lib init failed: %s", chiaki_error_string(err));
		return 1;
	}

	int ret = 1;
	SleepContext ctx = { 0 };
	ctx.log = log;
	err = chiaki_mutex_init(&ctx.mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		return 1;
	err = chiaki_cond_init(&ctx.cond);
	if(err != CHIAKI_ERR_SUCCESS)
		goto cleanup_mutex;

	ChiakiSession session;
	err = chiaki_session_init(&session, &connect_info, log);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Session init failed: %s", chiaki_error_string(err));
		goto cleanup_cond;
	}
	chiaki_session_set_event_cb(&session, event_cb, &ctx);

	err = chiaki_session_start(&session);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(log, "Session start failed: %s", chiaki_error_string(err));
		goto cleanup_session;
	}

	chiaki_mutex_lock(&ctx.mutex);
	chiaki_cond_timedwait_pred(&ctx.cond, &ctx.mutex, CONNECT_TIMEOUT_MS, connect_pred, &ctx);
	bool connected = ctx.connected && !ctx.quit;
	bool pin_requested = ctx.pin_requested;
	chiaki_mutex_unlock(&ctx.mutex);

	if(connected)
	{
		err = chiaki_session_goto_bed(&session);
		if(err == CHIAKI_ERR_SUCCESS)
		{
			// The console ends the session on its own when it goes into rest mode.
			chiaki_mutex_lock(&ctx.mutex);
			err = chiaki_cond_timedwait_pred(&ctx.cond, &ctx.mutex, REST_TIMEOUT_MS, quit_pred, &ctx);
			chiaki_mutex_unlock(&ctx.mutex);
		}
		if(err == CHIAKI_ERR_SUCCESS)
			ret = 0;
		else
			CHIAKI_LOGE(log, "Console did not go into rest mode: %s", chiaki_error_string(err));
	}
	else if(pin_requested)
		CHIAKI_LOGE(log, "Console asks for a login passcode, which is not supported here");
	else
		CHIAKI_LOGE(log, "Failed to connect");

	chiaki_session_stop(&session);
	chiaki_session_join(&session);
cleanup_session:
	chiaki_session_fini(&session);
cleanup_cond:
	chiaki_cond_fini(&ctx.cond);
cleanup_mutex:
	chiaki_mutex_fini(&ctx.mutex);
	return ret;
}
