// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The app's own vocabulary: values saved in settings, the logger and the clock its code runs on

#ifndef CHIAKI_TYPES_H
#define CHIAKI_TYPES_H

#include <libchiaking/play_types.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

// Saved in settings, so the values must not change
enum ChiakiTarget
{
	CHIAKI_TARGET_PS4_UNKNOWN = 0,
	CHIAKI_TARGET_PS4_8 = 800,
	CHIAKI_TARGET_PS4_9 = 900,
	CHIAKI_TARGET_PS4_10 = 1000,
	CHIAKI_TARGET_PS5_UNKNOWN = 1000000,
	CHIAKI_TARGET_PS5_1 = 1000100
};

inline bool chiaki_target_is_ps5(ChiakiTarget target) { return target >= CHIAKI_TARGET_PS5_UNKNOWN; }

// Saved in settings, so the values must not change
enum ChiakiCodec
{
	CHIAKI_CODEC_H264 = 0,
	CHIAKI_CODEC_H265 = 1,
	CHIAKI_CODEC_H265_HDR = 2
};

const char *chiaki_codec_name(ChiakiCodec codec);

enum ChiakiVideoResolutionPreset
{
	CHIAKI_VIDEO_RESOLUTION_PRESET_360p = 1,
	CHIAKI_VIDEO_RESOLUTION_PRESET_540p = 2,
	CHIAKI_VIDEO_RESOLUTION_PRESET_720p = 3,
	CHIAKI_VIDEO_RESOLUTION_PRESET_1080p = 4
};

enum ChiakiVideoFPSPreset
{
	CHIAKI_VIDEO_FPS_PRESET_30 = 30,
	CHIAKI_VIDEO_FPS_PRESET_60 = 60
};

struct ChiakiConnectVideoProfile
{
	unsigned int width;
	unsigned int height;
	unsigned int max_fps;
	unsigned int bitrate;
	ChiakiCodec codec;
};

void chiaki_connect_video_profile_preset(ChiakiConnectVideoProfile *profile, ChiakiVideoResolutionPreset resolution, ChiakiVideoFPSPreset fps);

// Saved in settings, so the values must not change
enum ChiakiDisableAudioVideo
{
	CHIAKI_NONE_DISABLED = 0,
	CHIAKI_AUDIO_DISABLED = 1 << 0,
	CHIAKI_VIDEO_DISABLED = 1 << 1,
	CHIAKI_AUDIO_VIDEO_DISABLED = CHIAKI_AUDIO_DISABLED | CHIAKI_VIDEO_DISABLED
};

enum ChiakiQuitReason
{
	CHIAKI_QUIT_REASON_NONE,
	CHIAKI_QUIT_REASON_STOPPED,
	CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN,
	CHIAKI_QUIT_REASON_SESSION_REQUEST_CONNECTION_REFUSED,
	CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE,
	CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_CRASH,
	CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH,
	CHIAKI_QUIT_REASON_CTRL_UNKNOWN,
	CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED,
	CHIAKI_QUIT_REASON_CTRL_CONNECTION_REFUSED,
	CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN,
	CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED,
	CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN,
	CHIAKI_QUIT_REASON_PSN_REGIST_FAILED
};

inline bool chiaki_quit_reason_is_error(ChiakiQuitReason reason)
{
	return reason != CHIAKI_QUIT_REASON_STOPPED && reason != CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN;
}

const char *chiaki_quit_reason_string(ChiakiQuitReason reason);

// Key bindings and controller mappings are saved as these values, which are the core's buttons
enum ChiakiControllerButton
{
	CHIAKI_CONTROLLER_BUTTON_CROSS = static_cast<int>(libchiaking::controllers::ControllerButton::cross),
	CHIAKI_CONTROLLER_BUTTON_MOON = static_cast<int>(libchiaking::controllers::ControllerButton::moon),
	CHIAKI_CONTROLLER_BUTTON_BOX = static_cast<int>(libchiaking::controllers::ControllerButton::box),
	CHIAKI_CONTROLLER_BUTTON_PYRAMID = static_cast<int>(libchiaking::controllers::ControllerButton::pyramid),
	CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT = static_cast<int>(libchiaking::controllers::ControllerButton::dpad_left),
	CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT = static_cast<int>(libchiaking::controllers::ControllerButton::dpad_right),
	CHIAKI_CONTROLLER_BUTTON_DPAD_UP = static_cast<int>(libchiaking::controllers::ControllerButton::dpad_up),
	CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN = static_cast<int>(libchiaking::controllers::ControllerButton::dpad_down),
	CHIAKI_CONTROLLER_BUTTON_L1 = static_cast<int>(libchiaking::controllers::ControllerButton::l1),
	CHIAKI_CONTROLLER_BUTTON_R1 = static_cast<int>(libchiaking::controllers::ControllerButton::r1),
	CHIAKI_CONTROLLER_BUTTON_L3 = static_cast<int>(libchiaking::controllers::ControllerButton::l3),
	CHIAKI_CONTROLLER_BUTTON_R3 = static_cast<int>(libchiaking::controllers::ControllerButton::r3),
	CHIAKI_CONTROLLER_BUTTON_OPTIONS = static_cast<int>(libchiaking::controllers::ControllerButton::options),
	CHIAKI_CONTROLLER_BUTTON_SHARE = static_cast<int>(libchiaking::controllers::ControllerButton::share),
	CHIAKI_CONTROLLER_BUTTON_TOUCHPAD = static_cast<int>(libchiaking::controllers::ControllerButton::touchpad),
	CHIAKI_CONTROLLER_BUTTON_PS = static_cast<int>(libchiaking::controllers::ControllerButton::ps)
};

// Saved values predate the core; a button that moved would silently remap everyone's keys
static_assert(CHIAKI_CONTROLLER_BUTTON_CROSS == 1 << 0 && CHIAKI_CONTROLLER_BUTTON_MOON == 1 << 1
	&& CHIAKI_CONTROLLER_BUTTON_BOX == 1 << 2 && CHIAKI_CONTROLLER_BUTTON_PYRAMID == 1 << 3
	&& CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT == 1 << 4 && CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT == 1 << 5
	&& CHIAKI_CONTROLLER_BUTTON_DPAD_UP == 1 << 6 && CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN == 1 << 7
	&& CHIAKI_CONTROLLER_BUTTON_L1 == 1 << 8 && CHIAKI_CONTROLLER_BUTTON_R1 == 1 << 9
	&& CHIAKI_CONTROLLER_BUTTON_L3 == 1 << 10 && CHIAKI_CONTROLLER_BUTTON_R3 == 1 << 11
	&& CHIAKI_CONTROLLER_BUTTON_OPTIONS == 1 << 12 && CHIAKI_CONTROLLER_BUTTON_SHARE == 1 << 13
	&& CHIAKI_CONTROLLER_BUTTON_TOUCHPAD == 1 << 14 && CHIAKI_CONTROLLER_BUTTON_PS == 1 << 15);

// Must not overlap with ChiakiControllerButton
enum ChiakiControllerAnalogButton
{
	CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 = 1 << 16,
	CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 = 1 << 17
};

#define CHIAKI_PSN_ACCOUNT_ID_SIZE 8
#define CHIAKI_CONTROLLER_TOUCHES_MAX 2

using ChiakiControllerState = libchiaking::controllers::ControllerInput;

// The touch ids a button that touches half of the touchpad uses, as in the macOS app; nothing else hands them out
constexpr int8_t touchpad_left_half_id = 0x7e;
constexpr int8_t touchpad_right_half_id = 0x7f;
constexpr bool IsTouchpadHalf(int8_t id) { return id == touchpad_left_half_id || id == touchpad_right_half_id; }

// A touch's id, or -1 when there is no slot left for it
inline int8_t chiaki_touch_id(std::optional<uint8_t> id) { return id ? static_cast<int8_t>(*id) : -1; }

uint64_t chiaki_time_now_monotonic_us();
inline uint64_t chiaki_time_now_monotonic_ms() { return chiaki_time_now_monotonic_us() / 1000; }

enum ChiakiLogLevel
{
	CHIAKI_LOG_DEBUG = 1 << 4,
	CHIAKI_LOG_VERBOSE = 1 << 3,
	CHIAKI_LOG_INFO = 1 << 2,
	CHIAKI_LOG_WARNING = 1 << 1,
	CHIAKI_LOG_ERROR = 1 << 0
};

#define CHIAKI_LOG_ALL ((1 << 5) - 1)

typedef void (*ChiakiLogCb)(ChiakiLogLevel level, const char *msg, void *user);

struct ChiakiLog
{
	uint32_t level_mask;
	ChiakiLogCb cb;
	void *user;
};

char chiaki_log_level_char(ChiakiLogLevel level);
void chiaki_log_init(ChiakiLog *log, uint32_t level_mask, ChiakiLogCb cb, void *user);
void chiaki_log_cb_print(ChiakiLogLevel level, const char *msg, void *user);
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 3, 4)))
#endif
void chiaki_log(ChiakiLog *log, ChiakiLogLevel level, const char *fmt, ...);

#define CHIAKI_LOGD(log, ...) do { chiaki_log((log), CHIAKI_LOG_DEBUG, __VA_ARGS__); } while(0)
#define CHIAKI_LOGV(log, ...) do { chiaki_log((log), CHIAKI_LOG_VERBOSE, __VA_ARGS__); } while(0)
#define CHIAKI_LOGI(log, ...) do { chiaki_log((log), CHIAKI_LOG_INFO, __VA_ARGS__); } while(0)
#define CHIAKI_LOGW(log, ...) do { chiaki_log((log), CHIAKI_LOG_WARNING, __VA_ARGS__); } while(0)
#define CHIAKI_LOGE(log, ...) do { chiaki_log((log), CHIAKI_LOG_ERROR, __VA_ARGS__); } while(0)

#endif // CHIAKI_TYPES_H
