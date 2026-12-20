// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <streamsession.h>
#include <settings.h>
#include <controllermanager.h>

#include <corelibrary.h>

#include <QKeyEvent>
#include <QMutexLocker>
#include <QtMath>
#include <atomic>

#include <algorithm>

#include <cstring>

namespace consoles = libchiaking::consoles;
namespace controllers = libchiaking::controllers;
namespace media = libchiaking::media;
namespace platform = libchiaking::platform;
namespace play = libchiaking::play;
namespace users = libchiaking::users;
using controllers::AccelZero;

#define SETSU_UPDATE_INTERVAL_MS 4
#define STEAMDECK_UPDATE_INTERVAL_MS 4
#define STEAMDECK_HAPTIC_INTERVAL_MS 10 // check every interval
#define STEAMDECK_HAPTIC_CONNECT_DELAY_MS 1100
#define NEW_DPAD_TOUCH_INTERVAL_MS 500
#define DPAD_TOUCH_UPDATE_INTERVAL_MS 10
#define STICK_INPUT_INTERVAL_MS 4
#define CONNECTION_DETAILS_MS 1000

// The DualSense effect that leaves a trigger loose
static constexpr uint8_t trigger_released = 0x05;
#define STEAMDECK_HAPTIC_PACKETS_PER_ANALYSIS 4 // send packets every interval * packets per analysis
#define RUMBLE_HAPTICS_PACKETS_PER_RUMBLE 3
#define STEAMDECK_HAPTIC_SAMPLING_RATE 3000
// DualShock4 touchpad is 1920 x 942
#define PS4_TOUCHPAD_MAX_X 1920.0f
#define PS4_TOUCHPAD_MAX_Y 942.0f
// DualSense touchpad is 1919 x 1079
#define PS5_TOUCHPAD_MAX_X 1919.0f
#define PS5_TOUCHPAD_MAX_Y 1079.0f
#define SESSION_RETRY_SECONDS 20
#define HAPTIC_RUMBLE_MIN_STRENGTH 100
#define BITRATE_WINDOW_MS 1000

#define MICROPHONE_SAMPLES 480
#define FFMPEG_PACKET_PADDING 64
#ifdef Q_OS_LINUX
#define DUALSENSE_AUDIO_DEVICE_NEEDLE "DualSense"
#else
#define DUALSENSE_AUDIO_DEVICE_NEEDLE "Wireless Controller"
#endif
#if CHIAKI_GUI_ENABLE_SPEEX
#define ECHO_QUEUE_MAX 40
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
class SdeckHapticsWorker : public QObject
{
	public:
		SdeckHapticsWorker(SDeck *sdeck, QMutex *sdeck_mutex, ChiakiLog *log)
			: sdeck(sdeck), sdeck_mutex(sdeck_mutex), log(log)
		{
		}

		~SdeckHapticsWorker() override
		{
			Stop();
		}

		bool Start()
		{
			if(running || !sdeck || !sdeck_mutex)
				return false;

			const int num_channels = 2; // Left and right haptics
			const uint32_t samples_per_packet = 120 * sizeof(uint8_t) / (2.0 * sizeof(int16_t));
			sdeck_queue_segment = samples_per_packet * STEAMDECK_HAPTIC_PACKETS_PER_ANALYSIS;
			{
				QMutexLocker locker(sdeck_mutex);
				if(sdeck_haptic_init(sdeck, sdeck_queue_segment) < 0)
				{
					CHIAKI_LOGE(log, "Steam Deck Haptics Audio could not be connected :(");
					sdeck_haptic_fini(sdeck);
					return false;
				}
			}

			sdeck_haptics_senderl = static_cast<int16_t *>(calloc(sdeck_queue_segment, sizeof(int16_t)));
			if(!sdeck_haptics_senderl)
			{
				CHIAKI_LOGE(log, "Steam Deck Haptics senderl buf could not be allocated :(");
				sdeck_haptic_fini(sdeck);
				return false;
			}
			sdeck_haptics_senderr = static_cast<int16_t *>(calloc(sdeck_queue_segment, sizeof(int16_t)));
			if(!sdeck_haptics_senderr)
			{
				CHIAKI_LOGE(log, "Steam Deck Haptics senderr buf could not be allocated :(");
				sdeck_haptic_fini(sdeck);
				free(sdeck_haptics_senderl);
				sdeck_haptics_senderl = nullptr;
				return false;
			}

			CHIAKI_LOGI(log,
			            "Steam Deck Haptics Audio opened with %d channels @ %d Hz with %u samples per audio analysis.",
			            num_channels,
			            STEAMDECK_HAPTIC_SAMPLING_RATE,
			            sdeck_queue_segment);
			sdeck_hapticl.reserve(20);
			sdeck_hapticr.reserve(20);
			sdeck_last_haptic = chiaki_time_now_monotonic_ms();
			running = true;

			timer = new QTimer(this);
			connect(timer, &QTimer::timeout, this, [this] {
				ProcessQueuedHaptics();
			});
			timer->start(STEAMDECK_HAPTIC_PACKETS_PER_ANALYSIS * STEAMDECK_HAPTIC_INTERVAL_MS);
			return true;
		}

		void Stop()
		{
			running = false;
			if(timer)
			{
				timer->stop();
				delete timer;
				timer = nullptr;
			}
			sdeck_hapticl.clear();
			sdeck_hapticr.clear();
			if(sdeck_haptics_senderl)
			{
				free(sdeck_haptics_senderl);
				sdeck_haptics_senderl = nullptr;
			}
			if(sdeck_haptics_senderr)
			{
				free(sdeck_haptics_senderr);
				sdeck_haptics_senderr = nullptr;
			}
		}

		void EnqueueHaptics(haptic_packet_t packetl, haptic_packet_t packetr)
		{
			if(!running)
				return;
			sdeck_hapticl.enqueue(packetl);
			sdeck_hapticr.enqueue(packetr);
		}

	private:
		void ProcessQueuedHaptics()
		{
			if(!running || !sdeck_haptics_senderl || !sdeck_haptics_senderr)
				return;

			haptic_packet_t haptic_packetl = {}, haptic_packetr = {};
			bool changedl = false, changedr = false;
			for(uint64_t i = 0; i < STEAMDECK_HAPTIC_PACKETS_PER_ANALYSIS; i++)
			{
				uint64_t current_tick = sdeck_last_haptic + i * STEAMDECK_HAPTIC_INTERVAL_MS;
				if(!sdeck_hapticl.isEmpty())
				{
					uint64_t next_timestamp = sdeck_hapticl.head().timestamp;
					if(next_timestamp > (current_tick + STEAMDECK_HAPTIC_INTERVAL_MS))
						memset(sdeck_haptics_senderl + 30 * i, 0, 30 * sizeof(int16_t));
					else
					{
						haptic_packetl = sdeck_hapticl.dequeue();
						memcpy(sdeck_haptics_senderl + 30 * i, haptic_packetl.haptic_packet, 30 * sizeof(int16_t));
						changedl = true;
					}
				}
				else
					memset(sdeck_haptics_senderl + 30 * i, 0, 30 * sizeof(int16_t));

				if(!sdeck_hapticr.isEmpty())
				{
					uint64_t next_timestamp = sdeck_hapticr.head().timestamp;
					if(next_timestamp > (current_tick + STEAMDECK_HAPTIC_INTERVAL_MS))
						memset(sdeck_haptics_senderr + 30 * i, 0, 30 * sizeof(int16_t));
					else
					{
						haptic_packetr = sdeck_hapticr.dequeue();
						memcpy(sdeck_haptics_senderr + 30 * i, haptic_packetr.haptic_packet, 30 * sizeof(int16_t));
						changedr = true;
					}
				}
				else
					memset(sdeck_haptics_senderr + 30 * i, 0, 30 * sizeof(int16_t));
			}

			if(!changedl || sdeck_skipl)
				sdeck_skipl = false;
			else
			{
				int intervals = 0;
				{
					QMutexLocker locker(sdeck_mutex);
					intervals = play_pcm_haptic(sdeck, TRACKPAD_LEFT, sdeck_haptics_senderl, sdeck_queue_segment, STEAMDECK_HAPTIC_SAMPLING_RATE);
				}
				if(intervals < 0)
					CHIAKI_LOGE(log, "Failed to submit haptics audio to SteamDeck");
				else if(intervals == 2)
					sdeck_skipl = true;
			}
			if(!changedr || sdeck_skipr)
				sdeck_skipr = false;
			else
			{
				int intervals = 0;
				{
					QMutexLocker locker(sdeck_mutex);
					intervals = play_pcm_haptic(sdeck, TRACKPAD_RIGHT, sdeck_haptics_senderr, sdeck_queue_segment, STEAMDECK_HAPTIC_SAMPLING_RATE);
				}
				if(intervals < 0)
					CHIAKI_LOGE(log, "Failed to submit haptics audio to SteamDeck");
				else if(intervals == 2)
					sdeck_skipr = true;
			}
			sdeck_last_haptic = chiaki_time_now_monotonic_ms();
		}

		SDeck *sdeck = nullptr;
		QMutex *sdeck_mutex = nullptr;
		ChiakiLog *log = nullptr;
		QTimer *timer = nullptr;
		QQueue<haptic_packet_t> sdeck_hapticl;
		QQueue<haptic_packet_t> sdeck_hapticr;
		int16_t *sdeck_haptics_senderl = nullptr;
		int16_t *sdeck_haptics_senderr = nullptr;
		int sdeck_queue_segment = 0;
		uint64_t sdeck_last_haptic = 0;
		bool sdeck_skipl = false;
		bool sdeck_skipr = false;
		bool running = false;
};
#endif

static bool isLocalAddress(QString host)
{
    if(host.contains("."))
    {
        if(host.startsWith("10."))
            return true;
        else if(host.startsWith("192.168."))
            return true;
        for (int j = 16; j < 32; j++)
        {
            if(host.startsWith(QString("172.") + QString::number(j) + QString(".")))
                return true;
        }
    }
    else if(host.contains(":"))
    {
        if(host.startsWith("FC", Qt::CaseInsensitive))
            return true;
        if(host.startsWith("FD", Qt::CaseInsensitive))
            return true;
    }
    return false;
}

StreamSessionConnectInfo::StreamSessionConnectInfo(
		Settings *settings,
		ChiakiTarget target,
		QString host,
		QString nickname,
		QByteArray regist_key,
		QByteArray morning,
		QString initial_login_pin,
		QString duid,
		bool auto_regist,
		bool fullscreen, 
		bool zoom, 
		bool stretch)
	: settings(settings)
{
	key_map = settings->GetControllerMappingForDecoding();
	hw_decoder = settings->GetHardwareDecoder();
	hw_device_ctx = nullptr;
	audio_out_device = settings->GetAudioOutDevice();
	audio_in_device = settings->GetAudioInDevice();
	log_level_mask = settings->GetLogLevelMask();
	log_sanitize = settings->GetLogSanitize();
	audio_volume = settings->GetAudioVolume();
	log_file = CreateLogFilename();
	// local connection
	if(duid.isEmpty() && isLocalAddress(host))
	{
		video_profile = chiaki_target_is_ps5(target) ? settings->GetVideoProfileLocalPS5(): settings->GetVideoProfileLocalPS4();
		hdr_when_supported = settings->GetHdrLocalPS5();
	}
	// remote connection
	else
	{
		video_profile = chiaki_target_is_ps5(target) ? settings->GetVideoProfileRemotePS5(): settings->GetVideoProfileRemotePS4();
		hdr_when_supported = settings->GetHdrRemotePS5();
	}
	// Chosen in the console's editor, for the registered console these keys belong to
	for(const auto &registered : settings->GetRegisteredHosts())
	{
		if(!regist_key.isEmpty() && registered.GetRPRegistKey() == regist_key)
		{
			takion_version = settings->GetConsoleTakionVersion(registered.GetServerMAC());
			break;
		}
	}
	this->target = target;
	this->nickname = std::move(nickname);
	this->host = std::move(host);
	this->regist_key = std::move(regist_key);
	this->morning = std::move(morning);
	this->initial_login_pin = std::move(initial_login_pin);
	audio_buffer_size = settings->GetAudioBufferSize();
	this->fullscreen = fullscreen;
	this->zoom = zoom;
	this->stretch = stretch;
	const bool keyboard_controller_enabled_setting = settings->GetKeyboardEnabled();
	this->keyboard_controller_enabled = keyboard_controller_enabled_setting;
	this->keyboard_types = settings->GetKeyboardTypesOnConsole() && chiaki_target_is_ps5(target);
	this->reconnect_after_drop = settings->GetReconnectAfterDrop();
	this->audio_3d = settings->GetAudio3d();
	this->stick_options.dead_zone = static_cast<float>(std::clamp(settings->GetStickDeadZone(), 0, 50)) / 100.0f;
	this->stick_options.invert_right_y = settings->GetInvertRightStick();
	this->stick_options.swap = settings->GetSwapSticks();
	this->light_bar_color = settings->GetLightBarColor();
	const auto button_of = [](uint index) { return index > 0 && index <= 16 ? 1u << (index - 1) : 0u; };
	this->stick_gyro_mode = settings->GetStickGyroMode();
	this->stick_gyro_button = button_of(settings->GetStickGyroButton());
	this->stick_touch_button = button_of(settings->GetStickTouchButton());
	this->mouse_touch_enabled = settings->GetMouseTouchEnabled();
	this->enable_keyboard = false;
	this->enable_dualsense = true;
	this->enable_idr_on_fec_failure = settings->GetIDROnFECFailureEnabled();
	this->rumble_haptics_intensity = settings->GetRumbleHapticsIntensity();
	this->buttons_by_pos = settings->GetButtonsByPosition();
	this->start_mic_unmuted = settings->GetStartMicUnmuted();
	this->port_guessing_enabled = settings->GetPortGuessingEnabled();
	this->port_guess_count = settings->GetPortGuessCount();
	this->port_guess_socket_count = settings->GetPortGuessSocketCount();
	this->packet_loss_max = settings->GetPacketLossReportedMax();
	this->audio_video_disabled = settings->GetAudioVideoDisabled();
	this->haptic_override = settings->GetHapticOverride();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	this->enable_steamdeck_haptics = settings->GetSteamDeckHapticsEnabled();
	this->vertical_sdeck = settings->GetVerticalDeckEnabled();
#endif
#if CHIAKI_GUI_ENABLE_SPEEX
	this->speech_processing_enabled = settings->GetSpeechProcessingEnabled();
	this->noise_suppress_level = settings->GetNoiseSuppressLevel();
	this->echo_suppress_level = settings->GetEchoSuppressLevel();
#endif
	this->duid = std::move(duid);
	this->auto_regist = auto_regist;
	this->dpad_touch_increment = settings->GetDpadTouchEnabled() ? settings->GetDpadTouchIncrement(): 0;
	this->dpad_touch_shortcut1 = settings->GetDpadTouchShortcut1();
	if(this->dpad_touch_shortcut1 > 0)
		this->dpad_touch_shortcut1 = 1 << (this->dpad_touch_shortcut1 - 1);
	this->dpad_touch_shortcut2 = settings->GetDpadTouchShortcut2();
	if(this->dpad_touch_shortcut2 > 0)
		this->dpad_touch_shortcut2 = 1 << (this->dpad_touch_shortcut2 - 1);
	this->dpad_touch_shortcut3 = settings->GetDpadTouchShortcut3();
	if(this->dpad_touch_shortcut3 > 0)
		this->dpad_touch_shortcut3 = 1 << (this->dpad_touch_shortcut3 - 1);
	this->dpad_touch_shortcut4 = settings->GetDpadTouchShortcut4();
	if(this->dpad_touch_shortcut4 > 0)
		this->dpad_touch_shortcut4 = 1 << (this->dpad_touch_shortcut4 - 1);
}

#ifdef Q_OS_MACOS
static void MacMicRequestCb(Authorization authorization, void *user);
#endif
#if CHIAKI_GUI_ENABLE_SETSU
static void SessionSetsuCb(SetsuEvent *event, void *user);
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
static void SessionSDeckCb(SDeckEvent *event, void *user);
#endif

static play::Preferences PreferencesOf(const StreamSessionConnectInfo &connect_info)
{
	const ChiakiConnectVideoProfile &profile = connect_info.video_profile;
	const media::VideoCodec codec = !chiaki_target_is_ps5(connect_info.target) || profile.codec == CHIAKI_CODEC_H264
		? media::VideoCodec::h264
		: profile.codec == CHIAKI_CODEC_H265_HDR ? media::VideoCodec::h265_hdr : media::VideoCodec::h265;
	const auto picture = play::PictureRequest::create(profile.height, profile.max_fps,
		std::clamp(profile.bitrate, play::PictureRequest::minimum_bitrate_kbps, play::PictureRequest::maximum_bitrate_kbps), codec);
	if(!picture)
		throw ChiakiException(QString("Unsupported video settings: %1p at %2 fps").arg(profile.height).arg(profile.max_fps));

	const auto developer = play::DeveloperTuning::create({
		.disable_audio = (connect_info.audio_video_disabled & CHIAKI_AUDIO_DISABLED) != 0,
		.disable_video = (connect_info.audio_video_disabled & CHIAKI_VIDEO_DISABLED) != 0,
		.protocol_version = connect_info.takion_version ? std::optional<uint32_t>(connect_info.takion_version) : std::nullopt,
		.packet_loss_max = connect_info.packet_loss_max,
		.keyframe_on_lost_frame = connect_info.enable_idr_on_fec_failure,
		.nat_probe_sockets = static_cast<std::size_t>(std::max(connect_info.port_guess_socket_count, 0)),
	});
	if(!developer)
		throw ChiakiException("Invalid stream settings");
	const auto internet = play::InternetOptions::create(connect_info.port_guessing_enabled,
		static_cast<std::size_t>(std::max(connect_info.port_guess_count, 0)));
	if(!internet)
		throw ChiakiException("Invalid port guessing settings");

	play::Preferences preferences;
	preferences.picture = *picture;
	preferences.developer = *developer;
	preferences.internet = *internet;
	// The app reconnects by itself, showing the user what is going on
	preferences.reconnect_after_drop = connect_info.reconnect_after_drop;
	preferences.controls = play::ControlsRequest(play::ControllerChoice::console_default, play::FeedbackStyle::standard, true);
	return preferences;
}

static ChiakiQuitReason QuitReasonOf(play::EndReason::Cause cause)
{
	using Cause = play::EndReason::Cause;
	switch(cause)
	{
		case Cause::session_request_connection_refused:
			return CHIAKI_QUIT_REASON_SESSION_REQUEST_CONNECTION_REFUSED;
		case Cause::session_request_in_use:
			return CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE;
		case Cause::session_request_version_mismatch:
			return CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH;
		case Cause::session_request_truncated:
		case Cause::session_request_network_failure:
		case Cause::session_request_timeout:
		case Cause::session_request_invalid_response:
		case Cause::session_request_too_large:
		case Cause::session_request_refused:
			return CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN;
		case Cause::control_connection_refused:
			return CHIAKI_QUIT_REASON_CTRL_CONNECTION_REFUSED;
		case Cause::control_network_failure:
		case Cause::control_timeout:
			return CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED;
		case Cause::control_failed:
		case Cause::control_truncated:
		case Cause::control_invalid_response:
		case Cause::control_too_large:
		case Cause::control_refused:
		case Cause::control_handoff_failure:
			return CHIAKI_QUIT_REASON_CTRL_UNKNOWN;
		case Cause::pairing_rejected:
		case Cause::unpaired_console:
			return CHIAKI_QUIT_REASON_PSN_REGIST_FAILED;
		case Cause::connection_lost:
			return CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED;
		default:
			return CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN;
	}
}

static ChiakiQuitReason QuitReasonOf(const play::Outcome &outcome)
{
	using Reason = play::ConsoleQuit::Reason;
	if(outcome.quit())
	{
		switch(outcome.quit()->reason())
		{
			case Reason::stopped:
			case Reason::time_limit_reached:
			case Reason::trial_ended:
				return CHIAKI_QUIT_REASON_STOPPED;
			case Reason::session_request_unknown:
				return CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN;
			case Reason::session_request_connection_refused:
				return CHIAKI_QUIT_REASON_SESSION_REQUEST_CONNECTION_REFUSED;
			case Reason::console_in_use:
				return CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE;
			case Reason::remote_play_crashed:
				return CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_CRASH;
			case Reason::remote_play_version_mismatch:
				return CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH;
			case Reason::control_unknown:
				return CHIAKI_QUIT_REASON_CTRL_UNKNOWN;
			case Reason::control_connect_failed:
				return CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED;
			case Reason::control_connection_refused:
				return CHIAKI_QUIT_REASON_CTRL_CONNECTION_REFUSED;
			case Reason::stream_unknown:
				return CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN;
			case Reason::console_disconnected:
				return CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED;
			case Reason::console_shut_down:
				return CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN;
			case Reason::internet_pairing_failed:
				return CHIAKI_QUIT_REASON_PSN_REGIST_FAILED;
		}
	}
	if(outcome.succeeded() || outcome.was_left())
		return CHIAKI_QUIT_REASON_STOPPED;
	return outcome.cause() ? QuitReasonOf(*outcome.cause()) : CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN;
}

static QString QuitTextOf(const play::Outcome &outcome)
{
	if(outcome.quit() && !outcome.quit()->text().empty())
		return QString::fromStdString(outcome.quit()->text());
	const play::EndReason *reason = outcome.reason();
	return reason ? QString::fromStdString(reason->detail()) : QString();
}

static ChiakiQuitReason QuitReasonOf(const play::StartRefusal &refusal)
{
	using Kind = play::StartRefusal::Kind;
	switch(refusal.kind())
	{
		case Kind::cancelled:
			return CHIAKI_QUIT_REASON_STOPPED;
		case Kind::not_paired:
			return CHIAKI_QUIT_REASON_PSN_REGIST_FAILED;
		case Kind::console_unreachable:
			return CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED;
		default:
			return CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN;
	}
}

static QString QuitTextOf(const play::StartRefusal &refusal)
{
	using Kind = play::StartRefusal::Kind;
	switch(refusal.kind())
	{
		case Kind::busy:
			return QStringLiteral("Another session is running");
		case Kind::not_paired:
			return QStringLiteral("The console is not registered");
		case Kind::console_unreachable:
			return QStringLiteral("The console could not be reached");
		case Kind::remote_play_disabled:
			return QStringLiteral("Remote Play is turned off on the console");
		case Kind::sign_in_expired:
			return QStringLiteral("The PSN sign-in has expired");
		case Kind::needs_psn_sign_in:
			return QStringLiteral("Connecting over the internet needs a PSN sign-in");
		case Kind::invalid_preferences:
			return QStringLiteral("The stream settings aren't supported by this console");
		case Kind::host_refused:
			return QStringLiteral("The session could not be started");
		case Kind::launch_refused:
		case Kind::cancelled:
			break;
	}
	return {};
}

StreamSession::StreamSession(const StreamSessionConnectInfo &connect_info, QObject *parent)
	: QObject(parent),
		log(this, connect_info.log_level_mask, connect_info.log_file, connect_info.log_sanitize),
	core(connect_info.core),
	starter(connect_info.starter),
	preferences(PreferencesOf(connect_info)),
	target(connect_info.target),
	nickname(connect_info.nickname),
	regist_key(connect_info.regist_key),
	morning(connect_info.morning),
	duid(connect_info.duid),
	auto_regist(connect_info.auto_regist),
	audio_out(0),
	audio_in(0),
	haptics_output(0),
	haptics_handheld(0),
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	sdeck(nullptr),
#endif
#if CHIAKI_GUI_ENABLE_SPEEX
		echo_resampler_buf(nullptr),
		mic_resampler_buf(nullptr),
#endif
	haptics_resampler_buf(nullptr),
	rumble_multiplier(1),
	ps5_rumble_intensity(0x00),
	ps5_trigger_intensity(0x00),
	rumble_haptics_connected(false),
	rumble_haptics_on(false)
{
	mic_buf.buf = nullptr;
	connected = false;
	muted = true;
	mic_connected = false;
#ifdef Q_OS_MACOS
	mic_authorization = false;
#endif
	allow_unmute = false;
	dpad_regular = true;
	dpad_regular_touch_switched = false;
	rumble_haptics_intensity = RumbleHapticsIntensity::Off;
	input_block = 0;
	player_index = 0;
	memset(led_color, 0, sizeof(led_color));
	packet_loss_max = connect_info.packet_loss_max;
	try
	{
		video_decoder = std::make_unique<VideoDecoder>(GetChiakiLog(),
				chiaki_target_is_ps5(connect_info.target) ? connect_info.video_profile.codec : CHIAKI_CODEC_H264,
				connect_info.video_profile.max_fps, connect_info.hw_decoder, connect_info.hw_device_ctx,
				[this] { emit FfmpegFrameAvailable(); },
				[this](uint16_t frame, int cause) {
					if(const auto active = ActiveSession())
						active->video_rejected(frame, cause);
				});
	}
	catch(const Exception &e)
	{
		throw ChiakiException(QString("Failed to initialize FFMPEG Decoder:\n") + e.what());
	}
	audio_volume = connect_info.audio_volume;
	start_mic_unmuted = connect_info.start_mic_unmuted;
	audio_out_device_name = connect_info.audio_out_device;
	audio_in_device_name = connect_info.audio_in_device;

	if(auto encoder = media::MicrophoneEncoder::create())
		mic_encoder.emplace(std::move(encoder.value()));
	else
		CHIAKI_LOGE(GetChiakiLog(), "The microphone encoder could not be created");
#if CHIAKI_GUI_ENABLE_SPEEX
	speech_processing_enabled = connect_info.speech_processing_enabled;
	if(speech_processing_enabled)
	{
		echo_state = speex_echo_state_init(MICROPHONE_SAMPLES, MICROPHONE_SAMPLES * 10);
		preprocess_state = speex_preprocess_state_init(MICROPHONE_SAMPLES, MICROPHONE_SAMPLES * 100);
		int32_t noise_suppress_level = -1 * connect_info.noise_suppress_level;
		int32_t echo_suppress_level = -1 * connect_info.echo_suppress_level;
		speex_preprocess_ctl(preprocess_state, SPEEX_PREPROCESS_SET_ECHO_STATE, echo_state);
		speex_preprocess_ctl(preprocess_state, SPEEX_PREPROCESS_SET_NOISE_SUPPRESS, &noise_suppress_level);
		speex_preprocess_ctl(preprocess_state, SPEEX_PREPROCESS_GET_NOISE_SUPPRESS, &noise_suppress_level);
		CHIAKI_LOGI(GetChiakiLog(), "Noise suppress level is %i dB", noise_suppress_level);
		speex_preprocess_ctl(preprocess_state, SPEEX_PREPROCESS_SET_ECHO_SUPPRESS, &echo_suppress_level);
		speex_preprocess_ctl(preprocess_state, SPEEX_PREPROCESS_GET_ECHO_SUPPRESS, &echo_suppress_level);
		CHIAKI_LOGI(GetChiakiLog(), "Echo suppress level is %i dB", echo_suppress_level);
		CHIAKI_LOGI(GetChiakiLog(), "Started microphone echo cancellation and noise suppression");
	}
#endif
	audio_buffer_size = connect_info.audio_buffer_size;
	mouse_touch_enabled = connect_info.mouse_touch_enabled;
	keyboard_controller_enabled = connect_info.keyboard_controller_enabled;
	keyboard_types = connect_info.keyboard_types;
	audio_3d = connect_info.audio_3d;
	stick_options = connect_info.stick_options;
	light_bar_color = connect_info.light_bar_color;
	stick_gyro_mode = connect_info.stick_gyro_mode;
	stick_gyro_button = connect_info.stick_gyro_button;
	stick_touch_button = connect_info.stick_touch_button;
	stick_timer = new QTimer(this);
	stick_timer->setTimerType(Qt::PreciseTimer);
	stick_timer->setInterval(STICK_INPUT_INTERVAL_MS);
	connect(stick_timer, &QTimer::timeout, this, &StreamSession::SendFeedbackState);
	host = connect_info.host;
	dpad_touch_shortcut1 = connect_info.dpad_touch_shortcut1;
	dpad_touch_shortcut2 = connect_info.dpad_touch_shortcut2;
	dpad_touch_shortcut3 = connect_info.dpad_touch_shortcut3;
	dpad_touch_shortcut4 = connect_info.dpad_touch_shortcut4;
	haptic_override = connect_info.haptic_override;
	if(connect_info.duid.isEmpty())
	{
		if(connect_info.regist_key.size() != consoles::PairingKeys::registration_key_size)
			throw ChiakiException("RegistKey invalid");
		if(connect_info.morning.size() != consoles::PairingKeys::remote_play_key_size)
			throw ChiakiException("Morning invalid");
	}

	if(chiaki_target_is_ps5(connect_info.target))
	{
		PS_TOUCHPAD_MAX_X = PS5_TOUCHPAD_MAX_X;
		PS_TOUCHPAD_MAX_Y = PS5_TOUCHPAD_MAX_Y;
	}
	else
	{
		PS_TOUCHPAD_MAX_X = PS4_TOUCHPAD_MAX_X;
		PS_TOUCHPAD_MAX_Y = PS4_TOUCHPAD_MAX_Y;
	}

	keyboard_state.set_idle();
	touch_state.set_idle();
	touch_tracker=QMap<int, uint8_t>();
	mouse_touch_id=-1;
	dpad_touch_id =-1;
	dpad_touch_state.set_idle();
	dpad_touch_value = QPair<uint16_t, uint16_t>(0,0);
	dpad_touch_increment = connect_info.dpad_touch_increment;
	dpad_touch_timer = new QTimer(this);
	connect(dpad_touch_timer, &QTimer::timeout, this, &StreamSession::DpadSendFeedbackState);
	dpad_touch_timer->setInterval(DPAD_TOUCH_UPDATE_INTERVAL_MS);
	dpad_touch_stop_timer = new QTimer(this);
	dpad_touch_stop_timer->setSingleShot(true);
	connect(dpad_touch_stop_timer, &QTimer::timeout, this, [this]{
		if(dpad_touch_id >= 0)
		{
			dpad_touch_timer->stop();
			dpad_touch_state.stop_touch((uint8_t)dpad_touch_id);
			dpad_touch_id = -1;
			SendFeedbackState();
		}
	});
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	enable_steamdeck_haptics = connect_info.enable_steamdeck_haptics;
#endif

#if CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	connect(ControllerManager::GetInstance(), &ControllerManager::AvailableControllersUpdated, this, &StreamSession::UpdateGamepads);
	connect(ControllerManager::GetInstance(), &ControllerManager::AudioOutputDeviceAdded, this, [this](const QString &name) {
		// haptics_resampler_buf is only allocated when DualSense features are on
		if(haptics_output > 0 || !haptics_resampler_buf || !name.contains(DUALSENSE_AUDIO_DEVICE_NEEDLE))
			return;
		for(auto controller : controllers)
		{
			if(controller->IsDualSense() || controller->IsDualSenseEdge())
			{
				// Restart the retries rather than trying once: the device may not open for a
				// moment after it appears, and the retries from connecting may have run out
				WaitHaptics();
				return;
			}
		}
	});
	connect(this, &StreamSession::DualSenseIntensityChanged, ControllerManager::GetInstance(), &ControllerManager::SetDualSenseIntensity);
	if(connect_info.buttons_by_pos)
		ControllerManager::GetInstance()->SetButtonsByPos();
#endif
#if CHIAKI_GUI_ENABLE_SETSU
	setsu_motion_device = nullptr;
	setsu_state.set_idle();
	setsu_accel_zero = AccelZero::inactive(false);
	setsu_real_accel = AccelZero::inactive(true);
	setsu_ids=QMap<QPair<QString, SetsuTrackingId>, uint8_t>();
	orient_dirty = true;
	orient_tracker = {};
	setsu = setsu_new();
	auto timer = new QTimer(this);
	connect(timer, &QTimer::timeout, this, [this]{
		setsu_poll(setsu, SessionSetsuCb, this);
		if(orient_dirty)
		{
			orient_tracker.apply(setsu_state.state());
			SendFeedbackState();
			orient_dirty = false;
		}
	});
	timer->start(SETSU_UPDATE_INTERVAL_MS);
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	sdeck_state.set_idle();
	sdeck = sdeck_new();
	// no concept of hotplug for Steam Deck so turn off if not detected immediately
	if(!sdeck)
		CHIAKI_LOGI(GetChiakiLog(), "Steam Deck not found ... Steam Deck native features disabled\n\n");
	else
	{
		CHIAKI_LOGI(GetChiakiLog(), "Connected Steam Deck ... gyro online\n\n");
		vertical_sdeck = connect_info.vertical_sdeck;
		sdeck_accel_zero = AccelZero::inactive(false);
		sdeck_real_accel = AccelZero::inactive(true);
		sdeck_orient_tracker = {};
		sdeck_orient_dirty = true;

		auto sdeck_timer = new QTimer(this);
		connect(sdeck_timer, &QTimer::timeout, this, [this]{
			if (!sdeck_mutex.tryLock())
				return;
			{
				sdeck_read(sdeck, SessionSDeckCb, this);
			}
			sdeck_mutex.unlock();
			if(sdeck_orient_dirty)
			{
				sdeck_orient_tracker.apply(sdeck_state.state());
				SendFeedbackState();
				sdeck_orient_dirty = false;
			}
		});
		sdeck_timer->start(STEAMDECK_UPDATE_INTERVAL_MS);
	}
#endif
	key_map = connect_info.key_map;
	if (connect_info.enable_dualsense)
	{
		InitHaptics();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		// Connect Steam Deck haptics with a delay to give other potential haptics time to set up
		if(sdeck)
		{
			haptics_handheld++;
			QTimer::singleShot(STEAMDECK_HAPTIC_CONNECT_DELAY_MS, this, &StreamSession::ConnectSdeckHaptics);
		}
#endif
		rumble_haptics_intensity = connect_info.rumble_haptics_intensity;
		ConnectRumbleHaptics();
	}
	UpdateGamepads();
	QTimer *packet_loss_timer = new QTimer(this);
	packet_loss_timer->setInterval(200);
	packet_loss_timer->start();
	connect(packet_loss_timer, &QTimer::timeout, this, &StreamSession::UpdateStatistics);

	StartAudioOutDrainThread();
}

StreamSession::~StreamSession()
{
	StopWaveform();
	mic_active.storeRelaxed(false);
	StopAudioOutDrainThread();
	if(audio_out)
		SDL_CloseAudioDevice(audio_out);
	{
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_buf.clear();
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}
	if(audio_in)
		SDL_CloseAudioDevice(audio_in);

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	StopSdeckHaptics();
#endif

	// Prepare log for shutdown BEFORE joining session threads
	// This prevents crashes from log callbacks during shutdown
	log.PrepareShutdown();

	// Quitting the app while streaming (Cmd-Q, for one) deletes the session without Stop() first,
	// and the wait would otherwise never end. Everything the core calls has to outlive this.
	if(session_thread)
	{
		Stop();
		session_thread->wait();
		delete session_thread;
	}
#if CHIAKI_GUI_ENABLE_SPEEX
	if(speech_processing_enabled)
	{
		speex_echo_state_destroy(echo_state);
		speex_preprocess_state_destroy(preprocess_state);
	}
#endif
#if CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	QMetaObject::invokeMethod(this, [this]() {
		for(auto controller : controllers)
		{
			const uint8_t clear_effect[10] = { 0 };
			controller->SetTriggerEffects(0x05, clear_effect, 0x05, clear_effect);
			controller->SetRumble(0,0);
			controller->Unref();
		}
	});
#endif
#if CHIAKI_GUI_ENABLE_SETSU
	setsu_free(setsu);
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	sdeck_free(sdeck);
#endif
	if (haptics_output > 0)
	{
		SDL_CloseAudioDevice(haptics_output);
		haptics_output = 0;
	}
	if (haptics_resampler_buf)
	{
		free(haptics_resampler_buf);
		haptics_resampler_buf = nullptr;
	}
	if(mic_buf.buf)
	{
		free(mic_buf.buf);
		mic_buf.buf = nullptr;
	}
#if CHIAKI_GUI_ENABLE_SPEEX
	if(speech_processing_enabled)
	{
		{
			QMutexLocker locker(&echo_to_cancel_mutex);
			echo_to_cancel.clear();
		}
		if(mic_resampler_buf)
		{
			free(mic_resampler_buf);
			mic_resampler_buf = nullptr;
		}
		if(echo_resampler_buf)
		{
			free(echo_resampler_buf);
			echo_resampler_buf = nullptr;
		}
	}
#endif
}

void StreamSession::Start()
{
	// A retry that was already on its way when the user stopped
	if(stopped.load())
		return;
	if(!connect_timer.isValid())
		connect_timer.start();
	if(session_thread)
	{
		// A retry: the session it replaces has ended and this is only the thread finishing
		session_thread->wait();
		delete session_thread;
	}
	if(!duid.isEmpty())
		core->ReloadSignIn();
	// Settings can only be read from this thread
	if(!console_to_play && !regist_key.isEmpty())
		console_to_play = core->ConsoleWithKeys(regist_key, morning, target, nickname, host);
	start_stop = {};
	session_thread = QThread::create([this, stop = start_stop.token()] { RunSession(stop); });
	session_thread->setObjectName("stream-session");
	session_thread->start();
}

std::shared_ptr<consoles::Console> StreamSession::PairOverInternet(const platform::StopToken &stop, users::PsUser &user)
{
	const auto device = consoles::DeviceUid::parse(duid.toStdString());
	const auto generation = chiaki_target_is_ps5(target) ? consoles::Generation::ps5 : consoles::Generation::ps4;
	const std::string name = nickname.isEmpty() ? consoles::ConsoleName::of(generation).text() : nickname.toStdString();
	const auto listed = !device ? std::nullopt : device->is_main_ps4()
		? std::optional<consoles::AccountConsole>(consoles::AccountConsole::main_ps4())
		: consoles::AccountConsole::create(*device, name, generation, true);
	if(!listed)
	{
		CHIAKI_LOGE(GetChiakiLog(), "The console's PSN id is not valid: %s", qPrintable(duid));
		return nullptr;
	}
	auto paired = core->Chiaki().consoles().pair_over_the_internet(user, *listed, nullptr, stop);
	if(!paired)
	{
		CHIAKI_LOGE(GetChiakiLog(), "Registering over PSN failed");
		return nullptr;
	}
	return paired.value();
}

auto StreamSession::StartOnCore(const platform::StopToken &stop)
	-> libchiaking::Expected<std::shared_ptr<play::Session>, play::StartRefusal>
{
	using play::StartRefusal;
	if(starter)
		return starter(*this, *this, preferences);
	if(duid.isEmpty())
	{
		const auto player = console_to_play ? core->PlayerOf(*console_to_play) : nullptr;
		if(!player)
			return libchiaking::unexpected(StartRefusal::not_paired());
		auto address = consoles::Host::create(host.toStdString(), console_to_play->generation());
		if(address && console_to_play->last_address() != address.value())
			static_cast<void>(console_to_play->moved_to(std::move(address.value())));
		return console_to_play->start(player, preferences, *this, *this, consoles::Route::home, stop);
	}

	const auto player = core->PsnUser();
	if(!player)
		return libchiaking::unexpected(StartRefusal::needs_psn_sign_in());
	const auto console = console_to_play ? console_to_play : PairOverInternet(stop, *player);
	if(!console)
		return libchiaking::unexpected(StartRefusal::not_paired());
	if(auto_regist)
	{
		emit AutoRegistSucceeded(CoreLibrary::MacOf(*console), QString::fromStdString(console->name()));
		return libchiaking::unexpected(StartRefusal::cancelled());
	}
	emit NicknameReceived(QString::fromStdString(console->name()));
	return console->start(player, preferences, *this, *this, consoles::Route::internet, stop);
}

void StreamSession::RunSession(platform::StopToken stop)
{
	auto started = StartOnCore(stop);
	if(!started)
	{
		const ChiakiQuitReason reason = QuitReasonOf(started.error());
		const QString text = QuitTextOf(started.error());
		const PsnFailure failure = started.error().kind() == play::StartRefusal::Kind::cancelled ? PsnFailure::None
			: started.error().kind() == play::StartRefusal::Kind::console_unreachable ? PsnFailure::ConsoleUnreachable : PsnFailure::Other;
		// A refusal comes back at once and would come back the same, so there's no point retrying
		QMetaObject::invokeMethod(this, [this, reason, text, failure] { SessionEnded(reason, text, failure, false); }, Qt::QueuedConnection);
		return;
	}
	const auto active = std::move(started.value());
	if(audio_3d)
		static_cast<void>(active->set_audio_3d(true));
	{
		QMutexLocker lock(&core_session_mutex);
		core_session = active;
	}
	if(stop.stop_requested())
		static_cast<void>(active->leave());
	active->wait_until_ended();
	QMutexLocker lock(&core_session_mutex);
	core_session.reset();
}

std::shared_ptr<play::Session> StreamSession::ActiveSession() const
{
	{
		QMutexLocker lock(&core_session_mutex);
		if(core_session)
			return core_session;
	}
	// Callbacks can arrive before Start's thread has been given the session it started
	return core && core->IsOpen() ? core->Chiaki().play().live() : nullptr;
}

void StreamSession::Stop()
{
	stopped.store(true);
	mic_active.storeRelaxed(false);
	start_stop.request_stop();
	if(const auto active = ActiveSession())
		static_cast<void>(active->leave());
}

void StreamSession::GoToBed()
{
	if(const auto active = ActiveSession())
		static_cast<void>(active->leave(play::Leave::rest_console));
}

void StreamSession::ToggleMute()
{
	if(!allow_unmute)
		return;
	const auto active = ActiveSession();
	if(!mic_connected)
	{
#ifdef Q_OS_MACOS
		if(!mic_authorization)
		{
			macMicPermission(MacMicRequestCb, this);
			return;
		}
#endif
#if CHIAKI_GUI_ENABLE_SPEEX
		if(speech_processing_enabled)
		{
			//Use 1 channel for SPEEX processing and then mix to 2 channels
			InitMic(1, media::MicrophoneEncoder::sample_rate);
		}
		else
			InitMic(2, media::MicrophoneEncoder::sample_rate);
#else
		InitMic(2, media::MicrophoneEncoder::sample_rate);
#endif
			if(!audio_in)
			{
				CHIAKI_LOGE(GetChiakiLog(), "Microphone initialization failed, leaving microphone muted");
				return;
			}
			if(!active || !active->microphone().connect())
			{
				CHIAKI_LOGE(GetChiakiLog(), "The console's microphone channel could not be opened");
				return;
			}
			mic_connected = true;
		}
	if(!active || !active->microphone().set_muted(!muted))
	{
		CHIAKI_LOGE(GetChiakiLog(), "The microphone could not be switched");
		return;
	}
	muted = !muted;
	QMetaObject::invokeMethod(this, [this]() {
		for(auto controller : controllers)
			controller->SetDualsenseMic(muted);
	});
	if(audio_in)
		SDL_PauseAudioDevice(audio_in, muted);
	emit MutedChanged();
}

void StreamSession::SetLoginPIN(const QString &pin)
{
	const auto active = ActiveSession();
	auto code = libchiaking::AccessCode::parse(pin.toStdString());
	if(!code)
	{
		CHIAKI_LOGE(GetChiakiLog(), "Login PIN is not %zu digits", libchiaking::AccessCode::digits);
		return;
	}
	if(!active || !active->login_pin().submit(std::move(*code)))
		CHIAKI_LOGE(GetChiakiLog(), "Login PIN could not be sent");
}

void StreamSession::GoHome()
{
	if(const auto active = ActiveSession())
		static_cast<void>(active->go_home());
}

void StreamSession::HandleMousePressEvent(QMouseEvent *event)
{
	if(!mouse_touch_enabled)
		return;
	// left button for touchpad gestures, others => touchpad click
	if (event->button() != Qt::MouseButton::LeftButton)
		keyboard_state.state().buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
	SendFeedbackState();
}

void StreamSession::HandleMouseReleaseEvent(QMouseEvent *event)
{
	if(!mouse_touch_enabled)
		return;
	// left button => end of touchpad gesture
	if (event->button() == Qt::LeftButton)
	{
		if(mouse_touch_id >= 0)
		{
			keyboard_state.stop_touch((uint8_t)mouse_touch_id);
			mouse_touch_id = -1;
		}
	}
	keyboard_state.state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
	SendFeedbackState();
}

void StreamSession::HandleMouseMoveEvent(QMouseEvent *event, qreal width, qreal height)
{
	if(!mouse_touch_enabled)
		return;
	// left button with move => touchpad gesture, otherwise ignore
	if (event->buttons() == Qt::LeftButton)
	{
		float x = std::clamp(0.0, event->scenePosition().x(), width);
		float y = std::clamp(0.0, event->scenePosition().y(), height);
		float psx = x * (PS_TOUCHPAD_MAX_X / width);
		float psy = y * (PS_TOUCHPAD_MAX_Y / height);
		// if touch id is set, move, otherwise start
		if(mouse_touch_id >= 0)
			keyboard_state.move_touch((uint8_t)mouse_touch_id, (uint16_t)psx, (uint16_t)psy);
		else
			mouse_touch_id=chiaki_touch_id(keyboard_state.start_touch((uint16_t)psx, (uint16_t)psy));	
	}
	SendFeedbackState();
}

void StreamSession::SendTypedKeys()
{
	if(const auto active = ActiveSession())
		static_cast<void>(active->send_keyboard(typed_keys.State()));
}

void StreamSession::ReleaseTypedKeys()
{
	if(typed_keys.ReleaseAll())
		SendTypedKeys();
}

void StreamSession::TypeKey(QKeyEvent *event)
{
	if(event->isAutoRepeat())
		return;
	const bool down = event->type() == QEvent::Type::KeyPress;
#if defined(Q_OS_MACOS)
	const uint16_t usage = HidKeyboard::UsageFromMacKeyCode(event->nativeVirtualKey());
	// macOS reports no release for a key let go while Command is held
	if(down && event->modifiers().testFlag(Qt::ControlModifier) && event->key() != Qt::Key_Control)
		return;
#elif defined(Q_OS_WIN)
	const uint16_t usage = HidKeyboard::UsageFromWindowsScanCode(event->nativeScanCode());
#else
	// X11 and Wayland number keys 8 above the kernel
	const uint16_t usage = event->nativeScanCode() > 8 ? HidKeyboard::UsageFromEvdev(event->nativeScanCode() - 8) : 0;
#endif
	bool changed;
	if(usage == HidKeyboard::caps_lock)
	{
#if defined(Q_OS_MACOS)
		// A press is the light going on and a release it going off
		changed = typed_keys.SetCapsLock(down);
#else
		changed = down && typed_keys.SetCapsLock(!(typed_keys.State().leds() & play::KeyboardState::caps_lock));
#endif
	}
	else
		changed = typed_keys.Press(usage, down);
	if(changed)
		SendTypedKeys();
}

void StreamSession::setAudio3d(bool enabled)
{
	const auto active = ActiveSession();
	if(active && !active->set_audio_3d(enabled))
		CHIAKI_LOGW(GetChiakiLog(), "3D audio could not be switched");
}

void StreamSession::setConsoleKeyboardText(const QString &text)
{
	const auto active = ActiveSession();
	if(active && !active->keyboard().set_text(text.toStdString()))
		CHIAKI_LOGW(GetChiakiLog(), "The console's keyboard did not take the text");
}

void StreamSession::finishConsoleKeyboard(const QString &text, bool accept)
{
	const auto active = ActiveSession();
	if(!active || !active->keyboard().active())
		return;
	if(!accept)
	{
		static_cast<void>(active->keyboard().reject());
		return;
	}
	setConsoleKeyboardText(text);
	static_cast<void>(active->keyboard().accept());
}

void StreamSession::HandleKeyboardEvent(QKeyEvent *event)
{
	if(keyboard_types)
	{
		TypeKey(event);
		return;
	}
	if(!keyboard_controller_enabled)
		return;
	if(key_map.contains(Qt::Key(event->key())) == false)
		return;

	if(event->isAutoRepeat())
		return;

	int button = key_map[Qt::Key(event->key())];
	bool press_event = event->type() == QEvent::Type::KeyPress;

	switch(button)
	{
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_L2:
			keyboard_state.state().l2 = press_event ? 0xff : 0;
			break;
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_R2:
			keyboard_state.state().r2 = press_event ? 0xff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP):
			keyboard_state.state().right_y = press_event ? -0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN):
			keyboard_state.state().right_y = press_event ? 0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP):
			keyboard_state.state().right_x = press_event ? 0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN):
			keyboard_state.state().right_x = press_event ? -0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP):
			keyboard_state.state().left_y = press_event ? -0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN):
			keyboard_state.state().left_y = press_event ? 0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP):
			keyboard_state.state().left_x = press_event ? 0x7fff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN):
			keyboard_state.state().left_x = press_event ? -0x7fff : 0;
			break;
		default:
			if(press_event)
				keyboard_state.state().buttons |= button;
			else
				keyboard_state.state().buttons &= ~button;
			break;
	}

	SendFeedbackState();
}

void StreamSession::HandleTouchEvent(QTouchEvent *event, qreal width, qreal height)
{
	//unset touchpad (we will set it if user touches edge of screen)
	touch_state.state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;

	const QList<QTouchEvent::TouchPoint> touchPoints = event->points();

	for (const QTouchEvent::TouchPoint &touchPoint : touchPoints)
	{
		int id = touchPoint.id();
		switch (touchPoint.state())
		{
			//skip unchanged touchpoints
			case QEventPoint::State::Stationary:
				continue;
			case QEventPoint::State::Pressed:
			case QEventPoint::State::Updated:
			{
				float norm_x = std::clamp(0.0, touchPoint.scenePosition().x() / width, 1.0);
				float norm_y = std::clamp(0.0, touchPoint.scenePosition().y() / height, 1.0);

				// Touching edges of screen is a touchpad click
				if(norm_x <= 0.05 || norm_x >= 0.95 || norm_y <= 0.05 || norm_y >= 0.95)
					touch_state.state().buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
				else if(touch_tracker.empty()) // Double tap is a touchpad click
				{
					if(double_tap_timer.isValid() && double_tap_timer.elapsed() < 500)
						touch_state.state().buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
					double_tap_timer.restart();
				}
				// Scale to PS TouchPad since that's what PS Console expects
				float psx = norm_x * PS_TOUCHPAD_MAX_X;
				float psy = norm_y * PS_TOUCHPAD_MAX_Y;
				auto it = touch_tracker.find(id);
				if(it == touch_tracker.end())
				{
					int8_t cid = chiaki_touch_id(touch_state.start_touch((uint16_t)psx, (uint16_t)psy));
					// if cid < 0 => already too many multi-touches
					if(cid >= 0)
						touch_tracker[id] = (uint8_t)cid;
					else
						break;
				}
				else
					touch_state.move_touch(it.value(), (uint16_t)psx, (uint16_t)psy);
				break;
			}
			case QEventPoint::State::Released:
			{
				for(auto it=touch_tracker.begin(); it!=touch_tracker.end(); it++)
				{
					if(it.key() == id)
					{
						touch_state.stop_touch(it.value());
						touch_tracker.erase(it);
						break;
					}
				}
				break;
			}
		}
	}
	SendFeedbackState();
}

void StreamSession::HandleDpadTouchEvent(ChiakiControllerState *state, bool placeholder)
{
	ChiakiControllerState placeholder_touch_state;
	if(!placeholder)
		dpad_touch_timer->start();
	if(state->state().buttons & CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT)
	{
		state->state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT;
		if(dpad_touch_id < 0)
		{
			dpad_touch_value = QPair<uint16_t, uint16_t>((uint16_t)(0), (uint16_t)(PS_TOUCHPAD_MAXY / 2));
			dpad_touch_id = chiaki_touch_id(dpad_touch_state.start_touch(dpad_touch_value.first, dpad_touch_value.second));
			if(dpad_touch_stop_timer->isActive() && !placeholder)
				dpad_touch_stop_timer->stop();
			return;
		}
		if(dpad_touch_stop_timer->isActive() && !placeholder)
			dpad_touch_stop_timer->stop();
		if(dpad_touch_value.first < dpad_touch_increment)
			dpad_touch_value.first = 0;
		else
			dpad_touch_value.first -= dpad_touch_increment;
		dpad_touch_state.move_touch(dpad_touch_id, dpad_touch_value.first, dpad_touch_value.second);
		return;
	}
	if(state->state().buttons & CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT)
	{
		state->state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT;
		// starting new touch
		if(dpad_touch_id < 0)
		{
			dpad_touch_value = QPair<uint16_t, uint16_t>((uint16_t)(PS_TOUCHPAD_MAXX), (uint16_t)(PS_TOUCHPAD_MAXY / 2));
			dpad_touch_id = chiaki_touch_id(dpad_touch_state.start_touch(dpad_touch_value.first, dpad_touch_value.second));
			if(dpad_touch_stop_timer->isActive() && !placeholder)
				dpad_touch_stop_timer->stop();
			return;
		}
		if(dpad_touch_stop_timer->isActive() && !placeholder)
			dpad_touch_stop_timer->stop();
		if(dpad_touch_value.first > (PS_TOUCHPAD_MAXX - dpad_touch_increment))
			dpad_touch_value.first = PS_TOUCHPAD_MAXX;
		else
			dpad_touch_value.first += dpad_touch_increment;
		dpad_touch_state.move_touch(dpad_touch_id, dpad_touch_value.first, dpad_touch_value.second);
		return;
	}
	if(state->state().buttons & CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN)
	{
		state->state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN;
		// starting new touch
		if(dpad_touch_id < 0)
		{
			dpad_touch_value = QPair<uint16_t, uint16_t>((uint16_t)(PS_TOUCHPAD_MAXX / 2), (uint16_t)(PS_TOUCHPAD_MAXY));
			dpad_touch_id = chiaki_touch_id(dpad_touch_state.start_touch(dpad_touch_value.first, dpad_touch_value.second));
			if(dpad_touch_stop_timer->isActive() && !placeholder)
				dpad_touch_stop_timer->stop();
			return;
		}
		if(dpad_touch_stop_timer->isActive() && !placeholder)
			dpad_touch_stop_timer->stop();
		if(dpad_touch_value.second > PS_TOUCHPAD_MAXY - dpad_touch_increment)
			dpad_touch_value.second = PS_TOUCHPAD_MAXY;
		else
			dpad_touch_value.second += dpad_touch_increment;
		dpad_touch_state.move_touch(dpad_touch_id, dpad_touch_value.first, dpad_touch_value.second);
		return;
	}
	if(state->state().buttons & CHIAKI_CONTROLLER_BUTTON_DPAD_UP)
	{
		state->state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_DPAD_UP;
		// starting new touch
		if(dpad_touch_id < 0)
		{
			dpad_touch_value = QPair<uint16_t, uint16_t>((uint16_t)(PS_TOUCHPAD_MAXX / 2), (uint16_t)(0));
			dpad_touch_id = chiaki_touch_id(dpad_touch_state.start_touch(dpad_touch_value.first, dpad_touch_value.second));
			if(dpad_touch_stop_timer->isActive() && !placeholder)
				dpad_touch_stop_timer->stop();
			return;
		}
		if(dpad_touch_stop_timer->isActive() && !placeholder)
			dpad_touch_stop_timer->stop();
		if(dpad_touch_value.second < dpad_touch_increment)
			dpad_touch_value.second = 0;
		else
			dpad_touch_value.second -= dpad_touch_increment;
		dpad_touch_state.move_touch(dpad_touch_id, dpad_touch_value.first, dpad_touch_value.second);
		return;
	}
	CHIAKI_LOGW(GetChiakiLog(), "Dpad Touch event called without dpad press, ignoring...");
}

void StreamSession::UpdateGamepads()
{
#if CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	for(auto controller_id : controllers.keys())
	{
		auto controller = controllers[controller_id];
		if(!controller->IsConnected())
		{
			CHIAKI_LOGI(log.GetChiakiLog(), "Controller %d disconnected", controller->GetDeviceID());
			controllers.remove(controller_id);
			stick_inputs.remove(controller_id);
			if (controller->IsDualSense() || controller->IsDualSenseEdge())
			{
				DisconnectHaptics();
			}
			if (controller_id == waveform_controller)
				StopWaveform();
			if (!controller->IsHandheld() && !controller->IsSteamVirtualUnmasked())
			{
				haptics_handheld++;
			}
			controller->Unref();
		}
	}

	const auto available_controllers = ControllerManager::GetInstance()->GetAvailableControllers();
	for(auto controller_id : available_controllers)
	{
		if(!controllers.contains(controller_id))
		{
			auto controller = ControllerManager::GetInstance()->OpenController(controller_id);
			if(!controller)
			{
				CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open controller %d", controller_id);
				continue;
			}
			CHIAKI_LOGI(log.GetChiakiLog(), "Controller %d opened: \"%s\"", controller_id, controller->GetName().toLocal8Bit().constData());
			connect(controller, &Controller::StateChanged, this, &StreamSession::SendFeedbackState);
			connect(controller, &Controller::MicButtonPush, this, &StreamSession::ToggleMute);
			controllers[controller_id] = controller;
			if(light_bar_color >= 0)
			{
				const uint8_t color[3] = {static_cast<uint8_t>(light_bar_color >> 16), static_cast<uint8_t>(light_bar_color >> 8), static_cast<uint8_t>(light_bar_color)};
				controller->ChangeLEDColor(color);
			}
			bool has_motion = controller->HasMotionSensors();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
			has_motion = has_motion || sdeck;
#endif
			StickGyroMode gyro_mode = stick_gyro_mode;
			if(gyro_mode == StickGyroMode::Automatic)
				gyro_mode = has_motion ? StickGyroMode::Off : StickGyroMode::WhileHeld;
			stick_inputs[controller_id].Configure({
				.gyro_mode = gyro_mode,
				.gyro_button = stick_gyro_button,
				.touch_button = controller->HasTouchpad() ? 0 : stick_touch_button,
				.touchpad_width = PS_TOUCHPAD_MAX_X,
				.touchpad_height = PS_TOUCHPAD_MAX_Y,
			});
			if(controller->IsHandheld())
			{
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
				// let sdeck handle haptics bc sdeck works even if Steam is running whereas checking via SDL only works if Steam is not running
				if(!sdeck)
					haptics_handheld++;
#else
				haptics_handheld++;
#endif
			}
			if (!controller->IsHandheld() && !controller->IsSteamVirtualUnmasked())
			{
				haptics_handheld--;
			}
			QTimer::singleShot(1000, this, [this, controller_id] {
				// The controller may have been removed (and released) before this fires
				// (e.g. a quick disconnect), so re-look it up instead of capturing a raw pointer.
				auto controller = controllers.value(controller_id);
				if(!controller)
					return;
				controller->ChangePlayerIndex(player_index);
				controller->ChangeLEDColor(led_color);
			});
			if (controller->IsDualSense() || controller->IsDualSenseEdge())
			{
				uint8_t trigger_intensity = (ps5_trigger_intensity < 0) ? 0xF0 : ps5_trigger_intensity;
				uint8_t rumble_intensity = (ps5_rumble_intensity < 0) ? 0x0F : ps5_rumble_intensity;
				controller->SetDualsenseMic(muted);
				if(this->haptics_output > 0)
					continue;
				if(waveform_controller < 0)
					StartWaveform(controller_id);
				// Connect haptics audio device with a delay to give the sound system time to set up
				QTimer::singleShot(1000, this, &StreamSession::WaitHaptics);
			}
		}
	}
	SendFeedbackState();
#endif
}

void StreamSession::WaitHaptics()
{
	haptics_retry_attempt = 0;
	RetryHaptics(++haptics_retry_generation);
}

void StreamSession::RetryHaptics(quint64 generation)
{
	if(generation != haptics_retry_generation)
		return;
	ConnectHaptics();
	if(this->haptics_output > 0)
		return;
	// The audio device can take a moment to open after it appears, so keep trying with a growing
	// delay; one that appears later still is picked up when SDL reports it. A DualSense on battery
	// has no audio device to wait for
	bool possibly_wired_dualsense = false;
	for(auto controller : controllers)
	{
		if((controller->IsDualSense() || controller->IsDualSenseEdge()) && !controller->IsWireless())
		{
			possibly_wired_dualsense = true;
			break;
		}
	}
	static const int retry_delays_ms[] = { 500, 1000, 1000, 2000, 2000, 4000, 4000 };
	if(!possibly_wired_dualsense || haptics_retry_attempt >= std::size(retry_delays_ms))
		return;
	QTimer::singleShot(retry_delays_ms[haptics_retry_attempt++], this, [this, generation] { RetryHaptics(generation); });
}

ChiakiControllerState StreamSession::ControllersState()
{
	ChiakiControllerState merged;
	merged.set_idle();
	const uint64_t now = chiaki_time_now_monotonic_us();
	bool tick = false;
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
	{
		StickInput &stick = stick_inputs[it.key()];
		ChiakiControllerState state = it.value()->GetState();
		AdjustSticks(state, stick_options);
		merged = merged.merged(stick.Apply(state, now));
		tick = tick || stick.NeedsTick();
	}
	if(!tick)
		stick_timer->stop();
	else if(!stick_timer->isActive())
		stick_timer->start();
	return merged;
}

void StreamSession::DpadSendFeedbackState()
{
	ChiakiControllerState state;
	state.set_idle();

#if CHIAKI_GUI_ENABLE_SETSU
	// setsu is the one that potentially has gyro/accel/orient so copy that directly first
	state = setsu_state;
#endif

	state = state.merged(ControllersState());

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	state = state.merged(sdeck_state);
#endif
	state = state.merged(keyboard_state);
	state = state.merged(touch_state);

	if(input_block)
	{
		// Only unblock input after all buttons were released
		if(input_block == 2 && !state.state().buttons)
			input_block = 0;
		else
		{
			state.set_idle();
			keyboard_state.set_idle();
		}
	}
	if((dpad_touch_shortcut1 || dpad_touch_shortcut2 || dpad_touch_shortcut3 || dpad_touch_shortcut4) && (!dpad_touch_shortcut1 || (state.state().buttons & dpad_touch_shortcut1)) && (!dpad_touch_shortcut2 || (state.state().buttons & dpad_touch_shortcut2)) && (!dpad_touch_shortcut3 || (state.state().buttons & dpad_touch_shortcut3)) && (!dpad_touch_shortcut4 || (state.state().buttons & dpad_touch_shortcut4)))
	{
		if(!dpad_regular_touch_switched)
		{
			dpad_regular_touch_switched = true;
			dpad_regular = !dpad_regular;
		}
	}
	else
		dpad_regular_touch_switched = false;
	if(dpad_touch_increment && !dpad_regular && (state.state().buttons & (CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN | CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT | CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT | CHIAKI_CONTROLLER_BUTTON_DPAD_UP)))
	{
		HandleDpadTouchEvent(&state, true);
	}
	else
	{
		if(dpad_touch_id >= 0 && !dpad_touch_stop_timer->isActive())
			dpad_touch_stop_timer->start(NEW_DPAD_TOUCH_INTERVAL_MS);
	}
	state = state.merged(dpad_touch_state);
	SendControllerState(state);
}

void StreamSession::SendFeedbackState()
{
	ChiakiControllerState state;
	state.set_idle();

#if CHIAKI_GUI_ENABLE_SETSU
	// setsu is the one that potentially has gyro/accel/orient so copy that directly first
	state = setsu_state;
#endif

	state = state.merged(ControllersState());

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	state = state.merged(sdeck_state);
#endif
	state = state.merged(keyboard_state);
	state = state.merged(touch_state);

	if(input_block)
	{
		// Only unblock input after all buttons were released
		if(input_block == 2 && !state.state().buttons)
			input_block = 0;
		else
		{
			state.set_idle();
			keyboard_state.set_idle();
		}
	}
	if((dpad_touch_shortcut1 || dpad_touch_shortcut2 || dpad_touch_shortcut3 || dpad_touch_shortcut4) && (!dpad_touch_shortcut1 || (state.state().buttons & dpad_touch_shortcut1)) && (!dpad_touch_shortcut2 || (state.state().buttons & dpad_touch_shortcut2)) && (!dpad_touch_shortcut3 || (state.state().buttons & dpad_touch_shortcut3)) && (!dpad_touch_shortcut4 || (state.state().buttons & dpad_touch_shortcut4)))
	{
		if(!dpad_regular_touch_switched)
		{
			dpad_regular_touch_switched = true;
			dpad_regular = !dpad_regular;
		}
	}
	else
		dpad_regular_touch_switched = false;
	if(dpad_touch_increment && !dpad_regular && (state.state().buttons & (CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN | CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT | CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT | CHIAKI_CONTROLLER_BUTTON_DPAD_UP)))
	{
		HandleDpadTouchEvent(&state);
	}
	else
	{
		if(dpad_touch_id >= 0 && !dpad_touch_stop_timer->isActive())
			dpad_touch_stop_timer->start(NEW_DPAD_TOUCH_INTERVAL_MS);
	}
	state = state.merged(dpad_touch_state);
	SendControllerState(state);
}

void StreamSession::InitAudio(unsigned int channels, unsigned int rate)
{
	StopAudioOutDrainThread();
	allow_unmute = true;
	// Only for the first audio: a later format change must not switch the microphone
	if(std::exchange(start_mic_unmuted, false))
		ToggleMute();
	if(audio_out)
	{
		SDL_CloseAudioDevice(audio_out);
		audio_out = 0;
	}
	{
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_buf.clear();
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}

	SDL_AudioSpec spec = {0};
	spec.freq = rate;
	spec.channels = channels;
	spec.format = AUDIO_S16SYS;
	audio_out_sample_size = sizeof(int16_t) * channels;
	spec.samples = audio_buffer_size / audio_out_sample_size;

	SDL_AudioSpec obtained;
	audio_out = SDL_OpenAudioDevice(audio_out_device_name.isEmpty() ? nullptr : qUtf8Printable(audio_out_device_name), false, &spec, &obtained, false);
	if(!audio_out)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open Audio Output Device '%s': %s", qPrintable(audio_out_device_name), SDL_GetError());
		if(audio_out_device_name.isEmpty())
			return;
		audio_out_device_name.clear();
		audio_out = SDL_OpenAudioDevice(nullptr, false, &spec, &obtained, false);
		if(!audio_out)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open default Audio Output Device: %s", SDL_GetError());
			return;
		}
	}
	if(audio_out_device_name.isEmpty())
		audio_out_device_name = "Auto";

	if(obtained.format != spec.format || obtained.channels != spec.channels || obtained.freq != spec.freq)
		CHIAKI_LOGW(log.GetChiakiLog(),
			"Audio output '%s' opened with converted format %#x, %u channels @ %u Hz (requested %#x, %u channels @ %u Hz)",
			qPrintable(audio_out_device_name), obtained.format, obtained.channels, obtained.freq, spec.format, spec.channels, spec.freq);

	{
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_buf.resize((int)(audio_buffer_size * 8));
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}

	SDL_PauseAudioDevice(audio_out, 0);
	StartAudioOutDrainThread();
	audio_ready.store(true);

	CHIAKI_LOGI(log.GetChiakiLog(), "Audio Device '%s' opened with %u channels @ %d Hz, buffer size %u",
				qPrintable(audio_out_device_name), obtained.channels, obtained.freq, obtained.size);
}

void StreamSession::InitMic(unsigned int channels, unsigned int rate)
{
	auto clear_mic_buffers = [this]() {
		if(mic_buf.buf)
		{
			free(mic_buf.buf);
			mic_buf.buf = nullptr;
		}
		{
			QMutexLocker locker(&mic_ring_mutex);
			mic_ring_buf.clear();
			mic_ring_read_pos = 0;
			mic_ring_write_pos = 0;
			mic_ring_fill = 0;
			mic_ring_drain_queued = false;
			mic_ring_overflow_logged = false;
		}
#if CHIAKI_GUI_ENABLE_SPEEX
		if(mic_resampler_buf)
		{
			free(mic_resampler_buf);
			mic_resampler_buf = nullptr;
		}
		if(echo_resampler_buf)
		{
			free(echo_resampler_buf);
			echo_resampler_buf = nullptr;
		}
		{
			QMutexLocker locker(&echo_to_cancel_mutex);
			echo_to_cancel.clear();
		}
#endif
	};

	if(audio_in)
	{
		SDL_CloseAudioDevice(audio_in);
		audio_in = 0;
	}

	clear_mic_buffers();

	mic_buf.current_byte = 0;
	int16_t mic_buf_size = channels * MICROPHONE_SAMPLES;
	mic_buf.size_bytes = mic_buf_size * sizeof(int16_t);
	mic_buf.buf = (int16_t*) calloc(mic_buf_size, sizeof(int16_t));
	if(!mic_buf.buf)
	{
		CHIAKI_LOGE(GetChiakiLog(), "Could not allocate memory for mic buf, aborting mic startup");
		return;
	}
	{
		QMutexLocker locker(&mic_ring_mutex);
		mic_ring_buf.resize((int)(mic_buf.size_bytes * 8));
		mic_ring_read_pos = 0;
		mic_ring_write_pos = 0;
		mic_ring_fill = 0;
		mic_ring_drain_queued = false;
		mic_ring_overflow_logged = false;
	}

#if CHIAKI_GUI_ENABLE_SPEEX
	if(speech_processing_enabled)
	{
		if(SDL_BuildAudioCVT(&mic_speex_cvt, AUDIO_S16SYS, 1, 48000, AUDIO_S16SYS, 2, 48000) < 0)
		{
			CHIAKI_LOGE(GetChiakiLog(), "Failed to build mic audio converter: %s", SDL_GetError());
			clear_mic_buffers();
			return;
		}
		mic_speex_cvt.len = mic_buf.size_bytes;
		mic_resampler_buf = (uint8_t*) calloc(mic_speex_cvt.len * mic_speex_cvt.len_mult, sizeof(uint8_t));
		if(!mic_resampler_buf)
		{
			CHIAKI_LOGE(GetChiakiLog(), "Mic resampler buf could not be created, aborting mic startup");
			clear_mic_buffers();
			return;
		}

		if(SDL_BuildAudioCVT(&echo_speex_cvt, AUDIO_S16SYS, 2, 48000, AUDIO_S16SYS, 1, 48000) < 0)
		{
			CHIAKI_LOGE(GetChiakiLog(), "Failed to build echo audio converter: %s", SDL_GetError());
			clear_mic_buffers();
			return;
		}
		echo_speex_cvt.len = mic_speex_cvt.len * mic_speex_cvt.len_ratio;
		echo_resampler_buf = (uint8_t*) calloc(echo_speex_cvt.len * echo_speex_cvt.len_mult, sizeof(uint8_t));
		if(!echo_resampler_buf)
		{
			CHIAKI_LOGE(GetChiakiLog(), "Echo resampler buf could not be created, aborting mic startup");
			clear_mic_buffers();
			return;
		}
	}
#endif

	SDL_AudioSpec spec = {0};
	spec.freq = rate;
	spec.channels = channels;
	spec.format = AUDIO_S16SYS;
	spec.samples = audio_buffer_size / 4;
	spec.callback = [](void *userdata, Uint8 *stream, int len) {
		auto s = static_cast<StreamSession*>(userdata);
		s->QueueMicData(stream, (size_t)len);
	};
	spec.userdata = this;

	SDL_AudioSpec obtained;
	audio_in = SDL_OpenAudioDevice(audio_in_device_name.isEmpty() ? nullptr : qUtf8Printable(audio_in_device_name), true, &spec, &obtained, false);
	if(!audio_in)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open Microphone '%s': %s", qPrintable(audio_in_device_name), SDL_GetError());
		if(audio_in_device_name.isEmpty())
		{
			clear_mic_buffers();
			return;
		}
		audio_in_device_name.clear();
		audio_in = SDL_OpenAudioDevice(nullptr, true, &spec, &obtained, false);
		if(!audio_in)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open default Microphone: %s", SDL_GetError());
			clear_mic_buffers();
			return;
		}
	}

	if(audio_in_device_name.isEmpty())
		audio_in_device_name = "Auto";

	if(obtained.format != spec.format || obtained.channels != spec.channels || obtained.freq != spec.freq)
		CHIAKI_LOGW(log.GetChiakiLog(),
			"Microphone '%s' opened with converted format %#x, %u channels @ %u Hz (requested %#x, %u channels @ %u Hz)",
			qPrintable(audio_in_device_name), obtained.format, obtained.channels, obtained.freq, spec.format, spec.channels, spec.freq);

	CHIAKI_LOGI(log.GetChiakiLog(), "Microphone '%s' opened with %u channels @ %u Hz, buffer size %u",
			qPrintable(audio_in_device_name), obtained.channels, obtained.freq, obtained.size);
}

void StreamSession::QueueMicData(const uint8_t *micdata, size_t micdata_size)
{
	bool schedule_drain = false;
	if(!mic_active.loadRelaxed())
		return;

	{
		QMutexLocker locker(&mic_ring_mutex);
		size_t capacity = (size_t)mic_ring_buf.size();
		if(capacity == 0 || micdata_size == 0)
			return;

		if(micdata_size >= capacity)
		{
			micdata += micdata_size - capacity;
			micdata_size = capacity;
			mic_ring_read_pos = 0;
			mic_ring_write_pos = 0;
			mic_ring_fill = 0;
		}
		else if(micdata_size > capacity - mic_ring_fill)
		{
			size_t bytes_to_drop = micdata_size - (capacity - mic_ring_fill);
			mic_ring_read_pos = (mic_ring_read_pos + bytes_to_drop) % capacity;
			mic_ring_fill -= bytes_to_drop;
			if(!mic_ring_overflow_logged)
			{
				CHIAKI_LOGW(log.GetChiakiLog(), "Mic ring buffer overflow, dropping stale captured audio");
				mic_ring_overflow_logged = true;
			}
		}

		size_t first_copy = qMin(micdata_size, capacity - mic_ring_write_pos);
		memcpy(mic_ring_buf.data() + mic_ring_write_pos, micdata, first_copy);
		if(micdata_size > first_copy)
			memcpy(mic_ring_buf.data(), micdata + first_copy, micdata_size - first_copy);
		mic_ring_write_pos = (mic_ring_write_pos + micdata_size) % capacity;
		mic_ring_fill += micdata_size;

		if(!mic_ring_drain_queued)
		{
			mic_ring_drain_queued = true;
			schedule_drain = true;
		}
	}

	if(schedule_drain)
	{
		QMetaObject::invokeMethod(this, [this]() {
			DrainMicRingBuffer();
		});
	}
}

void StreamSession::DrainMicRingBuffer()
{
	while(true)
	{
		QByteArray micdata;
		{
			QMutexLocker locker(&mic_ring_mutex);
			if(mic_ring_fill == 0)
			{
				mic_ring_drain_queued = false;
				mic_ring_overflow_logged = false;
				return;
			}

			size_t capacity = (size_t)mic_ring_buf.size();
			size_t chunk_size = qMin(mic_ring_fill, capacity - mic_ring_read_pos);
			micdata = QByteArray(mic_ring_buf.constData() + mic_ring_read_pos, (int)chunk_size);
			mic_ring_read_pos = (mic_ring_read_pos + chunk_size) % capacity;
			mic_ring_fill -= chunk_size;
		}

		if(!mic_active.loadRelaxed())
		{
			QMutexLocker locker(&mic_ring_mutex);
			mic_ring_drain_queued = false;
			mic_ring_buf.clear();
			mic_ring_read_pos = 0;
			mic_ring_write_pos = 0;
			mic_ring_fill = 0;
			mic_ring_overflow_logged = false;
			return;
		}

		ReadMic(micdata);
	}
}

#if CHIAKI_GUI_ENABLE_SPEEX
bool StreamSession::ProcessMicFrame(int16_t *echo_buf)
{
	if(!speech_processing_enabled)
	{
		SendMicFrame(mic_buf.buf);
		return true;
	}

	SDL_AudioCVT cvt = mic_speex_cvt;
	cvt.len = mic_buf.size_bytes;
	cvt.buf = mic_resampler_buf;

	QByteArray echo_data;
	{
		QMutexLocker locker(&echo_to_cancel_mutex);
		if(!echo_to_cancel.isEmpty())
			echo_data = echo_to_cancel.dequeue();
	}

	if(!echo_data.isEmpty())
	{
		auto echo = reinterpret_cast<const int16_t *>(echo_data.constData());
		speex_echo_cancellation(echo_state, mic_buf.buf, echo, echo_buf);
		speex_preprocess_run(preprocess_state, echo_buf);
		memcpy(mic_resampler_buf, echo_buf, mic_buf.size_bytes);
	}
	else
	{
		speex_preprocess_run(preprocess_state, mic_buf.buf);
		memcpy(mic_resampler_buf, mic_buf.buf, mic_buf.size_bytes);
	}

	if(SDL_ConvertAudio(&cvt) != 0)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to resample mic audio: %s", SDL_GetError());
		return false;
	}

	SendMicFrame(reinterpret_cast<int16_t *>(mic_resampler_buf));
	return true;
}
#endif

void StreamSession::ReadMic(const QByteArray &micdata)
{
	if(!mic_active.loadRelaxed())
		return;
#if CHIAKI_GUI_ENABLE_SPEEX
	QByteArray echo_buf_storage(mic_buf.size_bytes, 0);
	auto echo_buf = reinterpret_cast<int16_t *>(echo_buf_storage.data());
#endif
	const uint8_t *micdata_ptr = reinterpret_cast<const uint8_t *>(micdata.constData());
	size_t micdata_size = (size_t)micdata.size();
	uint32_t mic_bytes_left = mic_buf.size_bytes - mic_buf.current_byte;
	// Don't send mic data if muted
	if(muted)
		return;
	size_t bytes_read = micdata_size;
	if(bytes_read == 0)
		return;
	if(bytes_read < mic_bytes_left)
	{
		memcpy((uint8_t *)mic_buf.buf + mic_buf.current_byte, micdata_ptr, bytes_read);
		mic_buf.current_byte += bytes_read;
	}
	else
	{
		memcpy((uint8_t *)mic_buf.buf + mic_buf.current_byte, micdata_ptr, mic_bytes_left);
#if CHIAKI_GUI_ENABLE_SPEEX
		if(!ProcessMicFrame(echo_buf))
			return;
#else
	    SendMicFrame(mic_buf.buf);
#endif
		bytes_read -= mic_bytes_left;
		uint32_t frames = bytes_read / mic_buf.size_bytes;
		for (int i = 0; i < frames; i++)
		{
			memcpy((uint8_t *)mic_buf.buf, micdata_ptr + mic_bytes_left + i * mic_buf.size_bytes, mic_buf.size_bytes);
#if CHIAKI_GUI_ENABLE_SPEEX
			if(!ProcessMicFrame(echo_buf))
				return;
#else
	    SendMicFrame(mic_buf.buf);
#endif
		}
		mic_buf.current_byte = bytes_read % mic_buf.size_bytes;
		if(mic_buf.current_byte == 0)
			return;
		memcpy((uint8_t *)mic_buf.buf, micdata_ptr + mic_bytes_left + frames * mic_buf.size_bytes, mic_buf.current_byte);
	}
}
void StreamSession::InitHaptics()
{
	haptics_output = 0;
	haptics_buffer_size = 480; //10ms * number of ms delay configured
	haptics_resampler_buf = nullptr;
#ifdef Q_OS_LINUX
	// Haptics work most reliably with Pipewire, so try to use that if available
	SDL_SetHint("SDL_AUDIODRIVER", "pipewire");
#endif

#ifdef Q_OS_LINUX
	if (!strstr(SDL_GetCurrentAudioDriver(), "pipewire"))
	{
		CHIAKI_LOGW(
			log.GetChiakiLog(),
			"Haptics output is not using Pipewire, this may not work reliably. (was: '%s')",
			SDL_GetCurrentAudioDriver());
	}
#endif

	SDL_AudioCVT cvt;
	if(SDL_BuildAudioCVT(&haptics_cvt, AUDIO_S16SYS, 4, 3000, AUDIO_S16SYS, 4, 48000) < 0)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to build haptics audio converter: %s", SDL_GetError());
		return;
	}
	haptics_cvt.len = 240;  // 10 16bit stereo samples
	haptics_resampler_buf = (uint8_t*) calloc(haptics_cvt.len * haptics_cvt.len_mult, sizeof(uint8_t));
	if(!haptics_resampler_buf)
		CHIAKI_LOGE(log.GetChiakiLog(),"Haptics resampler buf could not be allocated");
}

void StreamSession::DisconnectHaptics()
{
	haptics_retry_generation++;
	if (this->haptics_output > 0)
	{
		SDL_CloseAudioDevice(haptics_output);
		this->haptics_output = 0;
	}
	// A DualSense still connected over Bluetooth takes the haptics the USB one had
	QMetaObject::invokeMethod(this, &StreamSession::TryWaveform, Qt::QueuedConnection);
}

void StreamSession::TryWaveform()
{
	if(waveform_controller >= 0 || haptics_output > 0)
		return;
	for(auto id : controllers.keys())
	{
		auto controller = controllers.value(id);
		if(controller && (controller->IsDualSense() || controller->IsDualSenseEdge()))
		{
			StartWaveform(id);
			if(waveform_controller >= 0)
				return;
		}
	}
}

void StreamSession::StartWaveform(int controller_id)
{
	auto controller = controllers.value(controller_id);
	if(!controller || !controller->SetWaveformMode(true))
		return;
	{
		QMutexLocker locker(&waveform_mutex);
		waveform.Reset();
	}
	waveform_outgoing.reset();
	waveform_controller = controller_id;
	waveform_on.store(true);
	if(!waveform_timer)
	{
		waveform_timer = new QTimer(this);
		waveform_timer->setTimerType(Qt::PreciseTimer);
		connect(waveform_timer, &QTimer::timeout, this, &StreamSession::PumpWaveform);
	}
	// Started when a whole report is held; see PushHapticsFrame
	CHIAKI_LOGI(log.GetChiakiLog(), "DualSense haptics over Bluetooth on controller %d", controller_id);
}

void StreamSession::StopWaveform()
{
	if(waveform_controller < 0)
		return;
	waveform_on.store(false);
	if(waveform_timer)
		waveform_timer->stop();
	waveform_pumping.store(false);
	if(auto controller = controllers.value(waveform_controller); controller && !waveform_paused)
		controller->SetWaveformMode(false);
	waveform_paused = false;
	waveform_controller = -1;
	waveform_outgoing.reset();
	QMutexLocker locker(&waveform_mutex);
	waveform.Reset();
}

void StreamSession::PumpWaveform()
{
	auto controller = controllers.value(waveform_controller);
	if(!controller)
	{
		StopWaveform();
		return;
	}
	if(!waveform_on.load())
	{
		waveform_timer->stop();
		waveform_pumping.store(false);
		return;
	}
	const uint64_t now = chiaki_time_now_monotonic_ms();
	for(;;)
	{
		// A report that waited past its time would play late, so it goes
		if(waveform_outgoing && now - waveform_taken_ms > DualSenseWave::stale_ms)
			waveform_outgoing.reset();
		if(!waveform_outgoing)
		{
			QMutexLocker locker(&waveform_mutex);
			waveform.Expire(now);
			DualSenseWave::Report report;
			if(!waveform.Peek(report))
			{
				// Nothing to send: sleep until PushHapticsFrame has a whole report again
				waveform_timer->stop();
				waveform_pumping.store(false);
				return;
			}
			waveform.Take();
			waveform_outgoing = report;
			waveform_taken_ms = now;
		}
		// Refused while the controller has no room; tried again on the next tick
		if(!controller->SendWaveform(waveform_outgoing->data(), waveform_outgoing->size()))
			return;
		waveform_outgoing.reset();
	}
}

void StreamSession::ConnectRumbleHaptics()
{
	if(rumble_haptics_connected)
		return;
	rumble_haptics = {};
	rumble_haptics.reserve(20);
	connect(this, &StreamSession::RumbleHapticPushed, this, &StreamSession::QueueRumbleHaptics);
	auto rumble_haptics_interval = RUMBLE_HAPTICS_PACKETS_PER_RUMBLE * 10;
	auto rumble_haptics_timer = new QTimer(this);
	connect(rumble_haptics_timer, &QTimer::timeout, this, [this]{
		bool changed = false;
		uint32_t strength = 0;
		for(size_t i = 0; i < RUMBLE_HAPTICS_PACKETS_PER_RUMBLE; i++)
		{
			if(!rumble_haptics.isEmpty())
				strength += rumble_haptics.dequeue();
		}
		strength /= RUMBLE_HAPTICS_PACKETS_PER_RUMBLE;
		QMetaObject::invokeMethod(this, [this, strength]() {
			for(auto controller : controllers)
			{
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
				if(haptics_handheld < 1 && (controller->IsHandheld() || (sdeck && controller->IsSteamVirtualUnmasked())))
#else
				if(haptics_handheld < 1 && controller->IsHandheld())
#endif
					continue;

				if(strength > 0 || rumble_haptics_on)
					controller->SetHapticRumble(strength, strength);
			}
		});
		rumble_haptics_on = strength > 0 ? true : false;
	});
	rumble_haptics_timer->start(rumble_haptics_interval);
	rumble_haptics_connected = true;
}

void StreamSession::QueueRumbleHaptics(uint16_t strength)
{
	if(!rumble_haptics_connected)
		return;
	rumble_haptics.enqueue(strength);
}

void StreamSession::ConnectHaptics()
{
	if (this->haptics_output > 0)
	{
		CHIAKI_LOGW(this->log.GetChiakiLog(), "Haptics already connected to an attached DualSense controller, ignoring additional controllers.");
		return;
	}
	if (!haptics_resampler_buf)
	{
		CHIAKI_LOGW(this->log.GetChiakiLog(), "Haptics resampler buf wasn't allocated, can't use haptics.");
		return;
	}
#ifdef Q_OS_MACOS
	CHIAKI_LOGW(this->log.GetChiakiLog(), "If haptics aren't working, please configure your DualSense audio device as quadrophonic in Applications/Utitilities/Audio Midi Setup on your Mac");
#endif
	SDL_AudioSpec want, have;
	SDL_zero(want);
	want.freq = 48000;
	want.format = AUDIO_S16SYS;
	want.channels = 4;
	want.samples = haptics_buffer_size;
	want.callback = NULL;

	const char *device_name = nullptr;
	for (int i=0; i < SDL_GetNumAudioDevices(0); i++)
	{
		device_name = SDL_GetAudioDeviceName(i, 0);
		if (!device_name || !strstr(device_name, DUALSENSE_AUDIO_DEVICE_NEEDLE))
		{
			continue;
		}
		haptics_output = SDL_OpenAudioDevice(device_name, 0, &want, &have, 0);
		if (haptics_output == 0)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Could not open SDL Audio Device %s for haptics output: %s", device_name, SDL_GetError());
			continue;
		}
		SDL_PauseAudioDevice(haptics_output, 0);
		CHIAKI_LOGI(log.GetChiakiLog(), "Haptics Audio Device '%s' opened with %d channels @ %d Hz, buffer size %u (driver=%s)", device_name, have.channels, have.freq, have.size, SDL_GetCurrentAudioDriver());
		// The controller was plugged in: its audio carries the haptics now
		QMetaObject::invokeMethod(this, &StreamSession::StopWaveform);
		QMetaObject::invokeMethod(this, [this]() {
			const uint8_t clear_effect[10] = { 0 };
			for(auto controller : controllers)
			{
				if(controller->IsDualSense() || controller->IsDualSenseEdge())
					controller->SetTriggerEffects(0x05, clear_effect, 0x05, clear_effect);
			}
		});
		return;
	}
	CHIAKI_LOGW(log.GetChiakiLog(), "DualSense features were enabled and a DualSense is connected, but could not find the DualSense audio device!");
	return;
}

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
void StreamSession::ConnectSdeckHaptics()
{
	if(!enable_steamdeck_haptics || !sdeck || sdeck_haptics_thread)
		return;

	qRegisterMetaType<haptic_packet_t>();
	sdeck_haptics_thread = new QThread(this);
	sdeck_haptics_worker = new SdeckHapticsWorker(sdeck, &sdeck_mutex, log.GetChiakiLog());
	sdeck_haptics_worker->moveToThread(sdeck_haptics_thread);
	connect(sdeck_haptics_thread, &QThread::started, sdeck_haptics_worker, [this] {
		if (!sdeck_haptics_worker->Start()) {
			QMetaObject::invokeMethod(this, [this] {
				StopSdeckHaptics();
			}, Qt::QueuedConnection);
		}
	});
	connect(this,
	        &StreamSession::SdeckHapticPushed,
	        sdeck_haptics_worker,
	        [this](haptic_packet_t packetl, haptic_packet_t packetr) {
		        if(sdeck_haptics_worker)
			        sdeck_haptics_worker->EnqueueHaptics(packetl, packetr);
	        },
	        Qt::QueuedConnection);
	sdeck_haptics_thread->start();
}

void StreamSession::StopSdeckHaptics()
{
	if(!sdeck_haptics_thread)
		return;
	QThread *thread = sdeck_haptics_thread;
	SdeckHapticsWorker *worker = sdeck_haptics_worker;
	if (worker) {
		QMetaObject::invokeMethod(worker, [worker, thread] {
			worker->Stop();
			delete worker;
			thread->quit();
		}, Qt::QueuedConnection);
	} else {
		thread->quit();
	}
	thread->wait();
	sdeck_haptics_thread = nullptr;
	sdeck_haptics_worker = nullptr;
	delete thread;
}
#endif

void StreamSession::PushAudioFrame(const int16_t *og_buf, size_t samples_count)
{
	if(!audio_ready.load() || !audio_out || !audio_volume)
		return;

	QByteArray buf((int)(samples_count * audio_out_sample_size), 0);

	// qDebug() << "Audio queue" << (SDL_GetQueuedAudioSize(audio_out) / audio_out_sample_size / samples_count) * 10 << "ms";
	// If the SDL queue runs away, drop the stale backlog and resume from the latest frame.
	if(SDL_GetQueuedAudioSize(audio_out) > 3 * audio_buffer_size)
	{
		CHIAKI_LOGW(log.GetChiakiLog(), "Audio queue exceeded latency threshold, clearing queued audio");
		SDL_ClearQueuedAudio(audio_out);
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}
	if(audio_volume < SDL_MIX_MAXVOLUME)
		SDL_MixAudioFormat((uint8_t *)buf.data(), reinterpret_cast<const uint8_t *>(og_buf), AUDIO_S16SYS, buf.size(), audio_volume);
	else
		memcpy(buf.data(), og_buf, (size_t)buf.size());
#if CHIAKI_GUI_ENABLE_SPEEX
	// change samples to mono for processing with SPEEX
	if(echo_resampler_buf && speech_processing_enabled && !muted)
	{
		if(buf.size() != (int)(mic_buf.size_bytes * 2))
		{
			CHIAKI_LOGW(log.GetChiakiLog(),
				"Skipping echo reference frame with unexpected size %d, expected %u",
				buf.size(), mic_buf.size_bytes * 2);
			goto queue_audio;
		}
		SDL_AudioCVT cvt = echo_speex_cvt;
		cvt.len = mic_buf.size_bytes * 2;
		cvt.buf = echo_resampler_buf;
		memcpy(echo_resampler_buf, buf.constData(), mic_buf.size_bytes * 2);
		if(SDL_ConvertAudio(&cvt) != 0)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to resample echo audio: %s", SDL_GetError());
			return;
		}
		QByteArray echo_frame(reinterpret_cast<const char *>(echo_resampler_buf), cvt.len_cvt);
		QMutexLocker locker(&echo_to_cancel_mutex);
		if(echo_to_cancel.size() >= ECHO_QUEUE_MAX)
			echo_to_cancel.dequeue();
		echo_to_cancel.enqueue(echo_frame);
	}
#endif
queue_audio:
	QueueAudioOutData(buf);
}

void StreamSession::QueueAudioOutData(const QByteArray &audio_data)
{
	{
		QMutexLocker locker(&audio_out_ring_mutex);
		size_t capacity = (size_t)audio_out_ring_buf.size();
		size_t data_size = (size_t)audio_data.size();
		if(capacity == 0 || data_size == 0)
			return;

		const char *data = audio_data.constData();
		if(data_size >= capacity)
		{
			data += data_size - capacity;
			data_size = capacity;
			audio_out_ring_read_pos = 0;
			audio_out_ring_write_pos = 0;
			audio_out_ring_fill = 0;
		}
		else if(data_size > capacity - audio_out_ring_fill)
		{
			size_t bytes_to_drop = data_size - (capacity - audio_out_ring_fill);
			audio_out_ring_read_pos = (audio_out_ring_read_pos + bytes_to_drop) % capacity;
			audio_out_ring_fill -= bytes_to_drop;
			if(!audio_out_overflow_logged)
			{
				CHIAKI_LOGW(log.GetChiakiLog(), "Audio output ring overflow, dropping stale queued audio");
				audio_out_overflow_logged = true;
			}
		}

		size_t first_copy = qMin(data_size, capacity - audio_out_ring_write_pos);
		memcpy(audio_out_ring_buf.data() + audio_out_ring_write_pos, data, first_copy);
		if(data_size > first_copy)
			memcpy(audio_out_ring_buf.data(), data + first_copy, data_size - first_copy);
		audio_out_ring_write_pos = (audio_out_ring_write_pos + data_size) % capacity;
		audio_out_ring_fill += data_size;
	}

	{
		QMutexLocker lock(&audio_out_drain_mutex);
		audio_out_drain_requested = true;
	}
	audio_out_drain_wait.wakeOne();
}

void StreamSession::DrainAudioOutRingBuffer()
{
	const size_t target_queue_size = audio_buffer_size * 2;

	while(audio_out)
	{
		if(SDL_GetQueuedAudioSize(audio_out) > 3 * audio_buffer_size)
		{
			CHIAKI_LOGW(log.GetChiakiLog(), "Audio queue exceeded latency threshold, clearing queued audio");
			SDL_ClearQueuedAudio(audio_out);
			QMutexLocker locker(&audio_out_ring_mutex);
			audio_out_ring_read_pos = 0;
			audio_out_ring_write_pos = 0;
			audio_out_ring_fill = 0;
			audio_out_overflow_logged = false;
		}

		if(SDL_GetQueuedAudioSize(audio_out) >= target_queue_size)
			break;

		QByteArray audio_chunk;
		{
			QMutexLocker locker(&audio_out_ring_mutex);
			if(audio_out_ring_fill == 0)
			{
				audio_out_overflow_logged = false;
				return;
			}

			size_t capacity = (size_t)audio_out_ring_buf.size();
			size_t remaining_target = target_queue_size - SDL_GetQueuedAudioSize(audio_out);
			size_t chunk_size = qMin(audio_out_ring_fill, qMin(remaining_target, capacity - audio_out_ring_read_pos));
			audio_chunk = QByteArray(audio_out_ring_buf.constData() + audio_out_ring_read_pos, (int)chunk_size);
			audio_out_ring_read_pos = (audio_out_ring_read_pos + chunk_size) % capacity;
			audio_out_ring_fill -= chunk_size;
		}

		if(SDL_QueueAudio(audio_out, audio_chunk.constData(), (Uint32)audio_chunk.size()) < 0)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to queue audio frame: %s", SDL_GetError());
			SDL_ClearQueuedAudio(audio_out);
			break;
		}
	}
}

void StreamSession::StartAudioOutDrainThread()
{
	QMutexLocker lock(&audio_out_drain_mutex);
	if(audio_out_drain_thread_running)
		return;
	audio_out_drain_thread_running = true;
	audio_out_drain_requested = false;
	audio_out_drain_thread = QThread::create([this]() { AudioOutDrainThreadMain(); });
	audio_out_drain_thread->start();
}

void StreamSession::StopAudioOutDrainThread()
{
	QThread *thread = nullptr;
	{
		QMutexLocker lock(&audio_out_drain_mutex);
		if(!audio_out_drain_thread_running)
			return;
		audio_out_drain_thread_running = false;
		audio_out_drain_requested = true;
		thread = audio_out_drain_thread;
		audio_out_drain_thread = nullptr;
	}
	audio_out_drain_wait.wakeOne();
	if(thread)
	{
		thread->wait();
		delete thread;
	}
}

void StreamSession::AudioOutDrainThreadMain()
{
	audio_out_drain_mutex.lock();
	while(audio_out_drain_thread_running)
	{
		while(audio_out_drain_thread_running && !audio_out_drain_requested)
			audio_out_drain_wait.wait(&audio_out_drain_mutex);
		if(!audio_out_drain_thread_running)
			break;

		audio_out_drain_requested = false;
		audio_out_drain_mutex.unlock();

		while(true)
		{
			DrainAudioOutRingBuffer();

			bool has_pending_audio = false;
			{
				QMutexLocker locker(&audio_out_ring_mutex);
				has_pending_audio = audio_out && audio_out_ring_fill > 0;
			}
			if(!has_pending_audio)
				break;

			audio_out_drain_mutex.lock();
			if(!audio_out_drain_thread_running)
			{
				audio_out_drain_mutex.unlock();
				return;
			}
			audio_out_drain_wait.wait(&audio_out_drain_mutex, 4);
			if(!audio_out_drain_thread_running)
			{
				audio_out_drain_mutex.unlock();
				return;
			}
			audio_out_drain_requested = false;
			audio_out_drain_mutex.unlock();
		}

		audio_out_drain_mutex.lock();
	}
	audio_out_drain_mutex.unlock();
}

#ifdef Q_OS_MACOS
void StreamSession::SetMicAuthorization(Authorization authorization)
{
	switch(authorization)
	{
		case AUTHORIZED:
			mic_authorization = true;
			ToggleMute();
			break;
		case DENIED:
			CHIAKI_LOGE(GetChiakiLog(), "You have denied mic access. Please manually enable mic access in your System Preferences.");
			break;
		case RESTRICTED:
			CHIAKI_LOGE(GetChiakiLog(), "Access to the microphone is restricted. Please change your parental controls to allow enabling mic access if desired.");
			break;
	}
}
#endif

void StreamSession::PushHapticsFrame(const uint8_t *buf, size_t buf_size)
{
	if(buf_size == 0)
	{
		CHIAKI_LOGW(log.GetChiakiLog(), "Received empty haptics frame");
		return;
	}

	if((buf_size % (2 * sizeof(int16_t))) != 0)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Haptics audio has invalid size: %zu", buf_size);
		return;
	}

	if(waveform_on.load() && haptics_output == 0)
	{
		// The console's haptics intensity Off silences them here as it does over USB
		if(ps5_rumble_intensity < 0)
			return;
		const float gain = std::clamp(haptic_override, 0.0f, DualSenseWave::largest_gain);
		bool ready = false;
		{
			QMutexLocker locker(&waveform_mutex);
			if(!waveform.Push(buf, buf_size, gain, chiaki_time_now_monotonic_ms()))
				CHIAKI_LOGW(log.GetChiakiLog(), "Bluetooth haptics dropped a frame of %zu bytes", buf_size);
			ready = waveform.Frames() >= DualSenseWave::report_frames;
		}
		// The pump sleeps while nothing is held, and wakes when a whole report is
		if(ready && !waveform_pumping.exchange(true))
			QMetaObject::invokeMethod(this, [this] {
				if(waveform_timer && waveform_on.load())
					waveform_timer->start(4);
				else
					waveform_pumping.store(false);
			}, Qt::QueuedConnection);
		return;
	}

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	if(sdeck && haptics_handheld > 0 && enable_steamdeck_haptics)
	{
		if(ps5_rumble_intensity < 0 || haptic_override < 0.01)
			return;
		float intensity = haptic_override * rumble_multiplier;
		if(buf_size != 120)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Haptic audio of incompatible size: %zu", buf_size);
			return;
		}
		int16_t amplitudel = 0, amplituder = 0;
		const size_t sample_size = 2 * sizeof(int16_t); // stereo samples
		haptic_packet_t packetl = {0}, packetr = {0};
		uint64_t timestamp = chiaki_time_now_monotonic_ms();
		packetl.timestamp = timestamp;
		packetr.timestamp = timestamp;
		size_t buf_count = buf_size / sample_size;
		for (size_t i = 0; i < buf_count; i++)
		{
			size_t cur = i * sample_size;
			memcpy(&amplitudel, buf + cur, sizeof(int16_t));
			int32_t adjustedl = (int32_t)amplitudel * intensity;
			adjustedl = (adjustedl > INT16_MAX) ? INT16_MAX : adjustedl;
			amplitudel = (adjustedl < INT16_MIN) ? INT16_MIN : adjustedl;
			packetl.haptic_packet[i] = amplitudel;
			memcpy(&amplituder, buf + cur + sizeof(int16_t), sizeof(int16_t));
			int32_t adjustedr = (int32_t)amplituder * intensity;
			adjustedr = (adjustedr > INT16_MAX) ? INT16_MAX : adjustedr;
			amplituder = (adjustedr < INT16_MIN) ? INT16_MIN : adjustedr;
			packetr.haptic_packet[i] = amplituder;
		}
		emit SdeckHapticPushed(packetl, packetr);
		return;
	}
#endif
	if((rumble_haptics_intensity != RumbleHapticsIntensity::Off) && haptics_output == 0)
	{
		int16_t amplitudel = 0, amplituder = 0;
		uint32_t suml = 0, sumr = 0;
		const size_t sample_size = 2 * sizeof(int16_t); // stereo samples

		size_t buf_count = buf_size / sample_size;
		for (size_t i = 0; i < buf_count; i++){
			size_t cur = i * sample_size;

			memcpy(&amplitudel, buf + cur, sizeof(int16_t));
			memcpy(&amplituder, buf + cur + sizeof(int16_t), sizeof(int16_t));
			suml += static_cast<uint32_t>(qFabs(amplitudel)) * 2;
			sumr += static_cast<uint32_t>(qFabs(amplituder)) * 2;
		}
		uint32_t temp_left = (suml / buf_count);
		uint32_t temp_right = (sumr / buf_count);
		uint16_t original_strength = (temp_left > temp_right) ? temp_left : temp_right;
		uint16_t left = 0;
		uint16_t right = 0;
		temp_left = (temp_left > HAPTIC_RUMBLE_MIN_STRENGTH) ? temp_left : 0;
		temp_right = (temp_right > HAPTIC_RUMBLE_MIN_STRENGTH) ? temp_right : 0;
		if(temp_left == 0 && temp_right == 0)
			return;
		switch(rumble_haptics_intensity)
		{
			case RumbleHapticsIntensity::VeryWeak:
				left = temp_left / 5;
				right = temp_right / 5;
				break;
			case RumbleHapticsIntensity::Weak:
				left = temp_left / 2;
				right = temp_right / 2;
				break;
			case RumbleHapticsIntensity::Normal:
				left = temp_left;
				right = temp_right;
				break;
			case RumbleHapticsIntensity::Strong:
				temp_left *= 2;
				temp_right *= 2;
				left = (temp_left > UINT16_MAX) ? UINT16_MAX : temp_left;
				right = (temp_right > UINT16_MAX) ? UINT16_MAX : temp_right;
				break;
			case RumbleHapticsIntensity::VeryStrong:
				temp_left *= 5;
				temp_right *= 5;
				left = (temp_left > UINT16_MAX) ? UINT16_MAX : temp_left;
				right = (temp_right > UINT16_MAX) ? UINT16_MAX : temp_right;
				break;
			default:
				left = temp_left;
				right = temp_right;
				break;
		}
		// Set minimum rumble value if above rumble min for controllers that shift up to 9 bits when rumbling
		left = ((left > 0 && left < (1 << 9)) ? (1 << 9) : left);
		right = ((right > 0 && right < (1 << 9)) ? (1 << 9) : right);
		uint16_t strength = (left > right) ? left : right;
		bool send_rumble_haptics = false;
		for(auto controller : controllers)
		{
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
			if(haptics_handheld < 1 && (controller->IsHandheld() || (sdeck && controller->IsSteamVirtualUnmasked())))
#else
			if(haptics_handheld < 1 && controller->IsHandheld())
#endif
				continue;
			send_rumble_haptics = true;
		}
		if(send_rumble_haptics)
			emit RumbleHapticPushed(strength);
		return;
	}
	if(haptics_output == 0)
		return;
	if(ps5_rumble_intensity < 0)
		return;
	if(!haptics_resampler_buf)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Haptics output is active without a resampler buffer");
		return;
	}
	SDL_AudioCVT cvt = haptics_cvt;
	cvt.len = buf_size * 2;
	cvt.buf = haptics_resampler_buf;
	// Remix to 4 channels
	if(haptic_override > 0.99 && haptic_override < 1.01)
	{
		for (int i=0; i < buf_size; i+=4)
		{
			SDL_memset(haptics_resampler_buf + i * 2, 0, 4);
			SDL_memcpy(haptics_resampler_buf + (i * 2) + 4, buf + i, 4);
		}
	}
	else
	{
		for (int i=0; i < buf_size; i+=4)
		{
			SDL_memset(haptics_resampler_buf + i * 2, 0, 4);
			SDL_memcpy(haptics_resampler_buf + (i * 2) + 4, buf + i, 4);
			int16_t amplitudel = (*reinterpret_cast<int16_t *>(haptics_resampler_buf + (i * 2) + 4));
			int32_t adjustedl = static_cast<int32_t>(amplitudel) * haptic_override;
			adjustedl = (adjustedl > INT16_MAX) ? INT16_MAX : adjustedl;
			amplitudel = (adjustedl < INT16_MIN) ? INT16_MIN : adjustedl;
			(*reinterpret_cast<int16_t *>(haptics_resampler_buf + (i * 2) + 4)) = amplitudel;
			int16_t amplituder = (*reinterpret_cast<int16_t *>(haptics_resampler_buf + (i * 2) + 6));
			int32_t adjustedr = static_cast<int32_t>(amplituder) * haptic_override;
			adjustedr = (adjustedr > INT16_MAX) ? INT16_MAX : adjustedr;
			amplituder = (adjustedr < INT16_MIN) ? INT16_MIN : adjustedr;
			(*reinterpret_cast<int16_t *>(haptics_resampler_buf + (i * 2) + 6)) = amplituder;
		}
	}
	// Resample to 48kHZ
	if (SDL_ConvertAudio(&cvt) != 0)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to resample haptics audio: %s", SDL_GetError());
		return;
	}

	// Keep at most 60 ms queued (haptics_buffer_size is 10 ms of 4-channel S16) so haptics
	// don't fall behind the game after a network stall
	const Uint32 haptics_most_queued = static_cast<Uint32>(haptics_buffer_size * 4 * sizeof(int16_t) * 6);
	if (SDL_GetQueuedAudioSize(haptics_output) > haptics_most_queued)
		SDL_ClearQueuedAudio(haptics_output);

	if (SDL_QueueAudio(haptics_output, cvt.buf, cvt.len_cvt) < 0)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to submit haptics audio to device: %s", SDL_GetError());
		return;
	}
}

void StreamSession::on_state(play::SessionState state)
{
	if(state != play::SessionState::playing)
		return;
	QMetaObject::invokeMethod(this, [this] {
		connect_timer.invalidate();
		SetConnectionNotice(QString());
		// A reconnected stream has been connected all along for the rest of the app
		if(std::exchange(connected, true))
			return;
		emit ConnectedChanged();
	}, Qt::QueuedConnection);
}

void StreamSession::on_ended(const play::Outcome &outcome)
{
	const ChiakiQuitReason reason = QuitReasonOf(outcome);
	const QString text = QuitTextOf(outcome);
	CHIAKI_LOGI(GetChiakiLog(), "Session ended: %s", outcome.trace().c_str());
	PsnFailure failure = PsnFailure::None;
	if(chiaki_quit_reason_is_error(reason))
	{
		using Step = play::EndReason::Step;
		const auto *ended = outcome.reason();
		const bool punching = ended && (ended->step() == Step::control_holepunch || ended->step() == Step::data_holepunch);
		failure = punching ? PsnFailure::NoRoute : PsnFailure::Other;
	}
	QMetaObject::invokeMethod(this, [this, reason, text, failure] { SessionEnded(reason, text, failure, true); }, Qt::QueuedConnection);
}

void StreamSession::SessionEnded(ChiakiQuitReason reason, const QString &reason_str, PsnFailure psn_failure, bool can_retry)
{
	if(can_retry && !stopped.load() && !connected && duid.isEmpty() && chiaki_quit_reason_is_error(reason) && connect_timer.elapsed() < SESSION_RETRY_SECONDS * 1000)
	{
		QTimer::singleShot(SESSION_RETRY_SECONDS * 1000 / 3, this, &StreamSession::Start);
		return;
	}
	connected = false;
	emit ConnectedChanged();
	if(!duid.isEmpty() && psn_failure != PsnFailure::None)
	{
		// The PSN view shows this failure, so the session ends without a second error on top
		emit PsnConnectFailed(psn_failure);
		emit SessionQuit(CHIAKI_QUIT_REASON_STOPPED, reason_str);
		return;
	}
	emit SessionQuit(reason, reason_str);
}

void StreamSession::SetConnectionNotice(const QString &notice)
{
	QMetaObject::invokeMethod(this, [this, notice] {
		if(connection_notice == notice)
			return;
		connection_notice = notice;
		emit ConnectionNoticeChanged();
	}, Qt::QueuedConnection);
}

void StreamSession::on_connection_waiting(bool waiting)
{
	SetConnectionNotice(waiting ? tr("Connection lost. Waiting for the console...") : QString());
}

void StreamSession::on_connect_progress(const play::ConnectProgress &progress)
{
	if(progress.reconnecting)
	{
		// The screens for the first connection are long gone
		SetConnectionNotice(tr("Reconnecting, attempt %1...").arg(progress.attempt));
		return;
	}
	if(duid.isEmpty())
		return;
	switch(progress.step)
	{
		case play::ConnectStep::requesting_session:
		case play::ConnectStep::opening_control:
			emit ConsoleLinking();
			break;
		case play::ConnectStep::opening_stream_route:
		case play::ConnectStep::measuring_connection:
			emit DataHolepunchProgress(false);
			break;
		case play::ConnectStep::starting_stream:
			emit DataHolepunchProgress(true);
			break;
		default:
			break;
	}
}

void StreamSession::on_login_pin_needed(bool previous_was_wrong)
{
	emit LoginPINRequested(previous_was_wrong);
}

void StreamSession::on_keyboard_opened(std::string_view text)
{
	emit ConsoleKeyboardOpened(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

void StreamSession::on_keyboard_text(std::string_view text)
{
	emit ConsoleKeyboardTextChanged(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

void StreamSession::on_keyboard_closed()
{
	emit ConsoleKeyboardClosed();
}

void StreamSession::on_picture_blocked(bool blocked)
{
	CantDisplayMessage(blocked);
}

void StreamSession::on_stream_description(const media::StreamDescription &description)
{
	ConfigureAudio(description.audio, false);
}

bool StreamSession::ConfigureAudio(const media::AudioFormat &format, bool raw_pcm)
{
	if(format.channels == 0)
		return true;
	if(audio_decoder && format == audio_format && raw_pcm == audio_raw_pcm)
		return true;
	auto decoder = media::AudioDecoder::create(format, raw_pcm);
	if(!decoder)
	{
		CHIAKI_LOGE(GetChiakiLog(), "The audio decoder could not be created for %u channels at %u Hz", format.channels, format.rate);
		return false;
	}
	// This thread is the only one that pushes audio, so nothing is pushing once this is false and
	// the device can be reopened. Waiting here instead could stop the session from ending.
	audio_ready.store(false);
	audio_decoder.emplace(std::move(decoder.value()));
	audio_format = format;
	audio_raw_pcm = raw_pcm;
	QMetaObject::invokeMethod(this, "InitAudio", Qt::QueuedConnection,
		Q_ARG(unsigned int, static_cast<unsigned int>(audio_decoder->output_channels())),
		Q_ARG(unsigned int, audio_decoder->sample_rate()));
	return true;
}

media::AudioResult StreamSession::on_audio(const media::AudioUnit &unit)
{
	if(unit.controller_speaker || unit.voice)
		return {};
	if(unit.kind == media::AudioUnit::Kind::format)
	{
		if(ConfigureAudio(unit.format, unit.raw_pcm))
			return {};
		return {media::AudioVerdict::failed, 0};
	}
	if(!audio_decoder)
		return {};
	const auto pcm = audio_decoder->decode(unit.bytes);
	if(!pcm)
		return {media::AudioVerdict::failed, static_cast<int>(pcm.error())};
	const size_t channels = audio_decoder->output_channels();
	if(channels)
		PushAudioFrame(pcm->data(), pcm->size() / channels);
	return {};
}

media::VideoResult StreamSession::on_video(const media::VideoUnit &unit)
{
	const media::VideoFrame &frame = unit.frame();
	// The core counts a frame as seen once this returns, so a change of profile can't be dropped:
	// nothing would send the decoder this header again
	const bool profile_changed = unit.profile_changed();
	if(profile_changed && !frame.profile_header())
	{
		const auto header = unit.profile_header();
		QByteArray padded(static_cast<qsizetype>(header.size()) + FFMPEG_PACKET_PADDING, '\0');
		memcpy(padded.data(), header.data(), header.size());
		video_decoder->Queue(std::as_bytes(std::span<const char>(padded.constData(), static_cast<size_t>(padded.size()))),
			header.size(), frame.frame_index(), 0, false, true);
	}
	const bool queued = video_decoder->Queue(frame.padded_bytes(), frame.size(), frame.frame_index(),
		frame.frames_lost(), frame.recovered(), profile_changed);
	return {queued ? media::VideoVerdict::accepted : media::VideoVerdict::dropped, 0};
}

void StreamSession::on_video_gap()
{
	CHIAKI_LOGW(GetChiakiLog(), "A video frame could not be rebuilt");
	emit FecFailure();
}

bool StreamSession::VideoPresented()
{
	const auto active = ActiveSession();
	return active && active->video_presented().has_value();
}

void StreamSession::on_feedback(const controllers::ControllerFeedback &feedback)
{
	if(!feedback.seat.is_first())
		return;
	using controllers::FeedbackIntensity;

	if(const auto *haptics = feedback.get<controllers::HapticAudio>())
	{
		PushHapticsFrame(reinterpret_cast<const uint8_t *>(haptics->pcm.data()), haptics->pcm.size());
	}
	else if(const auto *rumble = feedback.get<controllers::Rumble>())
	{
		if(ps5_rumble_intensity < 0)
			return;
		uint8_t left = rumble->left;
		uint8_t right = rumble->right;
		uint8_t left_adj = left * rumble_multiplier;
		uint8_t right_adj = right * rumble_multiplier;
		QMetaObject::invokeMethod(this, [this, left, right, left_adj, right_adj]() {
			// Waveform mode keeps the motors still, so it steps aside while console rumble plays
			if(auto waveform_pad = controllers.value(waveform_controller))
			{
				const bool moving = left || right;
				if(moving && !waveform_paused)
				{
					// Nothing held may follow the controller out of waveform mode, where it would read as effects
					waveform_on.store(false);
					if(waveform_timer)
						waveform_timer->stop();
					waveform_pumping.store(false);
					waveform_outgoing.reset();
					{
						QMutexLocker locker(&waveform_mutex);
						waveform.Reset();
					}
					waveform_pad->SetWaveformMode(false);
					waveform_paused = true;
				}
				else if(!moving && waveform_paused && waveform_pad->SetWaveformMode(true))
				{
					waveform_paused = false;
					waveform_on.store(true);
				}
			}
			for(auto controller : controllers)
			{
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
				if(haptics_handheld < 1 && (controller->IsHandheld() || (sdeck && controller->IsSteamVirtualUnmasked())))
#else
				if(haptics_handheld < 1 && controller->IsHandheld())
#endif
					continue;
				if(controller->IsDualSense() || controller->IsDualSenseEdge())
					controller->SetRumble(left, right);
				else
					controller->SetRumble(left_adj, right_adj);
			}
		});
	}
	else if(const auto *lightbar = feedback.get<controllers::Lightbar>())
	{
		led_color[0] = lightbar->colour.red;
		led_color[1] = lightbar->colour.green;
		led_color[2] = lightbar->colour.blue;
		uint8_t led_state[3];
		memcpy(led_state, led_color, 3);
		QMetaObject::invokeMethod(this, [this, led_state]() {
			if(light_bar_color >= 0)
				return;
			for(auto controller : controllers)
				controller->ChangeLEDColor(led_state);
		});
	}
	else if(const auto *player = feedback.get<controllers::PlayerLeds>())
	{
		player_index = player->player;
		QMetaObject::invokeMethod(this, [this]() {
			for(auto controller : controllers)
				controller->ChangePlayerIndex(player_index);
		});
	}
	else if(feedback.get<controllers::MotionReset>())
	{
	QMetaObject::invokeMethod(this, [this]() {
		for(auto controller : controllers)
			controller->resetMotionControls();
	});
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	if(sdeck)
	{
		sdeck_accel_zero = AccelZero::active({sdeck_real_accel.offset().x, sdeck_real_accel.offset().y, sdeck_real_accel.offset().z}, false);
		sdeck_orient_tracker = {};
		sdeck_orient_tracker.update({sdeck_state.state().gyro_x, sdeck_state.state().gyro_y, sdeck_state.state().gyro_z}, {sdeck_real_accel.offset().x, sdeck_real_accel.offset().y, sdeck_real_accel.offset().z}, sdeck_accel_zero, static_cast<uint32_t>(chiaki_time_now_monotonic_us()));
		sdeck_orient_tracker.apply(sdeck_state.state());
	}
#endif
#if CHIAKI_GUI_ENABLE_SETSU
	setsu_accel_zero = AccelZero::active({setsu_real_accel.offset().x, setsu_real_accel.offset().y, setsu_real_accel.offset().z}, false);
	orient_tracker = {};
	orient_tracker.update({setsu_state.state().gyro_x, setsu_state.state().gyro_y, setsu_state.state().gyro_z}, {setsu_real_accel.offset().x, setsu_real_accel.offset().y, setsu_real_accel.offset().z}, setsu_accel_zero, static_cast<uint32_t>(chiaki_time_now_monotonic_us()));
	orient_tracker.apply(setsu_state.state());
#endif
	}
	else if(const auto *haptic_intensity = feedback.get<controllers::HapticIntensity>())
	{
		switch(haptic_intensity->level)
		{
			case FeedbackIntensity::off:
				ps5_rumble_intensity = -1;
				rumble_multiplier = 0;
				break;
			case FeedbackIntensity::strong:
				ps5_rumble_intensity = 0x00;
				rumble_multiplier = 1.0;
				break;
			case FeedbackIntensity::weak:
				ps5_rumble_intensity = 0x03;
				rumble_multiplier = 0.33;
				break;
			case FeedbackIntensity::medium:
				ps5_rumble_intensity = 0x02;
				rumble_multiplier = 0.5;
				break;
		}
		uint8_t trigger_intensity = (ps5_trigger_intensity < 0) ? 0xF0 : ps5_trigger_intensity;
		uint8_t rumble_intensity = (ps5_rumble_intensity < 0) ? 0x0F : ps5_rumble_intensity;
		emit DualSenseIntensityChanged(trigger_intensity | rumble_intensity);
	}
	else if(const auto *trigger = feedback.get<controllers::TriggerIntensity>())
	{
		switch(trigger->level)
		{
			case FeedbackIntensity::off:
				ps5_trigger_intensity = -1;
				// An effect that is on now would stay on, since later ones are dropped
				QMetaObject::invokeMethod(this, [this]() {
					const uint8_t clear_effect[10] = {0};
					for(auto controller : controllers)
						controller->SetTriggerEffects(trigger_released, clear_effect, trigger_released, clear_effect);
				});
				break;
			case FeedbackIntensity::strong:
				ps5_trigger_intensity = 0x00;
				break;
			case FeedbackIntensity::weak:
				ps5_trigger_intensity = 0x90;
				break;
			case FeedbackIntensity::medium:
				ps5_trigger_intensity = 0x60;
				break;
		}
		uint8_t trigger_intensity = (ps5_trigger_intensity < 0) ? 0xF0 : ps5_trigger_intensity;
		uint8_t rumble_intensity = (ps5_rumble_intensity < 0) ? 0x0F : ps5_rumble_intensity;
		emit DualSenseIntensityChanged(trigger_intensity | rumble_intensity);
	}
	else if(const auto *effects = feedback.get<controllers::TriggerEffects>())
	{
		// Letting go of the triggers counts even while their effects are off
		const bool released = effects->left.mode == trigger_released && effects->right.mode == trigger_released;
		if(ps5_trigger_intensity < 0 && !released)
			return;
		const controllers::TriggerEffects held = *effects;
		QMetaObject::invokeMethod(this, [this, held]() {
			for(auto controller : controllers)
				controller->SetTriggerEffects(held.left.mode, held.left.parameters.data(), held.right.mode, held.right.parameters.data());
		});
	}
}

void StreamSession::SendControllerState(const ChiakiControllerState &state)
{
	// The session refuses input until it runs, and the next change sends the whole state anyway
	if(const auto active = ActiveSession())
		static_cast<void>(active->controllers().send(controllers::SeatNumber::first(), state.state()));
}

void StreamSession::SendMicFrame(const int16_t *pcm)
{
	if(!mic_encoder)
		return;
	const auto frame = mic_encoder->encode(media::MicrophoneEncoder::Pcm(pcm, media::MicrophoneEncoder::samples_per_frame * media::MicrophoneEncoder::channels));
	if(!frame)
	{
		CHIAKI_LOGE(GetChiakiLog(), "Encoding microphone audio failed");
		return;
	}
	if(const auto active = ActiveSession())
		static_cast<void>(active->microphone().push(*frame));
}

void StreamSession::UpdateConnectionDetails(const play::Statistics &statistics)
{
	if(details_timer.isValid() && details_timer.elapsed() < CONNECTION_DETAILS_MS)
		return;
	details_timer.start();
	const auto &link = statistics.link;
	QVariantList details;
	const auto add = [&details](const QString &name, const QString &value) {
		details.append(QVariantMap{{"name", name}, {"value", value}});
	};
	const auto ms = [](uint64_t us) { return QString::number(static_cast<double>(us) / 1000.0, 'f', 1); };
	if(link.round_trip.present)
	{
		add(tr("round trip"), tr("%1 ms").arg(ms(link.round_trip.smoothed_us)));
		add(tr("round trip, slowest 1%"), tr("%1 ms").arg(ms(link.round_trip.p99_us)));
	}
	if(link.reception.present)
		add(tr("jitter"), tr("%1 ms").arg(ms(link.reception.jitter_us)));
	if(link.video_metrics.present)
		add(tr("frame transfer"), tr("%1 ms").arg(ms(static_cast<uint64_t>(std::max(link.video_metrics.transfer_time_us, 0)))));
	if(link.available)
	{
		add(tr("repaired frames"), QString::number(link.fec_repaired_frames));
		add(tr("late or dropped packets"), QString::number(link.reorder_skipped + link.reorder_dropped));
	}
	add(tr("keyframe requests"), QString::number(statistics.video.keyframe_requests));
	if(statistics.video.decoder_rejections)
		add(tr("frames the decoder refused"), QString::number(statistics.video.decoder_rejections));
	if(statistics.protocol_version)
		add(tr("Takion version"), QString::number(*statistics.protocol_version));
	if(details == connection_details)
		return;
	connection_details = details;
	emit ConnectionDetailsChanged();
}

void StreamSession::UpdateStatistics()
{
	const auto active = ActiveSession();
	if(!active)
		return;
	const play::Statistics statistics = active->statistics();

	const auto &link = statistics.link;
	const double loss = link.reception.present ? link.reception.loss_ratio : link.video_metrics.loss_ratio;
	if(packet_loss_history.size() > 10)
		packet_loss_history.takeFirst();
	packet_loss_history.append(loss);
	double packet_loss = 0;
	for(auto v : std::as_const(packet_loss_history))
		packet_loss += v / packet_loss_history.size();
	if(packet_loss != average_packet_loss)
	{
		average_packet_loss = packet_loss;
		emit AveragePacketLossChanged();
	}

	const int32_t total = static_cast<int32_t>(statistics.video.lost);
	if(total > pending_frames_lost)
	{
		frames_lost += total - pending_frames_lost;
		emit FramesLostChanged();
	}
	pending_frames_lost = total;

	UpdateConnectionDetails(statistics);

	if(!bitrate_timer.isValid())
		bitrate_timer.start();
	else if(bitrate_timer.elapsed() >= BITRATE_WINDOW_MS)
	{
		const double bits = static_cast<double>(statistics.video.bytes - bitrate_bytes) * 8.0;
		const double bitrate = bits / static_cast<double>(bitrate_timer.restart()) / 1000.0;
		bitrate_bytes = statistics.video.bytes;
		if(bitrate != measured_bitrate)
		{
			measured_bitrate = bitrate;
			emit MeasuredBitrateChanged();
		}
	}
}

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
void StreamSession::HandleSDeckEvent(SDeckEvent *event)
{
	if(!sdeck)
	{
		CHIAKI_LOGI(GetChiakiLog(), "Steam Deck was disconnected! Skipping stale events...\n");
		return;
	}
	// right now only one event, use switch here for more in the future
	switch(event->type)
	{
		case SDECK_EVENT_MOTION:
			if(!vertical_sdeck)
			{
				sdeck_real_accel = AccelZero::active({event->motion.accel_x, event->motion.accel_y, event->motion.accel_z}, true);
				sdeck_orient_tracker.update({event->motion.gyro_x, event->motion.gyro_y, event->motion.gyro_z}, {event->motion.accel_x, event->motion.accel_y, event->motion.accel_z}, sdeck_accel_zero, static_cast<uint32_t>(chiaki_time_now_monotonic_us()));
			}
			else // swap y with z axis to use roll instead of yaw
			{
				// use calculated orient
				sdeck_real_accel = AccelZero::active({event->motion.accel_x, -event->motion.accel_z, event->motion.accel_y}, true);
				sdeck_orient_tracker.update({event->motion.gyro_x, -event->motion.gyro_z, event->motion.gyro_y}, {event->motion.accel_x, -event->motion.accel_z, event->motion.accel_y}, sdeck_accel_zero, static_cast<uint32_t>(chiaki_time_now_monotonic_us()));
			}
			sdeck_orient_dirty = true;
			break;
		case SDECK_EVENT_GYRO_ENABLE:
			if(event->enabled)
				CHIAKI_LOGI(GetChiakiLog(), "Gyro enabled for Steam Deck");
			else
				CHIAKI_LOGE(GetChiakiLog(), "Gyro could not be enabled for Steam Deck");
			break;
	}
}
#endif

void StreamSession::CantDisplayMessage(bool cant_display)
{
	this->cant_display = cant_display;
	emit CantDisplayChanged(cant_display);
}

#if CHIAKI_GUI_ENABLE_SETSU
void StreamSession::HandleSetsuEvent(SetsuEvent *event)
{
	if(!setsu)
		return;
	switch(event->type)
	{
		case SETSU_EVENT_DEVICE_ADDED:
			switch(event->dev_type)
			{
				case SETSU_DEVICE_TYPE_TOUCHPAD:
					// connect all the touchpads!
					if(setsu_connect(setsu, event->path, event->dev_type))
						CHIAKI_LOGI(GetChiakiLog(), "Connected Setsu Touchpad Device %s", event->path);
					else
						CHIAKI_LOGE(GetChiakiLog(), "Failed to connect to Setsu Touchpad Device %s", event->path);
					break;
				case SETSU_DEVICE_TYPE_MOTION:
					// connect only one motion since multiple make no sense
					if(setsu_motion_device)
					{
						CHIAKI_LOGI(GetChiakiLog(), "Setsu Motion Device %s detected there is already one connected",
								event->path);
						break;
					}
					setsu_motion_device = setsu_connect(setsu, event->path, event->dev_type);
					if(setsu_motion_device)
						CHIAKI_LOGI(GetChiakiLog(), "Connected Setsu Motion Device %s", event->path);
					else
						CHIAKI_LOGE(GetChiakiLog(), "Failed to connect to Setsu Motion Device %s", event->path);
					break;
			}
			break;
		case SETSU_EVENT_DEVICE_REMOVED:
			switch(event->dev_type)
			{
				case SETSU_DEVICE_TYPE_TOUCHPAD:
					CHIAKI_LOGI(GetChiakiLog(), "Setsu Touchpad Device %s disconnected", event->path);
					for(auto it=setsu_ids.begin(); it!=setsu_ids.end();)
					{
						if(it.key().first == event->path)
						{
							setsu_state.stop_touch(it.value());
							setsu_ids.erase(it++);
						}
						else
							it++;
					}
					SendFeedbackState();
					break;
				case SETSU_DEVICE_TYPE_MOTION:
					if(!setsu_motion_device || strcmp(setsu_device_get_path(setsu_motion_device), event->path))
						break;
					CHIAKI_LOGI(GetChiakiLog(), "Setsu Motion Device %s disconnected", event->path);
					setsu_motion_device = nullptr;
					orient_tracker = {};
					orient_dirty = true;
					break;
			}
			break;
		case SETSU_EVENT_TOUCH_DOWN:
			break;
		case SETSU_EVENT_TOUCH_UP:
			for(auto it=setsu_ids.begin(); it!=setsu_ids.end(); it++)
			{
				if(it.key().first == setsu_device_get_path(event->dev) && it.key().second == event->touch.tracking_id)
				{
					setsu_state.stop_touch(it.value());
					setsu_ids.erase(it);
					break;
				}
			}
			SendFeedbackState();
			break;
		case SETSU_EVENT_TOUCH_POSITION: {
			QPair<QString, SetsuTrackingId> k =  { setsu_device_get_path(event->dev), event->touch.tracking_id };
			auto it = setsu_ids.find(k);
			if(it == setsu_ids.end())
			{
				int8_t cid = chiaki_touch_id(setsu_state.start_touch(event->touch.x, event->touch.y));
				if(cid >= 0)
					setsu_ids[k] = (uint8_t)cid;
				else
					break;
			}
			else
				setsu_state.move_touch(it.value(), event->touch.x, event->touch.y);
			SendFeedbackState();
			break;
		}
		case SETSU_EVENT_BUTTON_DOWN:
			setsu_state.state().buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
			break;
		case SETSU_EVENT_BUTTON_UP:
			setsu_state.state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
			break;
		case SETSU_EVENT_MOTION:
			sdeck_real_accel = AccelZero::active({event->motion.accel_x, event->motion.accel_y, event->motion.accel_z}, true);
			orient_tracker.update({event->motion.gyro_x, event->motion.gyro_y, event->motion.gyro_z}, {event->motion.accel_x, event->motion.accel_y, event->motion.accel_z}, setsu_accel_zero, static_cast<uint32_t>(event->motion.timestamp));
			orient_dirty = true;
			break;
	}
}
#endif

bool StreamSession::RequestIDR()
{
	const auto active = ActiveSession();
	if(active && active->request_keyframe())
		return true;
	CHIAKI_LOGW(log.GetChiakiLog(), "StreamSession failed to request IDR frame");
	return false;
}

class StreamSessionPrivate
{
	public:
		static void InitMic(StreamSession *session, uint32_t channels, uint32_t rate)
		{
			QMetaObject::invokeMethod(session, "InitMic", Qt::ConnectionType::BlockingQueuedConnection, Q_ARG(unsigned int, channels), Q_ARG(unsigned int, rate));
		}

#ifdef Q_OS_MACOS
		static void SetMicAuthorization(StreamSession *session, Authorization authorization)                 { session->SetMicAuthorization(authorization); }
#endif
#if CHIAKI_GUI_ENABLE_SETSU
		static void HandleSetsuEvent(StreamSession *session, SetsuEvent *event)					{ session->HandleSetsuEvent(event); }
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		static void HandleSDeckEvent(StreamSession *session, SDeckEvent *event)					{ session->HandleSDeckEvent(event); }
#endif
};

#ifdef Q_OS_MACOS
static void MacMicRequestCb(Authorization authorization, void *user)
{
	auto session = reinterpret_cast<StreamSession *>(user);
	StreamSessionPrivate::SetMicAuthorization(session, authorization);
}
#endif

#if CHIAKI_GUI_ENABLE_SETSU
static void SessionSetsuCb(SetsuEvent *event, void *user)
{
	auto session = reinterpret_cast<StreamSession *>(user);
	StreamSessionPrivate::HandleSetsuEvent(session, event);
}
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
static void SessionSDeckCb(SDeckEvent *event, void *user)
{
	auto session = reinterpret_cast<StreamSession *>(user);
	StreamSessionPrivate::HandleSDeckEvent(session, event);
}
#endif
