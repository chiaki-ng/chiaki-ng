// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "chiakitypes.h"

#include <QtGlobal>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <string>

const char *chiaki_codec_name(ChiakiCodec codec)
{
	switch(codec)
	{
		case CHIAKI_CODEC_H264:
			return "H264";
		case CHIAKI_CODEC_H265:
			return "H265";
		case CHIAKI_CODEC_H265_HDR:
			return "H265/HDR";
	}
	return "unknown";
}

void chiaki_connect_video_profile_preset(ChiakiConnectVideoProfile *profile, ChiakiVideoResolutionPreset resolution, ChiakiVideoFPSPreset fps)
{
	profile->codec = CHIAKI_CODEC_H264;
	switch(resolution)
	{
		case CHIAKI_VIDEO_RESOLUTION_PRESET_360p:
			profile->width = 640;
			profile->height = 360;
			profile->bitrate = 2000;
			break;
		case CHIAKI_VIDEO_RESOLUTION_PRESET_540p:
			profile->width = 960;
			profile->height = 540;
			profile->bitrate = 6000;
			break;
		case CHIAKI_VIDEO_RESOLUTION_PRESET_720p:
			profile->width = 1280;
			profile->height = 720;
			profile->bitrate = 10000;
			break;
		case CHIAKI_VIDEO_RESOLUTION_PRESET_1080p:
			profile->width = 1920;
			profile->height = 1080;
			profile->bitrate = 15000;
			break;
		default:
			profile->width = 0;
			profile->height = 0;
			profile->bitrate = 0;
			break;
	}
	profile->max_fps = fps == CHIAKI_VIDEO_FPS_PRESET_30 || fps == CHIAKI_VIDEO_FPS_PRESET_60 ? fps : 0;
}

const char *chiaki_quit_reason_string(ChiakiQuitReason reason)
{
	switch(reason)
	{
		case CHIAKI_QUIT_REASON_STOPPED:
			return QT_TRANSLATE_NOOP("QuitReason", "Stopped");
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN:
			return QT_TRANSLATE_NOOP("QuitReason", "Unknown Session Request Error");
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_CONNECTION_REFUSED:
			return QT_TRANSLATE_NOOP("QuitReason", "Connection Refused in Session Request");
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE:
			return QT_TRANSLATE_NOOP("QuitReason", "Remote Play on Console is already in use");
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_CRASH:
			return QT_TRANSLATE_NOOP("QuitReason", "Remote Play on Console has crashed");
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH:
			return QT_TRANSLATE_NOOP("QuitReason", "RP-Version mismatch");
		case CHIAKI_QUIT_REASON_CTRL_UNKNOWN:
			return QT_TRANSLATE_NOOP("QuitReason", "Unknown Ctrl Error");
		case CHIAKI_QUIT_REASON_CTRL_CONNECTION_REFUSED:
			return QT_TRANSLATE_NOOP("QuitReason", "Connection Refused in Ctrl");
		case CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED:
			return QT_TRANSLATE_NOOP("QuitReason", "Ctrl failed to connect");
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN:
			return QT_TRANSLATE_NOOP("QuitReason", "Unknown Error in Stream Connection");
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED:
			return QT_TRANSLATE_NOOP("QuitReason", "Remote has disconnected from Stream Connection");
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN:
			return QT_TRANSLATE_NOOP("QuitReason", "Remote has disconnected from Stream Connection the because Server shut down");
		case CHIAKI_QUIT_REASON_PSN_REGIST_FAILED:
			return QT_TRANSLATE_NOOP("QuitReason", "The Console Registration using PSN has failed");
		case CHIAKI_QUIT_REASON_NONE:
			break;
	}
	return QT_TRANSLATE_NOOP("QuitReason", "Unknown");
}

uint64_t chiaki_time_now_monotonic_us()
{
	const auto now = std::chrono::steady_clock::now().time_since_epoch();
	return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

char chiaki_log_level_char(ChiakiLogLevel level)
{
	switch(level)
	{
		case CHIAKI_LOG_VERBOSE:
			return 'V';
		case CHIAKI_LOG_DEBUG:
			return 'D';
		case CHIAKI_LOG_INFO:
			return 'I';
		case CHIAKI_LOG_WARNING:
			return 'W';
		case CHIAKI_LOG_ERROR:
			return 'E';
	}
	return '?';
}

void chiaki_log_init(ChiakiLog *log, uint32_t level_mask, ChiakiLogCb cb, void *user)
{
	log->level_mask = level_mask;
	log->cb = cb;
	log->user = user;
}

void chiaki_log_cb_print(ChiakiLogLevel level, const char *msg, void *)
{
	const char *color = nullptr;
	switch(level)
	{
		case CHIAKI_LOG_DEBUG:
			color = "34";
			break;
		case CHIAKI_LOG_WARNING:
			color = "33";
			break;
		case CHIAKI_LOG_ERROR:
			color = "31";
			break;
		default:
			break;
	}
	if(color)
		printf("\033[38;5;%sm", color);
	printf("[%c] ", chiaki_log_level_char(level));
	if(color)
		printf("\033[0m");
	printf("%s\n", msg);
}

void chiaki_log(ChiakiLog *log, ChiakiLogLevel level, const char *fmt, ...)
{
	if(log && !(log->level_mask & level))
		return;

	va_list args;
	va_start(args, fmt);
	va_list measuring;
	va_copy(measuring, args);
	const int length = vsnprintf(nullptr, 0, fmt, measuring);
	va_end(measuring);
	if(length < 0)
	{
		va_end(args);
		return;
	}
	std::string msg(static_cast<size_t>(length), '\0');
	vsnprintf(msg.data(), msg.size() + 1, fmt, args);
	va_end(args);

	ChiakiLogCb cb = log && log->cb ? log->cb : chiaki_log_cb_print;
	cb(level, msg.c_str(), log ? log->user : nullptr);
}
