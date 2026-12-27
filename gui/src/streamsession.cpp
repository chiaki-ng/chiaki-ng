// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "echocanceller.h"
#include <streamsession.h>
#include "playfailure.h"
#include <settings.h>
#include <controllermanager.h>

#include <corelibrary.h>
#include "privatedetails.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QMutexLocker>
#include <QPointer>
#include <QtMath>
#include <QVarLengthArray>
#include <atomic>

#include <algorithm>

#include <array>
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
#define STEAMDECK_HAPTIC_QUEUE_MAX (3 * STEAMDECK_HAPTIC_PACKETS_PER_ANALYSIS)
#define STEAMDECK_HAPTIC_SAMPLING_RATE 3000
// DualShock4 touchpad is 1920 x 942
#define PS4_TOUCHPAD_MAX_X 1920.0f
#define PS4_TOUCHPAD_MAX_Y 942.0f
// DualSense touchpad is 1919 x 1079
#define PS5_TOUCHPAD_MAX_X 1919.0f
#define PS5_TOUCHPAD_MAX_Y 1079.0f
#define SESSION_RETRY_SECONDS 20
#define BITRATE_WINDOW_MS 1000

#define MICROPHONE_SAMPLES 480

// The console sends stereo haptics at 3 kHz; a DualSense takes them as the last two of four channels
#define HAPTICS_RATE 3000
#define HAPTICS_CHANNELS 4
#define HAPTICS_DEVICE_RATE 48000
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
			// As many are played as arrive, so what piles up once would delay everything after it
			while(sdeck_hapticl.size() >= STEAMDECK_HAPTIC_QUEUE_MAX)
				sdeck_hapticl.dequeue();
			while(sdeck_hapticr.size() >= STEAMDECK_HAPTIC_QUEUE_MAX)
				sdeck_hapticr.dequeue();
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

// How strongly haptics play on motors that stand in for them
static float RumbleGain(RumbleHapticsIntensity intensity)
{
	switch(intensity)
	{
		case RumbleHapticsIntensity::Off: return 0.0f;
		case RumbleHapticsIntensity::VeryWeak: return 0.2f;
		case RumbleHapticsIntensity::Weak: return 0.5f;
		case RumbleHapticsIntensity::Strong: return 2.0f;
		case RumbleHapticsIntensity::VeryStrong: return 5.0f;
		default: return 1.0f;
	}
}

static QList<PlayerAccount> PlayerAccountsOf(Settings *settings)
{
	QList<PlayerAccount> accounts;
	const auto add = [&accounts](quint64 id, const QString &name) {
		const QString text = QString::number(id);
		if(id && !name.isEmpty() && std::ranges::find(accounts, text, &PlayerAccount::id) == accounts.end())
			accounts.append({text, name});
	};
	if(const auto own = libchiaking::AccountId::from_base64(settings->GetPsnAccountId().toStdString()))
		add(own->value(), settings->GetPsnOnlineId());
	for(const SavedAccount &account : settings->Accounts().All())
		add(account.id, settings->Accounts().ShownName(account));
	const QMap<quint64, QString> users = settings->GetHomeUsers();
	for(auto user = users.cbegin(); user != users.cend(); ++user)
		if(!CoreLibrary::IsUnnamed(user.key(), user.value()))
			add(user.key(), user.value());
	// Nobody knows their names, but the console does
	for(const RegisteredHost &host : settings->GetAllPairings())
		if(!CoreLibrary::IsUnnamed(host.GetAccountId(), QString()))
			add(host.GetAccountId(), QCoreApplication::translate("StreamSession", "Account on %1").arg(host.GetServerNickname()));
	return accounts;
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
	mouse_map = settings->GetMouseMappingForDecoding();
	hw_decoder = settings->GetHardwareDecoder();
	hw_device_ctx = nullptr;
	audio_out_device = settings->GetAudioOutDevice();
	audio_in_device = settings->GetAudioInDevice();
	log_level_mask = settings->GetLogLevelMask();
	log_sanitize = settings->GetLogSanitize();
	log_redactor = RedactorFor(*settings);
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
		remote = true;
	}
	// Chosen in the console's editor, for the registered console these keys belong to
	for(const auto &registered : settings->GetAllPairings())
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
	account = settings->AccountOfKey(regist_key);
	// Over the internet it has to be one that can sign in
	if(!duid.isEmpty() && !settings->Accounts().Holds(account))
		account = settings->Accounts().InUse();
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
	this->packet_loss_limit = settings->GetWifiDroppedNotif();
	// The console's own keyboard is the one a controller can type on
	this->console_text_here = settings->GetConsoleTextHere() || ControllerManager::GetInstance()->GetAvailableControllers().isEmpty();
	this->audio_3d = settings->GetAudio3d();
	this->drop_touches_unless_clicked = settings->GetDropTouchesUnlessClicked();
	this->touchpad_tap_clicks = settings->GetTouchpadTapClicks();
	this->stick_options.dead_zone = static_cast<float>(std::clamp(settings->GetStickDeadZone(), 0, 50)) / 100.0f;
	this->stick_options.invert_right_y = settings->GetInvertRightStick();
	this->stick_options.swap = settings->GetSwapSticks();
	this->light_bar_color = settings->GetLightBarColor();
	this->controller_preferences = settings->GetAllControllerPreferences();
	this->player_one_controller = settings->GetPlayerOneController();
	this->player_controllers = settings->GetPlayerControllers();
	this->player_accounts = PlayerAccountsOf(settings);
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
	preferences.handover = connect_info.just_left ? play::ConsoleHandover::just_left : play::ConsoleHandover::fresh;
	preferences.controls = play::ControlsRequest(play::ControllerChoice::console_default, play::FeedbackStyle::standard, connect_info.console_text_here);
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
			// The failure text tells the last two apart from a stream that was simply left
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
		log(this, connect_info.log_level_mask, connect_info.log_file, connect_info.log_sanitize, connect_info.log_redactor),
	core(connect_info.core),
	starter(connect_info.starter),
	preferences(PreferencesOf(connect_info)),
	target(connect_info.target),
	nickname(connect_info.nickname),
	regist_key(connect_info.regist_key),
	morning(connect_info.morning),
	duid(connect_info.duid),
	auto_regist(connect_info.auto_regist),
	haptics_handheld(0),
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	sdeck(nullptr),
#endif
	rumble_multiplier(1),
	ps5_rumble_intensity(0x00),
	ps5_trigger_intensity(0x00)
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
		preprocess_state = speex_preprocess_state_init(MICROPHONE_SAMPLES, MICROPHONE_SAMPLES * 100);
		int32_t noise_suppress_level = -1 * connect_info.noise_suppress_level;
		int32_t echo_suppress_level = -1 * connect_info.echo_suppress_level;
		FitEchoState();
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
	drop_touches_unless_clicked = connect_info.drop_touches_unless_clicked;
	touchpad_tap_clicks = connect_info.touchpad_tap_clicks;
	stick_options = connect_info.stick_options;
	light_bar_color = connect_info.light_bar_color;
	controller_preferences = connect_info.controller_preferences;
	player_one_controller = connect_info.player_one_controller;
	stick_gyro_mode = connect_info.stick_gyro_mode;
	stick_gyro_button = connect_info.stick_gyro_button;
	stick_touch_button = connect_info.stick_touch_button;
	retry_timer = new QTimer(this);
	retry_timer->setObjectName("retry");
	retry_timer->setSingleShot(true);
	retry_timer->setInterval(SESSION_RETRY_SECONDS * 1000 / 3);
	connect(retry_timer, &QTimer::timeout, this, &StreamSession::Start);
	stick_timer = new QTimer(this);
	stick_timer->setTimerType(Qt::PreciseTimer);
	stick_timer->setInterval(STICK_INPUT_INTERVAL_MS);
	connect(stick_timer, &QTimer::timeout, this, &StreamSession::SendFeedbackState);
	late_timer = new QTimer(this);
	late_timer->setSingleShot(true);
	late_timer->setInterval(50);
	connect(late_timer, &QTimer::timeout, this, [this] {
		late_buttons = 0;
		SendFeedbackState();
	});
	host = connect_info.host;
	dpad_touch_shortcut1 = connect_info.dpad_touch_shortcut1;
	dpad_touch_shortcut2 = connect_info.dpad_touch_shortcut2;
	dpad_touch_shortcut3 = connect_info.dpad_touch_shortcut3;
	dpad_touch_shortcut4 = connect_info.dpad_touch_shortcut4;
	haptic_override = connect_info.haptic_override;
	haptic_gain = haptic_override;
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

	packet_loss_limit = connect_info.packet_loss_limit;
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
	tap_hold_timer = new QTimer(this);
	tap_hold_timer->setSingleShot(true);
	tap_hold_timer->setInterval(tap_hold_ms);
	// Held still, the finger holds the click until it lifts
	connect(tap_hold_timer, &QTimer::timeout, this, [this] {
		if(screen_tap.finger < 0 || screen_tap.phase != ScreenTap::Phase::Pending)
			return;
		screen_tap.phase = ScreenTap::Phase::Holding;
		UpdateScreenClick();
		SendFeedbackState();
	});
	tap_pulse_timer = new QTimer(this);
	tap_pulse_timer->setSingleShot(true);
	tap_pulse_timer->setInterval(tap_pulse_ms);
	connect(tap_pulse_timer, &QTimer::timeout, this, [this] {
		EndTapPulse();
		SendFeedbackState();
	});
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
		if(haptics_output.IsOpen() || !haptics_wanted || !name.contains(DUALSENSE_AUDIO_DEVICE_NEEDLE))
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
	connect(ControllerManager::GetInstance(), &ControllerManager::AudioOutputDeviceAdded, this, &StreamSession::ReturnToChosenAudioOut);
	connect(ControllerManager::GetInstance(), &ControllerManager::AudioInputDeviceAdded, this, &StreamSession::ReturnToChosenMic);
	connect(ControllerManager::GetInstance(), &ControllerManager::AudioDeviceRemoved, this, &StreamSession::AudioDeviceRemoved);
	connect(this, &StreamSession::DualSenseIntensityChanged, ControllerManager::GetInstance(), &ControllerManager::SetDualSenseIntensity);
	// What the last console asked for isn't for this one
	ControllerManager::GetInstance()->SetDualSenseIntensity(0x00);
	ControllerManager::SetButtonsByPos(connect_info.buttons_by_pos);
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
				for(auto it = controllers.cbegin(); handheld_seated.load() && it != controllers.cend(); ++it)
					if(it.value()->IsHandheld() && players->IsSeated(it.key()))
						players->ControllerChanged(it.key());
				sdeck_orient_dirty = false;
			}
		});
		sdeck_timer->start(STEAMDECK_UPDATE_INTERVAL_MS);
	}
#endif
	key_map = connect_info.key_map;
	mouse_map = connect_info.mouse_map;
	rumble_player = new RumblePlayer([this] { return RumbleTargets(); }, this);
	connect(rumble_player, &RumblePlayer::MotorsStarting, this, &StreamSession::PauseWaveform);
	connect(rumble_player, &RumblePlayer::MotorsStopped, this, &StreamSession::ResumeWaveform);
	if (connect_info.enable_dualsense)
	{
		InitHaptics();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		// Connect Steam Deck haptics with a delay to give other potential haptics time to set up
		if(sdeck)
		{
			sdeck_haptics = true;
			RecountHandheldHaptics();
			QTimer::singleShot(STEAMDECK_HAPTIC_CONNECT_DELAY_MS, this, &StreamSession::ConnectSdeckHaptics);
		}
#endif
		rumble_haptics_intensity = connect_info.rumble_haptics_intensity;
	}
	players = new StreamPlayers({
		.ps5 = chiaki_target_is_ps5(target),
		.player_one = player_one_controller,
		.reserved = connect_info.player_controllers,
		.accounts = connect_info.player_accounts,
		.haptics_gain = rumble_haptics_intensity == RumbleHapticsIntensity::Off ? 0 : RumbleGain(rumble_haptics_intensity),
		.session = [this] { return stopped.load() ? nullptr : ActiveSession(); },
		.complete = [this]([[maybe_unused]] Controller *controller, [[maybe_unused]] ChiakiControllerState &state) {
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
			// Its own sensors aren't part of the controller
			if(sdeck && controller->IsHandheld())
				state = state.merged(sdeck_state);
#endif
		},
		.stick = [this](Controller *controller) { return StickConfig(controller, controller->IsHandheld()); },
		.drops_touches = [this] { return drop_touches_unless_clicked.load(); },
		// Keys that type on the console press nothing
		.keyboard = keyboard_controller_enabled && !keyboard_types ? std::function([this] { return KeyboardState(); }) : nullptr,
	}, this);
	if(Settings *settings = connect_info.settings)
	{
		LoadPlayerButtons(settings);
		// Changed during the stream, in a player's controls
		connect(settings, &Settings::PlayerButtonsChanged, this, [this, settings] { LoadPlayerButtons(settings); });
	}
	connect(players, &StreamPlayers::RoutingChanged, this, &StreamSession::UpdatePlaying);
	connect(players, &StreamPlayers::Released, this, &StreamSession::TakeBack);
	connect(players, &StreamPlayers::PressedLate, this, &StreamSession::PressLate);
	UpdateGamepads();
	QTimer *packet_loss_timer = new QTimer(this);
	packet_loss_timer->setInterval(200);
	packet_loss_timer->start();
	connect(packet_loss_timer, &QTimer::timeout, this, &StreamSession::UpdateStatistics);

	StartAudioOutDrainThread();
}

StreamSession::~StreamSession()
{
	StopVibration();
	mic_active.storeRelaxed(false);
	StopAudioOutDrainThread();
	audio_out.Close();
	{
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_buf.clear();
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}
	audio_in.Close();
	if(shared_sound)
		shared_sound->party.SetWanted(false);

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
			rumble_player->Quiet({controller->GetDeviceID(), controller});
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
	haptics_output.Close();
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
		const auto player = console_to_play ? core->PlayerOf(*console_to_play, account) : nullptr;
		if(!player)
			return libchiaking::unexpected(StartRefusal::not_paired());
		auto address = consoles::Host::create(host.toStdString(), console_to_play->generation());
		if(address && console_to_play->last_address() != address.value())
			static_cast<void>(console_to_play->moved_to(std::move(address.value())));
		return console_to_play->start(player, preferences, *this, *this, consoles::Route::home, stop);
	}

	const auto player = account ? core->PsnUserOf(account) : core->PsnUser();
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
		const QString explained = PlayFailureText(started.error(), !duid.isEmpty());
		QMetaObject::invokeMethod(this, [this, reason, text, failure, explained] {
			failure_text = explained;
			SessionEnded(reason, text, failure, false);
		}, Qt::QueuedConnection);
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

void StreamSession::StopVibration()
{
	stopped.store(true);
	rumble_player->Stop();
	players->SessionOver();
	StopWaveform();
	haptics_output.Clear();
}

void StreamSession::Stop()
{
	StopVibration();
	mic_active.storeRelaxed(false);
	start_stop.request_stop();
	// Before the first attempt and between two there is no session whose end would be reported
	if(!session_thread || retry_timer->isActive())
	{
		retry_timer->stop();
		QMetaObject::invokeMethod(this, [this] { ReportQuit(CHIAKI_QUIT_REASON_STOPPED, QString()); }, Qt::QueuedConnection);
		return;
	}
	// Leaving again would close the connection before the rest request got through. A second Stop does.
	if(std::exchange(leaving, false))
		return;
	if(const auto active = ActiveSession())
		static_cast<void>(active->leave());
}

void StreamSession::GoToBed()
{
	if(const auto active = ActiveSession())
		leaving = active->leave(play::Leave::rest_console);
}

void StreamSession::StopForSleep(bool rest_console)
{
	// A start that hasn't got through has nobody to say goodbye to, and is only cancelled
	if(const auto active = connected ? ActiveSession() : nullptr)
	{
		active->leave_for_host_sleep(rest_console);
		leaving = true;
	}
	Stop();
}

void StreamSession::ToggleMute()
{
	if(microphone_claim.Channel() == VoiceChannel::Party)
	{
		emit PartyMutePressed();
		return;
	}
	if(!allow_unmute)
		return;
	if(const auto on = microphone_claim.Press(MicrophoneNow()))
		SwitchMicrophone(*on);
	microphone_claim.Pressed(MicrophoneNow());
}

void StreamSession::ShowMute(Controller *controller) const
{
	const auto channel = microphone_claim.Channel();
	// The party may be recording from this controller, so it isn't kept silent while a voice chat runs
	controller->SetDualsenseMic(channel == VoiceChannel::Party ? party_muted : muted, !channel && muted);
}

void StreamSession::ShowMute() const
{
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
		if(!players->IsSeated(it.key()))
			ShowMute(it.value());
}

#if CHIAKI_GUI_ENABLE_SPEEX
// The party's voices come back later than the game, as they wait in a queue of their own. A longer filter takes more
// of the processor, so it is there only while they can be heard
void StreamSession::FitEchoState()
{
	const int buffer_ms = shared_sound ? shared_sound->party_buffer_ms.load() : 10;
	const int tail_ms = microphone_claim.Channel() ? EchoCanceller::TailMs(buffer_ms) : 100;
	if(std::exchange(echo_tail_ms, tail_ms) == tail_ms)
		return;
	if(echo_state)
		speex_echo_state_destroy(echo_state);
	echo_state = speex_echo_state_init(MICROPHONE_SAMPLES, 48 * tail_ms);
	speex_preprocess_ctl(preprocess_state, SPEEX_PREPROCESS_SET_ECHO_STATE, echo_state);
}
#endif

void StreamSession::SetVoiceChannel(std::optional<VoiceChannel> channel, bool party_muted, AfterVoice after)
{
	const bool lamp_changes = std::exchange(this->party_muted, party_muted) != party_muted;
	if(channel == microphone_claim.Channel() && (channel || after != AfterVoice::Mute))
	{
		if(channel && lamp_changes)
			ShowMute();
		return;
	}
	const auto on = microphone_claim.Claim(channel, MicrophoneNow(), after);
#if CHIAKI_GUI_ENABLE_SPEEX
	if(speech_processing_enabled)
		FitEchoState();
#endif
	if(on)
		SwitchMicrophone(*on);
	ShowMute();
	WantPartySound();
	emit MutedChanged();
}

MicrophoneChoice StreamSession::MicrophoneNow() const
{
	return !muted || mic_asking ? MicrophoneChoice::On : mic_connected ? MicrophoneChoice::Muted : MicrophoneChoice::Off;
}

QString StreamSession::GetVoiceChannel() const
{
	const auto channel = microphone_claim.Channel();
	return !channel ? QString() : *channel == VoiceChannel::Game ? QStringLiteral("game") : QStringLiteral("party");
}

QString StreamSession::GetMutedAfterVoice() const
{
	switch(microphone_claim.Own(MicrophoneNow()))
	{
		case MicrophoneChoice::On: return QStringLiteral("on");
		case MicrophoneChoice::Muted: return QStringLiteral("muted");
		case MicrophoneChoice::Off: break;
	}
	return QStringLiteral("off");
}

// Without asking who has the microphone
void StreamSession::SwitchMicrophone(bool on)
{
	if(!on)
		mic_asking = false;
	if(!allow_unmute || on != muted)
		return;
	const auto active = ActiveSession();
	if(!mic_connected)
	{
#ifdef Q_OS_MACOS
		if(!mic_authorization)
		{
			mic_asking = true;
			macMicPermission(MacMicRequestCb, NewMacMicRequest(this));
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
			if(!audio_in.IsOpen())
			{
				CHIAKI_LOGE(GetChiakiLog(), "Microphone initialization failed, leaving microphone muted");
				SetMicProblem(tr("No microphone was found. Connect one, or choose another in the settings, and try again."));
				return;
			}
			const auto ticket = active ? active->microphone().connect() : libchiaking::unexpected(play::InputRefusal::not_running);
			if(!ticket)
			{
				CHIAKI_LOGE(GetChiakiLog(), "The console's microphone channel could not be opened");
				SetMicProblem(tr("The console didn't accept the microphone."));
				return;
			}
			mic_ticket = ticket.value();
			mic_connected = true;
		}
	if(!active || !active->microphone().set_muted(!muted))
	{
		CHIAKI_LOGE(GetChiakiLog(), "The microphone could not be switched");
		SetMicProblem(tr("The console didn't accept the microphone."));
		return;
	}
	SetMicProblem(QString());
	muted = !muted;
	QMetaObject::invokeMethod(this, [this]() {
		ShowMute();
	});
	audio_in.SetPaused(muted);
	WantPartySound();
	emit MutedChanged();
}

// Its own microphone hears what a party voice chat plays beside the stream
void StreamSession::WantPartySound()
{
#if CHIAKI_GUI_ENABLE_SPEEX
	if(shared_sound)
		shared_sound->party.SetWanted(!muted && speech_processing_enabled && microphone_claim.Channel());
#endif
}

int StreamSession::HandheldHaptics(bool native_steam_deck, const QList<HandheldCount> &controllers)
{
	// Counted again from what is connected, so a handheld that leaves doesn't keep counting. A handheld counts
	// once however many pads it shows, as a Legion Go 2's halves do, and a native Steam Deck counts by itself, as
	// SDL only sees it while Steam isn't running
	bool handheld = native_steam_deck;
	int others = 0;
	for(const HandheldCount &controller : controllers)
	{
		handheld = handheld || controller.handheld;
		if(!controller.handheld && !controller.steam_virtual)
			others++;
	}
	return (handheld ? 1 : 0) - others;
}

bool StreamSession::IsLoginPin(const QString &pin)
{
	return libchiaking::AccessCode::parse(pin.toStdString()).has_value();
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
	// A mouse button chosen for a controller button presses that, and is no longer the touchpad
	if(const int button = mouse_map.value(Settings::MouseButtonIndex(event->button())))
	{
		PressMapped(button, true);
		return;
	}
	if(!mouse_touch_enabled)
		return;
	// left button for touchpad gestures, others => touchpad click
	if (event->button() != Qt::MouseButton::LeftButton)
		keyboard_state.state().buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
	SendFeedbackState();
}

void StreamSession::HandleMouseReleaseEvent(QMouseEvent *event)
{
	if(const int button = mouse_map.value(Settings::MouseButtonIndex(event->button())))
	{
		PressMapped(button, false);
		return;
	}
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
	if (event->buttons() == Qt::LeftButton && !mouse_map.contains(Settings::MouseButtonIndex(Qt::LeftButton)))
	{
		float x = std::clamp(event->scenePosition().x(), 0.0, width);
		float y = std::clamp(event->scenePosition().y(), 0.0, height);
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

void StreamSession::ApplyLightBar(Controller *controller)
{
	const int own_color = tunings.value(controllers.key(controller)).light_bar;
	if(own_color < 0)
	{
		controller->ChangeLEDColor(led_color);
		return;
	}
	const uint8_t color[3] = {static_cast<uint8_t>(own_color >> 16), static_cast<uint8_t>(own_color >> 8), static_cast<uint8_t>(own_color)};
	controller->ChangeLEDColor(color);
}

void StreamSession::UpdateTunings()
{
	const ControllerTuning every = {
		.sticks = stick_options,
		.light_bar = light_bar_color,
		.haptics = haptic_override,
	};
	const auto before = std::exchange(tunings, {});
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
	{
		const QString vidpid = it.value()->GetVIDPIDString();
		tunings[it.key()] = controller_preferences.value(vidpid).Over(every);
		it.value()->SetTriggerStrength(tunings[it.key()].triggers);
		// The effect that is on now would stay
		if(tunings[it.key()].triggers == TriggerStrength::Off && before.contains(it.key()) && before[it.key()].triggers != TriggerStrength::Off)
		{
			const uint8_t clear_effect[10] = {0};
			it.value()->SetTriggerEffects(trigger_released, clear_effect, trigger_released, clear_effect);
		}
	}
	QHash<QString, QString> nicknames;
	for(auto it = controller_preferences.cbegin(); it != controller_preferences.cend(); ++it)
		nicknames[it.key()] = it->nickname;
	players->SetNicknames(nicknames);
	// Answers with who plays
	players->SetControllers(controllers, tunings);
}

void StreamSession::SetControllerPreferences(const QMap<QString, ControllerPreferences> &preferences)
{
	controller_preferences = preferences;
	UpdateTunings();
	for(const int id : std::as_const(playing))
		if(Controller *controller = controllers.value(id))
			ApplyLightBar(controller);
	UpdateHapticGain();
}

void StreamSession::UpdatePlaying()
{
	const QSet<int> before = playing;
	playing = players->PlayerOne();
	const QSet<int> here(controllers.keyBegin(), controllers.keyEnd());
	const QSet<int> stayed = seen_controllers & here;
	const bool handed_over = (before & stayed) != (playing & stayed);
	seen_controllers = here;
	handheld_seated.store(std::ranges::any_of(here, [this](int id) { return controllers[id]->IsHandheld() && players->IsSeated(id); }));
	for(int id : before - playing)
	{
		auto controller = controllers.value(id);
		if(!controller)
			continue;
		const uint8_t clear_effect[10] = {0};
		controller->SetTriggerEffects(trigger_released, clear_effect, trigger_released, clear_effect);
		rumble_player->Quiet({id, controller});
	}
	if(waveform_controller >= 0 && !Plays(waveform_controller))
		StopWaveform();
	UpdateHapticGain();
	if(const int seat = players->KeyboardSeat(); seat != keyboard_seat)
	{
		keyboard_seat = seat;
		ForgetKeys();
		// With a tap or a long press that was going on
		ReleaseTouches();
	}
	QSet<int> dualsenses;
	for(const int id : here)
		if(players->IsSeated(id) && (controllers[id]->IsDualSense() || controllers[id]->IsDualSenseEdge()))
			dualsenses.insert(id);
	// Those on an audio device may be another player's now, or may be player one's again
	if(std::exchange(seated_dualsenses, dualsenses) != dualsenses)
	{
		if(haptics_output.IsOpen() && !HapticRoute::TakesDevice(HapticPads(), haptics_name))
			DisconnectHaptics();
		if(!haptics_output.IsOpen() && waveform_controller < 0 && DualSensePlays())
			QMetaObject::invokeMethod(this, &StreamSession::WaitHaptics, Qt::QueuedConnection);
	}
	if(before == playing)
		return;
	held_controllers &= playing;
	// What its player still holds isn't for player one
	for(const int id : (playing - before) & stayed)
		held_controllers.insert(id);
	if(handed_over)
		SendFeedbackState();
	if(player_one_controller.isEmpty() && !handed_over)
		return;
	// The haptics follow whoever plays now
	if(haptics_output.IsOpen())
		DisconnectHaptics();
	if(DualSensePlays())
	{
		QMetaObject::invokeMethod(this, &StreamSession::TryWaveform, Qt::QueuedConnection);
		QTimer::singleShot(1000, this, &StreamSession::WaitHaptics);
	}
}

void StreamSession::TakeBack(int controller_id)
{
	auto controller = controllers.value(controller_id);
	if(!controller)
		return;
	controller->ChangePlayerIndex(player_index);
	controller->CorrectTilt(tilt_correction);
	ApplyLightBar(controller);
	if(controller->IsDualSense() || controller->IsDualSenseEdge())
		ShowMute(controller);
}

void StreamSession::PressLate(int controller_id, uint32_t buttons)
{
	// It was for the menu, and may have closed it
	if(input_block == 1 || chiaki_time_now_monotonic_us() < unblocked_at + 2 * ControllerTwins::window_us)
		return;
	// It may be held still
	held_controllers.remove(controller_id);
	late_buttons |= buttons;
	SendFeedbackState();
	late_timer->start();
}

bool StreamSession::DualSensePlays() const
{
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
		if(Plays(it.key()) && (it.value()->IsDualSense() || it.value()->IsDualSenseEdge()))
			return true;
	return false;
}

QList<HapticRoute::Pad> StreamSession::HapticPads() const
{
	QList<HapticRoute::Pad> pads;
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
	{
		// Only a DualSense over Bluetooth takes the waveform
		if(it.value()->IsDualSense() || it.value()->IsDualSenseEdge())
			pads.append({Plays(it.key()), it.key() != waveform_controller && !it.value()->IsWireless(), it.value()->IsDualSenseEdge(), players->IsSeated(it.key())});
	}
	return pads;
}

void StreamSession::UpdateHapticGain()
{
	float gain = haptic_override;
	if(waveform_controller >= 0)
		gain = tunings.value(waveform_controller, {.haptics = gain}).haptics;
	else
	{
		for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
		{
			if(!Plays(it.key()) || it.value()->IsWireless() || !(it.value()->IsDualSense() || it.value()->IsDualSenseEdge()))
				continue;
			gain = tunings.value(it.key(), {.haptics = gain}).haptics;
			break;
		}
	}
	haptic_gain = gain;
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

void StreamSession::ReleaseKeys()
{
	ReleaseTypedKeys();
	ForgetKeys();
	SendFeedbackState();
}

void StreamSession::ForgetKeys()
{
	keyboard_state.set_idle();
	keyboard_sticks = {};
	mapped_held.clear();
	mouse_touch_id = -1;
}

void StreamSession::ReleaseTouches()
{
	touch_state.set_idle();
	touch_tracker.clear();
	screen_tap.finger = -1;
	tap_pulse_touch = -1;
	tap_hold_timer->stop();
	tap_pulse_timer->stop();
	SendFeedbackState();
}

void StreamSession::BlockInput(bool block)
{
	input_block = block ? 1 : 2;
	held_back = {};
	if(block)
	{
		ReleaseTypedKeys();
		// Fingers are lifted unseen meanwhile
		ReleaseTouches();
	}
	else
		unblocked_at = chiaki_time_now_monotonic_us();
	players->BlockInput(block);
	SendFeedbackState();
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
	if(down && event->key() == Qt::Key_Control)
		ReleaseTypedKeys();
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

void StreamSession::SetDropTouchesUnlessClicked(bool enabled)
{
	if(drop_touches_unless_clicked.exchange(enabled) != enabled)
		SendFeedbackState();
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

	PressMapped(key_map[Qt::Key(event->key())], event->type() == QEvent::Type::KeyPress);
}

void StreamSession::PressMapped(int button, bool press_event)
{
	// A key and a mouse button can both press it
	if(press_event)
	{
		if(mapped_held[button]++ > 0)
			return;
	}
	else if(mapped_held.value(button) > 1)
	{
		mapped_held[button]--;
		return;
	}
	else
		mapped_held.remove(button);
	switch(button)
	{
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_L2:
			keyboard_state.state().l2 = press_event ? 0xff : 0;
			break;
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_R2:
			keyboard_state.state().r2 = press_event ? 0xff : 0;
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP):
			keyboard_state.state().right_y = keyboard_sticks.right_y.Press(false, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN):
			keyboard_state.state().right_y = keyboard_sticks.right_y.Press(true, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP):
			keyboard_state.state().right_x = keyboard_sticks.right_x.Press(true, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN):
			keyboard_state.state().right_x = keyboard_sticks.right_x.Press(false, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP):
			keyboard_state.state().left_y = keyboard_sticks.left_y.Press(false, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN):
			keyboard_state.state().left_y = keyboard_sticks.left_y.Press(true, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP):
			keyboard_state.state().left_x = keyboard_sticks.left_x.Press(true, press_event);
			break;
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN):
			keyboard_state.state().left_x = keyboard_sticks.left_x.Press(false, press_event);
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

bool StreamSession::ScreenTapsClick()
{
	switch(touchpad_tap_clicks)
	{
		case TapClicks::Always: return true;
		case TapClicks::Off: return false;
		case TapClicks::Automatic: break;
	}
	// Only while player one's controller can't click the touchpad itself, with one of its own or a button for it
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
		if(Plays(it.key()) && (it.value()->HasTouchpad() || (it.value()->GetButtons() & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD)))
			return false;
	return true;
}

void StreamSession::EndTapPulse()
{
	tap_pulse_timer->stop();
	if(tap_pulse_touch >= 0)
		touch_state.stop_touch(static_cast<uint8_t>(tap_pulse_touch));
	tap_pulse_touch = -1;
	UpdateScreenClick();
}

void StreamSession::UpdateScreenClick()
{
	const bool clicked = tap_pulse_touch >= 0 || (screen_tap.finger >= 0 && screen_tap.phase == ScreenTap::Phase::Holding);
	if(clicked)
		touch_state.state().buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
	else
		touch_state.state().buttons &= ~CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
}

// As in the macOS app: a quick tap clicks where it was, a long press holds the click and a finger that moves only touches
void StreamSession::HandleTouchEvent(QTouchEvent *event, qreal width, qreal height)
{
	for(const QTouchEvent::TouchPoint &touch_point : event->points())
	{
		const int id = touch_point.id();
		switch(touch_point.state())
		{
			case QEventPoint::State::Unknown:
			case QEventPoint::State::Stationary:
				continue;
			case QEventPoint::State::Pressed:
			case QEventPoint::State::Updated:
			{
				const QPointF at = touch_point.scenePosition();
				const float norm_x = std::clamp(at.x() / width, 0.0, 1.0);
				const float norm_y = std::clamp(at.y() / height, 0.0, 1.0);
				// Scale to PS TouchPad since that's what PS Console expects
				const auto psx = static_cast<uint16_t>(norm_x * PS_TOUCHPAD_MAX_X);
				const auto psy = static_cast<uint16_t>(norm_y * PS_TOUCHPAD_MAX_Y);
				auto it = touch_tracker.find(id);
				if(it == touch_tracker.end())
				{
					// A new finger ends the last tap's click
					EndTapPulse();
					const bool first = touch_tracker.isEmpty();
					// A second finger makes it a gesture of two, never a tap
					if(screen_tap.finger >= 0 && screen_tap.phase == ScreenTap::Phase::Pending)
					{
						screen_tap.phase = ScreenTap::Phase::Dragging;
						tap_hold_timer->stop();
					}
					const int8_t cid = chiaki_touch_id(touch_state.start_touch(psx, psy));
					// if cid < 0 => already too many multi-touches
					if(cid < 0)
						break;
					touch_tracker[id] = static_cast<uint8_t>(cid);
					if(first && ScreenTapsClick())
					{
						screen_tap = {id, at, ScreenTap::Phase::Pending};
						tap_hold_timer->start();
					}
				}
				else
				{
					touch_state.move_touch(it.value(), psx, psy);
					if(id == screen_tap.finger && screen_tap.phase == ScreenTap::Phase::Pending && QLineF(screen_tap.origin, at).length() > tap_slop)
					{
						screen_tap.phase = ScreenTap::Phase::Dragging;
						tap_hold_timer->stop();
					}
				}
				break;
			}
			case QEventPoint::State::Released:
			{
				const auto it = touch_tracker.find(id);
				if(it == touch_tracker.end())
					break;
				const uint8_t cid = it.value();
				touch_tracker.erase(it);
				if(id == screen_tap.finger)
				{
					const bool tapped = screen_tap.phase == ScreenTap::Phase::Pending;
					screen_tap.finger = -1;
					tap_hold_timer->stop();
					if(tapped)
					{
						// The finger stays down while the click lasts, so the console knows where it was
						tap_pulse_touch = cid;
						tap_pulse_timer->start();
						break;
					}
				}
				touch_state.stop_touch(cid);
				break;
			}
		}
	}
	UpdateScreenClick();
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

QList<int> StreamSession::OpenControllers()
{
	QList<int> opened;
#if CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	const auto available_controllers = ControllerManager::GetInstance()->GetAvailableControllers();
	for(auto controller_id : available_controllers)
	{
		if(controllers.contains(controller_id))
			continue;
		auto controller = ControllerManager::GetInstance()->OpenController(controller_id);
		if(!controller)
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open controller %d", controller_id);
			continue;
		}
		CHIAKI_LOGI(log.GetChiakiLog(), "Controller %d opened: \"%s\"", controller_id, controller->GetName().toLocal8Bit().constData());
		connect(controller, &Controller::StateChanged, this, [this, controller_id] {
			players->ControllerChanged(controller_id);
			if(!players->IsSeated(controller_id))
				SendFeedbackState();
		});
		connect(controller, &Controller::MicButtonPush, this, [this, controller_id] {
			if(Plays(controller_id))
				ToggleMute();
		});
		controllers[controller_id] = controller;
		controller->CorrectTilt(tilt_correction);
		opened.append(controller_id);
	}
#endif
	return opened;
}

StickInput::Config StreamSession::StickConfig(Controller *controller, [[maybe_unused]] bool with_deck) const
{
	bool has_motion = controller->HasMotionSensors();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	has_motion = has_motion || (sdeck && with_deck);
#endif
	StickGyroMode gyro_mode = stick_gyro_mode;
	if(gyro_mode == StickGyroMode::Automatic)
		gyro_mode = has_motion ? StickGyroMode::Off : StickGyroMode::WhileHeld;
	return {
		.gyro_mode = gyro_mode,
		.gyro_button = stick_gyro_button,
		.touch_button = controller->HasTouchpad() ? 0 : stick_touch_button,
		.touchpad_width = PS_TOUCHPAD_MAX_X,
		.touchpad_height = PS_TOUCHPAD_MAX_Y,
	};
}

void StreamSession::RecountHandheldHaptics()
{
	QList<HandheldCount> connected;
#if CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	for(Controller *controller : std::as_const(controllers))
		connected.append({controller->IsHandheld(), controller->IsSteamVirtualUnmasked()});
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	haptics_handheld = HandheldHaptics(sdeck && sdeck_haptics, connected);
#else
	haptics_handheld = HandheldHaptics(false, connected);
#endif
}

void StreamSession::UpdateGamepads()
{
#if CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
	bool dualsense_left = false;
	for(auto controller_id : controllers.keys())
	{
		auto controller = controllers[controller_id];
		if(!controller->IsConnected())
		{
			CHIAKI_LOGI(log.GetChiakiLog(), "Controller %d disconnected", controller->GetDeviceID());
			controllers.remove(controller_id);
			stick_inputs.remove(controller_id);
			rumble_player->Forget(controller_id);
			players->Forget(controller_id);
			dualsense_left = dualsense_left || controller->IsDualSense() || controller->IsDualSenseEdge();
			if (controller_id == waveform_controller)
				StopWaveform();
			controller->Unref();
		}
	}

	const QList<int> opened = OpenControllers();
	RecountHandheldHaptics();
	// Once, with all of them, or the first would count as the only ones there when the stream starts
	UpdateTunings();

	if(dualsense_left)
	{
		// The haptics may have been its own, or those of another one that stays
		if(haptics_output.IsOpen() && !HapticRoute::TakesDevice(HapticPads(), haptics_name))
			DisconnectHaptics();
		if(!haptics_output.IsOpen())
			QMetaObject::invokeMethod(this, &StreamSession::WaitHaptics, Qt::QueuedConnection);
	}

	for(const int controller_id : opened)
	{
		auto controller = controllers[controller_id];
		if(tunings[controller_id].light_bar >= 0)
			ApplyLightBar(controller);
		stick_inputs[controller_id].Configure(StickConfig(controller, true));
		QTimer::singleShot(1000, this, [this, controller_id] {
			// The controller may have been removed (and released) before this fires
			// (e.g. a quick disconnect), so re-look it up instead of capturing a raw pointer.
			auto controller = controllers.value(controller_id);
			if(!controller || players->IsSeated(controller_id))
				return;
			controller->ChangePlayerIndex(player_index);
			ApplyLightBar(controller);
		});
		if (controller->IsDualSense() || controller->IsDualSenseEdge())
		{
			uint8_t trigger_intensity = (ps5_trigger_intensity < 0) ? 0xF0 : ps5_trigger_intensity;
			uint8_t rumble_intensity = (ps5_rumble_intensity < 0) ? 0x0F : ps5_rumble_intensity;
			ShowMute(controller);
			if(haptics_output.IsOpen())
				continue;
			if(waveform_controller < 0 && Plays(controller_id))
				StartWaveform(controller_id);
			// Connect haptics audio device with a delay to give the sound system time to set up
			QTimer::singleShot(1000, this, &StreamSession::WaitHaptics);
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
	if(generation != haptics_retry_generation || stopped.load() || !DualSensePlays())
		return;
	ConnectHaptics();
	if(haptics_output.IsOpen())
		return;
	TryWaveform();
	if(waveform_controller >= 0)
		return;
	// The audio device can take a moment to open after it appears, so keep trying with a growing
	// delay; one that appears later still is picked up when SDL reports it. A DualSense on battery
	// has no audio device to wait for, but may not take haptics over Bluetooth right away either
#ifdef CHIAKI_DUALSENSE_BT_HAPTICS
	const bool possible = true;
#else
	const bool possible = HapticRoute::OverUsb(HapticPads());
#endif
	static const int retry_delays_ms[] = { 500, 1000, 1000, 2000, 2000, 4000, 4000 };
	if(!possible || haptics_retry_attempt >= std::size(retry_delays_ms))
		return;
	QTimer::singleShot(retry_delays_ms[haptics_retry_attempt++], this, [this, generation] { RetryHaptics(generation); });
}

void StreamSession::LoadPlayerButtons(const Settings *settings)
{
	player_buttons.clear();
	for(int seat = 0; seat < PlayerButtons::players; seat++)
		if(const QString saved = settings->GetPlayerButtons(seat); !saved.isEmpty())
			player_buttons.insert(seat, PlayerButtons::Read(saved));
	players->SetPlayerButtons(player_buttons);
}

ChiakiControllerState StreamSession::ControllersState()
{
	ChiakiControllerState merged;
	merged.set_idle();
	merged.state().buttons = late_buttons;
	const uint64_t now = chiaki_time_now_monotonic_us();
	bool tick = false;
	for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
	{
		if(!Plays(it.key()))
			continue;
		StickInput &stick = stick_inputs[it.key()];
		ChiakiControllerState state = it.value()->GetState();
		if(held_controllers.contains(it.key()))
		{
			if(state.state().buttons)
				continue;
			held_controllers.remove(it.key());
		}
		if(const auto own = player_buttons.constFind(0); own != player_buttons.cend())
			PlayerButtons::Apply(*own, state);
		AdjustSticks(state, tunings[it.key()].sticks);
		merged = merged.merged(stick.Apply(state, now));
		tick = tick || stick.NeedsTick();
	}
	if(!tick)
		stick_timer->stop();
	else if(!stick_timer->isActive())
		stick_timer->start();
	return merged;
}

void StreamSession::HoldBackForMenus(ChiakiControllerState &state)
{
	if(!input_block)
		return;
	if(input_block == 1)
	{
		state.set_idle();
		ForgetKeys();
		return;
	}
	// What closed the menu is still held: each part stays from the console until it's let go, on its own, so
	// one that never reads released keeps back only itself
	auto &given = state.state();
	constexpr int stick_rest = 8192;
	const auto off_rest = [](int16_t x, int16_t y) { return std::abs(x) > stick_rest || std::abs(y) > stick_rest; };
	if(!held_back.taken)
	{
		held_back.taken = true;
		held_back.buttons = given.buttons;
		held_back.l2 = given.l2 != 0;
		held_back.r2 = given.r2 != 0;
		held_back.left = off_rest(given.left_x, given.left_y);
		held_back.right = off_rest(given.right_x, given.right_y);
	}
	held_back.buttons &= given.buttons;
	held_back.l2 = held_back.l2 && given.l2 != 0;
	held_back.r2 = held_back.r2 && given.r2 != 0;
	held_back.left = held_back.left && off_rest(given.left_x, given.left_y);
	held_back.right = held_back.right && off_rest(given.right_x, given.right_y);
	given.buttons &= ~held_back.buttons;
	if(held_back.l2)
		given.l2 = 0;
	if(held_back.r2)
		given.r2 = 0;
	if(held_back.left)
		given.left_x = given.left_y = 0;
	if(held_back.right)
		given.right_x = given.right_y = 0;
	if(!held_back.buttons && !held_back.l2 && !held_back.r2 && !held_back.left && !held_back.right)
	{
		input_block = 0;
		held_back = {};
	}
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
	if(!handheld_seated.load())
		state = state.merged(sdeck_state);
#endif
	if(!keyboard_seat)
		state = state.merged(KeyboardState());

	HoldBackForMenus(state);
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
	if(!handheld_seated.load())
		state = state.merged(sdeck_state);
#endif
	if(!keyboard_seat)
		state = state.merged(KeyboardState());

	HoldBackForMenus(state);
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
	if(keyboard_seat)
		players->KeyboardChanged();
}

ChiakiControllerState StreamSession::KeyboardState() const
{
	return keyboard_state.merged(touch_state);
}

void StreamSession::InitAudio(unsigned int channels, unsigned int rate)
{
	StopAudioOutDrainThread();
	allow_unmute = true;
	// Only for the first audio: a later format change must not switch the microphone
	if(!std::exchange(mic_started, true))
	{
		if(const auto on = microphone_claim.Start(start_mic_unmuted, MicrophoneNow()))
			SwitchMicrophone(*on);
	}
	audio_out.Close();
	{
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_buf.clear();
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}

	audio_out_sample_size = sizeof(int16_t) * channels;
	AudioDevice::Options options;
	options.name = audio_out_device_name;
	options.spec = { SDL_AUDIO_S16, static_cast<int>(channels), static_cast<int>(rate) };
	options.sample_frames = static_cast<int>(audio_buffer_size / audio_out_sample_size);
	if(!audio_out.Open(options))
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open Audio Output Device '%s': %s", qPrintable(audio_out_device_name), SDL_GetError());
		if(!options.name.isEmpty())
		{
			options.name.clear();
			if(!audio_out.Open(options))
				CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open default Audio Output Device: %s", SDL_GetError());
		}
	}
	audio_out_options = options;

	{
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_buf.resize((int)(audio_buffer_size * 8));
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}

	// Without a device now, one that is connected later plays
	audio_ready.store(true);
	if(!audio_out.IsOpen())
		return;
	audio_out.SetPaused(false);
	StartAudioOutDrainThread();

	CHIAKI_LOGI(log.GetChiakiLog(), "Audio Device '%s' opened for %u channels @ %u Hz, it plays %s",
				options.name.isEmpty() ? "Auto" : qPrintable(options.name), channels, rate, qPrintable(audio_out.Description()));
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
		{
			QMutexLocker locker(&echo_to_cancel_mutex);
			echo_to_cancel.clear();
		}
#endif
	};

	audio_in.Close();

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

	AudioDevice::Options options;
	options.name = audio_in_device_name;
	options.spec = { SDL_AUDIO_S16, static_cast<int>(channels), static_cast<int>(rate) };
	options.sample_frames = static_cast<int>(audio_buffer_size / 4);
	options.recorded = [this](const uint8_t *data, size_t size) { QueueMicData(data, size); };
	if(!audio_in.Open(options))
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open Microphone '%s': %s", qPrintable(audio_in_device_name), SDL_GetError());
		if(options.name.isEmpty())
		{
			clear_mic_buffers();
			return;
		}
		options.name.clear();
		if(!audio_in.Open(options))
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open default Microphone: %s", SDL_GetError());
			clear_mic_buffers();
			return;
		}
	}

	audio_in_options = options;

	CHIAKI_LOGI(log.GetChiakiLog(), "Microphone '%s' opened for %u channels @ %u Hz, it records %s",
			options.name.isEmpty() ? "Auto" : qPrintable(options.name), channels, rate, qPrintable(audio_in.Description()));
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

	const int16_t *mono = mic_buf.buf;
	QByteArray echo_data;
	{
		QMutexLocker locker(&echo_to_cancel_mutex);
		if(!echo_to_cancel.isEmpty())
			echo_data = echo_to_cancel.dequeue();
	}
	// The voices of a party that plays beside the game
	if(shared_sound && shared_sound->party.IsWanted())
	{
		FitEchoState();
		if(echo_data.isEmpty())
			echo_data.fill(0, static_cast<qsizetype>(MICROPHONE_SAMPLES * sizeof(int16_t)));
		shared_sound->party.MixInto({reinterpret_cast<int16_t *>(echo_data.data()), MICROPHONE_SAMPLES});
	}

	if(!echo_data.isEmpty())
	{
		auto echo = reinterpret_cast<const int16_t *>(echo_data.constData());
		speex_echo_cancellation(echo_state, mic_buf.buf, echo, echo_buf);
		speex_preprocess_run(preprocess_state, echo_buf);
		mono = echo_buf;
	}
	else
	{
		speex_preprocess_run(preprocess_state, mic_buf.buf);
	}

	std::array<int16_t, MICROPHONE_SAMPLES * 2> stereo;
	for(size_t i = 0; i < MICROPHONE_SAMPLES; i++)
		stereo[i * 2] = stereo[i * 2 + 1] = mono[i];
	SendMicFrame(stereo.data());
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
	haptics_wanted = true;
#ifdef Q_OS_LINUX
	// Haptics work most reliably with Pipewire, which SDL chose by itself as it started if it could
	const char *driver = SDL_GetCurrentAudioDriver();
	if(!driver || !strstr(driver, "pipewire"))
	{
		CHIAKI_LOGW(
			log.GetChiakiLog(),
			"Haptics output is not using Pipewire, this may not work reliably. (was: '%s')",
			driver ? driver : "none");
	}
#endif
}

void StreamSession::DisconnectHaptics()
{
	haptics_retry_generation++;
	haptics_output.Close();
	// A DualSense still connected over Bluetooth takes the haptics the USB one had
	QMetaObject::invokeMethod(this, &StreamSession::TryWaveform, Qt::QueuedConnection);
}

void StreamSession::TryWaveform()
{
	if(stopped.load() || waveform_controller >= 0 || haptics_output.IsOpen())
		return;
	for(auto id : controllers.keys())
	{
		auto controller = controllers.value(id);
		if(controller && Plays(id) && (controller->IsDualSense() || controller->IsDualSenseEdge()))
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
	UpdateHapticGain();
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
	UpdateHapticGain();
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

QList<RumblePlayer::Target> StreamSession::RumbleTargets()
{
	const bool haptics = rumble_haptics_intensity != RumbleHapticsIntensity::Off && waveform_controller < 0 && !haptics_output.IsOpen();
	QList<RumblePlayer::Target> targets;
	for(auto [id, controller] : controllers.asKeyValueRange())
	{
		if(!Plays(id))
			continue;
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		if(haptics_handheld < 1 && (controller->IsHandheld() || (sdeck && controller->IsSteamVirtualUnmasked())))
#else
		if(haptics_handheld < 1 && controller->IsHandheld())
#endif
			continue;
		const ControllerTuning own = tunings.value(id);
		const bool stands_in = haptics && own.haptic_rumble > 0;
		// With its rumble off nothing is sent at all, as even a zero could disturb its haptics
		if(own.rumble <= 0 && !stands_in)
			continue;
		targets.append({id, controller, stands_in, own.rumble, own.haptic_rumble});
	}
	return targets;
}

void StreamSession::PauseWaveform(int controller_id)
{
	auto controller = controllers.value(controller_id);
	if(!controller || controller_id != waveform_controller || waveform_paused)
		return;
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
	controller->SetWaveformMode(false);
	waveform_paused = true;
}

void StreamSession::ResumeWaveform(int controller_id)
{
	auto controller = controllers.value(controller_id);
	if(!controller || controller_id != waveform_controller || !waveform_paused)
		return;
	if(controller->SetWaveformMode(true))
	{
		waveform_paused = false;
		waveform_on.store(true);
		return;
	}
	// Until it takes them again, its motors play the haptics
	CHIAKI_LOGW(log.GetChiakiLog(), "DualSense haptics over Bluetooth didn't come back after rumble, trying again");
	StopWaveform();
	QMetaObject::invokeMethod(this, &StreamSession::WaitHaptics, Qt::QueuedConnection);
}

void StreamSession::ReleaseAudioOut()
{
	StopAudioOutDrainThread();
	audio_out.Close();
}

void StreamSession::ReopenAudioOut()
{
	bool opened = audio_out.Open(audio_out_options);
	if(!opened && !audio_out_options.name.isEmpty())
	{
		audio_out_options.name.clear();
		opened = audio_out.Open(audio_out_options);
	}
	if(!opened)
	{
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to open the Audio Output Device again: %s", SDL_GetError());
		return;
	}
	audio_out.SetPaused(false);
	StartAudioOutDrainThread();
	CHIAKI_LOGI(log.GetChiakiLog(), "The Audio Device was opened again as '%s', it plays %s", audio_out_options.name.isEmpty() ? "Auto" : qPrintable(audio_out_options.name), qPrintable(audio_out.Description()));
}

void StreamSession::AudioDeviceRemoved(SDL_AudioDeviceID device)
{
	if(audio_out.Is(device))
	{
		ReleaseAudioOut();
		ReopenAudioOut();
	}
	if(audio_in.Is(device))
		ReopenMic();
	if(haptics_output.Is(device))
	{
		DisconnectHaptics();
		WaitHaptics();
	}
}

void StreamSession::ReturnToChosenAudioOut()
{
	if(!audio_ready.load())
		return;
	// Nothing plays at all when the last device had gone
	if(audio_out.IsOpen() && (audio_out_options.name == audio_out_device_name || !AudioDevice::Names(false).contains(audio_out_device_name)))
		return;
	ReleaseAudioOut();
	audio_out_options.name = audio_out_device_name;
	ReopenAudioOut();
}

void StreamSession::ReturnToChosenMic()
{
	if(audio_in.IsOpen() && audio_in_options.name != audio_in_device_name && AudioDevice::Names(true).contains(audio_in_device_name))
		ReopenMic();
}

void StreamSession::ReopenMic()
{
	const SDL_AudioSpec spec = audio_in_options.spec;
	InitMic(static_cast<unsigned int>(spec.channels), static_cast<unsigned int>(spec.freq));
	if(audio_in.IsOpen())
	{
		audio_in.SetPaused(muted);
		return;
	}
	if(const auto active = ActiveSession())
		static_cast<void>(active->microphone().set_muted(true));
	const bool was_on = !muted;
	MuteAgain();
	if(was_on)
		SetMicProblem(tr("No microphone was found. Connect one, or choose another in the settings, and try again."));
}

void StreamSession::ConnectHaptics()
{
	if(haptics_output.IsOpen())
	{
		CHIAKI_LOGW(this->log.GetChiakiLog(), "Haptics already connected to an attached DualSense controller, ignoring additional controllers.");
		return;
	}
	if(!haptics_wanted)
		return;
	const QList<HapticRoute::Pad> pads = HapticPads();
	if(!HapticRoute::OverUsb(pads))
		return;
#ifdef Q_OS_MACOS
	CHIAKI_LOGW(this->log.GetChiakiLog(), "If haptics aren't working, please configure your DualSense audio device as quadrophonic in Applications/Utitilities/Audio Midi Setup on your Mac");
#endif
	AudioDevice::Options options;
	options.spec = { SDL_AUDIO_S16, HAPTICS_CHANNELS, HAPTICS_DEVICE_RATE };
	options.sample_frames = HAPTICS_DEVICE_RATE / 100;
	options.queued_rate = HAPTICS_RATE;
	// With only two channels the haptics would come out of the controller's speaker
	options.least_channels = HAPTICS_CHANNELS;
	bool found = false;
	auto names = AudioDevice::Names(false);
	// Those that are surely one come before those that may be another controller
	std::ranges::stable_partition(names, [](const QString &name) { return name.contains("DualSense"); });
	for(const QString &name : std::as_const(names))
	{
		if(!HapticRoute::TakesDevice(pads, name))
			continue;
		found = true;
		options.name = name;
		// Opening can take long, and the motors would hold what they were last told all that time
		for(auto [id, controller] : controllers.asKeyValueRange())
		{
			if(Plays(id) && (controller->IsDualSense() || controller->IsDualSenseEdge()))
				rumble_player->Quiet({id, controller});
		}
		if(!haptics_output.OpenBeside(audio_out, options, [this] { ReleaseAudioOut(); }, [this] { ReopenAudioOut(); }))
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Could not open SDL Audio Device %s for haptics output: %s", qPrintable(name), SDL_GetError());
			continue;
		}
		haptics_output.SetPaused(false);
		haptics_name = name;
		const char *driver = SDL_GetCurrentAudioDriver();
		CHIAKI_LOGI(log.GetChiakiLog(), "Haptics Audio Device '%s' opened, it plays %s (driver=%s)", qPrintable(name), qPrintable(haptics_output.Description()), driver ? driver : "none");
		// The controller was plugged in: its audio carries the haptics now
		QMetaObject::invokeMethod(this, &StreamSession::StopWaveform);
		QMetaObject::invokeMethod(this, [this]() {
			const uint8_t clear_effect[10] = { 0 };
			for(auto [id, controller] : controllers.asKeyValueRange())
			{
				if(Plays(id) && (controller->IsDualSense() || controller->IsDualSenseEdge()))
				{
					// The motors would keep the haptics from playing
					rumble_player->Quiet({id, controller});
					controller->SetTriggerEffects(0x05, clear_effect, 0x05, clear_effect);
				}
			}
		});
		return;
	}
	if(found)
		CHIAKI_LOGW(log.GetChiakiLog(), "DualSense features were enabled and a DualSense is connected, but its audio device can't play haptics now");
	else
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
	if(!audio_ready.load() || !audio_out.IsOpen() || !audio_volume)
		return;

	QByteArray buf((int)(samples_count * audio_out_sample_size), 0);

	// If the SDL queue runs away, drop the stale backlog and resume from the latest frame.
	if(audio_out.Queued() > 3 * audio_buffer_size)
	{
		CHIAKI_LOGW(log.GetChiakiLog(), "Audio queue exceeded latency threshold, clearing queued audio");
		audio_out.Clear();
		QMutexLocker locker(&audio_out_ring_mutex);
		audio_out_ring_read_pos = 0;
		audio_out_ring_write_pos = 0;
		audio_out_ring_fill = 0;
		audio_out_overflow_logged = false;
	}
	if(audio_volume < AUDIO_VOLUME_MAX)
		SDL_MixAudio((uint8_t *)buf.data(), reinterpret_cast<const uint8_t *>(og_buf), SDL_AUDIO_S16, buf.size(), audio_volume / float(AUDIO_VOLUME_MAX));
	else
		memcpy(buf.data(), og_buf, (size_t)buf.size());
	ShareSound(buf, samples_count);
#if CHIAKI_GUI_ENABLE_SPEEX
	// change samples to mono for processing with SPEEX
	if(mic_buf.buf && speech_processing_enabled && !muted)
	{
		if(buf.size() != (int)(mic_buf.size_bytes * 2))
		{
			CHIAKI_LOGW(log.GetChiakiLog(),
				"Skipping echo reference frame with unexpected size %d, expected %u",
				static_cast<int>(buf.size()), mic_buf.size_bytes * 2);
			goto queue_audio;
		}
		QByteArray echo_frame(static_cast<qsizetype>(mic_buf.size_bytes), Qt::Uninitialized);
		const auto *stereo = reinterpret_cast<const int16_t *>(buf.constData());
		auto *mono = reinterpret_cast<int16_t *>(echo_frame.data());
		for(size_t i = 0; i < mic_buf.size_bytes / sizeof(int16_t); i++)
			mono[i] = static_cast<int16_t>((stereo[i * 2] + stereo[i * 2 + 1]) / 2);
		QMutexLocker locker(&echo_to_cancel_mutex);
		if(echo_to_cancel.size() >= ECHO_QUEUE_MAX)
			echo_to_cancel.dequeue();
		echo_to_cancel.enqueue(echo_frame);
	}
#endif
queue_audio:
	QueueAudioOutData(buf);
}

// For the microphone of a party voice chat, which hears the game as well
void StreamSession::ShareSound(const QByteArray &frame, size_t samples_count)
{
	const size_t channels = audio_out_sample_size / sizeof(int16_t);
	if(!shared_sound || !shared_sound->game.IsWanted() || audio_out_options.spec.freq != 48000 || !channels)
		return;
	const auto *samples = reinterpret_cast<const int16_t *>(frame.constData());
	std::array<int16_t, 1024> mono;
	samples_count = std::min(samples_count, mono.size());
	for(size_t i = 0; i < samples_count; i++)
	{
		int sum = 0;
		for(size_t channel = 0; channel < channels; channel++)
			sum += samples[i * channels + channel];
		mono[i] = static_cast<int16_t>(sum / static_cast<int>(channels));
	}
	shared_sound->game.Put({mono.data(), samples_count});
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

	while(audio_out.IsOpen())
	{
		if(audio_out.Queued() > 3 * audio_buffer_size)
		{
			CHIAKI_LOGW(log.GetChiakiLog(), "Audio queue exceeded latency threshold, clearing queued audio");
			audio_out.Clear();
			QMutexLocker locker(&audio_out_ring_mutex);
			audio_out_ring_read_pos = 0;
			audio_out_ring_write_pos = 0;
			audio_out_ring_fill = 0;
			audio_out_overflow_logged = false;
		}

		if(audio_out.Queued() >= target_queue_size)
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
			size_t remaining_target = target_queue_size - audio_out.Queued();
			size_t chunk_size = qMin(audio_out_ring_fill, qMin(remaining_target, capacity - audio_out_ring_read_pos));
			audio_chunk = QByteArray(audio_out_ring_buf.constData() + audio_out_ring_read_pos, (int)chunk_size);
			audio_out_ring_read_pos = (audio_out_ring_read_pos + chunk_size) % capacity;
			audio_out_ring_fill -= chunk_size;
		}

		if(!audio_out.Queue(audio_chunk.constData(), (size_t)audio_chunk.size()))
		{
			CHIAKI_LOGE(log.GetChiakiLog(), "Failed to queue audio frame: %s", SDL_GetError());
			audio_out.Clear();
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
				has_pending_audio = audio_out.IsOpen() && audio_out_ring_fill > 0;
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
	if(authorization != AUTHORIZED)
		mic_asking = false;
	switch(authorization)
	{
		case AUTHORIZED:
			mic_authorization = true;
			// Asked twice, it answers twice, and it can have been turned off again meanwhile
			if(std::exchange(mic_asking, false))
				SwitchMicrophone(true);
			break;
		case DENIED:
			CHIAKI_LOGE(GetChiakiLog(), "You have denied mic access. Please manually enable mic access in your System Preferences.");
			SetMicProblem(tr("Microphone access is off. Allow chiaki-ng in System Settings under Privacy & Security, then try again."));
			break;
		case RESTRICTED:
			CHIAKI_LOGE(GetChiakiLog(), "Access to the microphone is restricted. Please change your parental controls to allow enabling mic access if desired.");
			SetMicProblem(tr("This Mac doesn't allow apps to use the microphone. Check Screen Time in System Settings."));
			break;
	}
}
#endif

void StreamSession::PushHapticsFrame(const uint8_t *buf, size_t buf_size)
{
	if(stopped.load())
		return;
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

	if(waveform_on.load() && !haptics_output.IsOpen())
	{
		// The console's haptics intensity Off silences them here as it does over USB
		if(ps5_rumble_intensity < 0)
			return;
		const float gain = std::clamp(haptic_gain.load(), 0.0f, DualSenseWave::largest_gain) * rumble_multiplier;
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
	if(sdeck && haptics_handheld > 0 && enable_steamdeck_haptics && !handheld_seated.load())
	{
		if(ps5_rumble_intensity < 0 || haptic_override < 0.01)
			return;
		float intensity = haptic_override * rumble_multiplier;
		const uint64_t now = chiaki_time_now_monotonic_ms();
		uint64_t timestamp = now;
		sdeck_haptic_blocks.Push(buf, buf_size, now, [this, intensity, &timestamp](const HapticBlocks::Side &left, const HapticBlocks::Side &right) {
			haptic_packet_t packetl = {0}, packetr = {0};
			packetl.timestamp = timestamp;
			packetr.timestamp = timestamp;
			// Two blocks from one piece play one after the other
			timestamp += STEAMDECK_HAPTIC_INTERVAL_MS;
			for(size_t i = 0; i < HapticBlocks::frames; i++)
			{
				packetl.haptic_packet[i] = static_cast<int16_t>(std::clamp(left[i] * intensity, float(INT16_MIN), float(INT16_MAX)));
				packetr.haptic_packet[i] = static_cast<int16_t>(std::clamp(right[i] * intensity, float(INT16_MIN), float(INT16_MAX)));
			}
			emit SdeckHapticPushed(packetl, packetr);
		});
		return;
	}
#endif
	if(rumble_haptics_intensity != RumbleHapticsIntensity::Off && !haptics_output.IsOpen())
	{
		rumble_player->PushHaptics(buf, buf_size, RumbleGain(rumble_haptics_intensity));
		return;
	}
	if(!haptics_output.IsOpen())
		return;
	if(ps5_rumble_intensity < 0)
		return;
	// The controller plays haptics from the third and fourth channels; SDL resamples them
	const size_t frames = buf_size / (2 * sizeof(int16_t));
	QVarLengthArray<int16_t, 256> output(static_cast<qsizetype>(frames * HAPTICS_CHANNELS));
	const float gain = haptic_gain.load() * rumble_multiplier;
	const bool scaled = gain <= 0.99f || gain >= 1.01f;
	for(size_t frame = 0; frame < frames; frame++)
	{
		int16_t sides[2];
		memcpy(sides, buf + frame * sizeof(sides), sizeof(sides));
		int16_t *out = output.data() + frame * HAPTICS_CHANNELS;
		out[0] = out[1] = 0;
		for(int side = 0; side < 2; side++)
			out[2 + side] = scaled ? static_cast<int16_t>(std::clamp(sides[side] * gain, float(INT16_MIN), float(INT16_MAX))) : sides[side];
	}

	// Keep at most 60 ms queued so haptics don't fall behind the game after a network stall
	if(haptics_output.Queued() > HAPTICS_RATE * HAPTICS_CHANNELS * sizeof(int16_t) * 60 / 1000)
		haptics_output.Clear();

	if(!haptics_output.Queue(output.constData(), static_cast<size_t>(output.size()) * sizeof(int16_t)))
		CHIAKI_LOGE(log.GetChiakiLog(), "Failed to submit haptics audio to device: %s", SDL_GetError());
}

void StreamSession::on_state(play::SessionState state)
{
	if(state == play::SessionState::connecting || state == play::SessionState::ended)
		QMetaObject::invokeMethod(this, [this] { players->SessionLost(); }, Qt::QueuedConnection);
	if(state != play::SessionState::playing)
		return;
	QMetaObject::invokeMethod(this, [this] {
		if(const auto active = ActiveSession(); active && !stopped.load())
			players->SessionPlaying(QString::number(active->player().account_id().value()));
		connect_timer.invalidate();
		SetConnectionNotice(QString());
		// A reconnected stream has been connected all along for the rest of the app
		was_connected = true;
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
	const bool stayed_on = outcome.rest() == play::RestOutcome::refused;
	const QString explained = PlayFailureText(outcome);
	QMetaObject::invokeMethod(this, [this, reason, text, failure, stayed_on, explained] {
		failure_text = explained;
		if(stayed_on)
			emit RestRefused();
		SessionEnded(reason, text, failure, true);
	}, Qt::QueuedConnection);
}

void StreamSession::SessionEnded(ChiakiQuitReason reason, const QString &reason_str, PsnFailure psn_failure, bool can_retry)
{
	if(can_retry && !stopped.load() && !connected && duid.isEmpty() && chiaki_quit_reason_is_error(reason) && connect_timer.elapsed() < SESSION_RETRY_SECONDS * 1000)
	{
		SetConnectStep(tr("The console isn't ready yet, trying again"), 0);
		retry_timer->start();
		return;
	}
	connected = false;
	emit ConnectedChanged();
	if(!duid.isEmpty() && psn_failure != PsnFailure::None)
	{
		emit PsnConnectFailed(psn_failure);
	}
	ReportQuit(reason, reason_str);
}

void StreamSession::ReportQuit(ChiakiQuitReason reason, const QString &reason_str)
{
	if(!std::exchange(quit_reported, true))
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

void StreamSession::SetConnectStep(const QString &step, int stage)
{
	QMetaObject::invokeMethod(this, [this, step, stage] {
		if(connect_step == step && connect_stage == stage)
			return;
		connect_step = step;
		connect_stage = stage;
		emit ConnectStepChanged();
	}, Qt::QueuedConnection);
}

void StreamSession::on_connection_waiting(bool waiting)
{
	SetConnectionNotice(waiting ? tr("Connection lost. Waiting for the console...") : QString());
	// Whatever text the console was asking for is gone with the connection
	if(waiting)
		emit consoleKeyboardClosed();
}

void StreamSession::on_connect_progress(const play::ConnectProgress &progress)
{
	if(progress.reconnecting)
	{
		// The screens for the first connection are long gone
		SetConnectionNotice(tr("Reconnecting, attempt %1...").arg(progress.attempt));
		return;
	}
	const QString step = progress.wait && progress.wait->reason == libchiaking::progress::WaitReason::previous_session_closing
		? tr("Waiting for the previous stream to close") : ConnectStepText(progress.step);
	SetConnectStep(progress.attempt > 1 ? tr("%1, attempt %2").arg(step).arg(progress.attempt) : step, ConnectStageOf(progress.step));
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
	emit consoleKeyboardOpened(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

void StreamSession::on_keyboard_text(std::string_view text)
{
	emit consoleKeyboardTextChanged(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

void StreamSession::on_keyboard_closed()
{
	emit consoleKeyboardClosed();
}

void StreamSession::on_seat_passcode_needed(controllers::SeatNumber seat, bool retry)
{
	QMetaObject::invokeMethod(this, [this, seat, retry] { players->PasscodeNeeded(seat.index(), retry); }, Qt::QueuedConnection);
}

void StreamSession::on_seat_joined(controllers::SeatNumber seat, controllers::SeatLight light)
{
	QMetaObject::invokeMethod(this, [this, seat, light] { players->Joined(seat.index(), light.red << 16 | light.green << 8 | light.blue); }, Qt::QueuedConnection);
}

void StreamSession::on_seat_left(controllers::SeatNumber seat)
{
	QMetaObject::invokeMethod(this, [this, seat] { players->Left(seat.index()); }, Qt::QueuedConnection);
}

void StreamSession::on_seat_refused(const play::SeatRefusal &refusal)
{
	QMetaObject::invokeMethod(this, [this, refusal] { players->Refused(refusal); }, Qt::QueuedConnection);
}

void StreamSession::on_picture_blocked(bool blocked)
{
	CantDisplayMessage(blocked);
}

void StreamSession::on_stream_description(const media::StreamDescription &description)
{
	ConfigureAudio(description.audio, false);
	QMetaObject::invokeMethod(this, [this, picture = description.picture] { granted_picture = picture; }, Qt::QueuedConnection);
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
	{
		if(!stopped.load())
			players->Feedback(feedback);
		return;
	}
	using controllers::FeedbackIntensity;

	if(const auto *haptics = feedback.get<controllers::HapticAudio>())
	{
		PushHapticsFrame(reinterpret_cast<const uint8_t *>(haptics->pcm.data()), haptics->pcm.size());
	}
	else if(const auto *rumble = feedback.get<controllers::Rumble>())
	{
		QMetaObject::invokeMethod(this, [this, left = rumble->left, right = rumble->right] {
			rumble_player->SetConsoleRumble(left, right);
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
			for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
				if(tunings[it.key()].light_bar < 0 && !players->IsSeated(it.key()))
					it.value()->ChangeLEDColor(led_state);
		});
	}
	else if(const auto *motion = feedback.get<controllers::MotionSettings>())
	{
		QMetaObject::invokeMethod(this, [this, on = motion->tilt_correction != 0]() {
			tilt_correction = on;
#if CHIAKI_GUI_ENABLE_SETSU
			orient_tracker.correct_tilt(on);
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
			sdeck_orient_tracker.correct_tilt(on);
#endif
			for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
				if(!players->IsSeated(it.key()))
					it.value()->CorrectTilt(on);
		});
	}
	else if(const auto *player = feedback.get<controllers::PlayerLeds>())
	{
		player_index = player->player;
		QMetaObject::invokeMethod(this, [this]() {
			for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
				if(!players->IsSeated(it.key()))
					it.value()->ChangePlayerIndex(player_index);
		});
	}
	else if(feedback.get<controllers::MotionReset>())
	{
	QMetaObject::invokeMethod(this, [this]() {
		for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
			if(!players->IsSeated(it.key()))
				it.value()->resetMotionControls();
	});
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	if(sdeck)
	{
		sdeck_accel_zero = AccelZero::active({sdeck_real_accel.offset().x, sdeck_real_accel.offset().y, sdeck_real_accel.offset().z}, false);
		sdeck_orient_tracker = {};
		sdeck_orient_tracker.correct_tilt(tilt_correction);
		sdeck_orient_tracker.update({sdeck_state.state().gyro_x, sdeck_state.state().gyro_y, sdeck_state.state().gyro_z}, {sdeck_real_accel.offset().x, sdeck_real_accel.offset().y, sdeck_real_accel.offset().z}, sdeck_accel_zero, static_cast<uint32_t>(chiaki_time_now_monotonic_us()));
		sdeck_orient_tracker.apply(sdeck_state.state());
	}
#endif
#if CHIAKI_GUI_ENABLE_SETSU
	setsu_accel_zero = AccelZero::active({setsu_real_accel.offset().x, setsu_real_accel.offset().y, setsu_real_accel.offset().z}, false);
	orient_tracker = {};
	orient_tracker.correct_tilt(tilt_correction);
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
		rumble_player->SetIntensity(ps5_rumble_intensity < 0 ? 0.0f : rumble_multiplier);
		// One setting of the console for everyone
		players->SetRumbleIntensity(ps5_rumble_intensity < 0 ? 0.0f : rumble_multiplier);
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
		players->SetTriggersOn(ps5_trigger_intensity >= 0);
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
		QMetaObject::invokeMethod(this, [this, held, released]() {
			for(auto it = controllers.cbegin(); it != controllers.cend(); ++it)
				if((released && !players->IsSeated(it.key())) || (Plays(it.key()) && tunings[it.key()].triggers != TriggerStrength::Off))
					it.value()->SetTriggerEffects(held.left.mode, held.left.parameters.data(), held.right.mode, held.right.parameters.data());
		});
	}
}

void StreamSession::SendControllerState(const ChiakiControllerState &state)
{
	// The session refuses input until it runs, and the next change sends the whole state anyway
	const auto active = ActiveSession();
	if(!active)
		return;
	// Last, so no touch gets past it: the on-screen touchpad, the mouse, the stick and the D-pad's touches too
	ChiakiControllerState sent = state;
	if(drop_touches_unless_clicked.load())
		PlayerButtons::DropTouchesUnlessClicked(sent);
	static_cast<void>(active->controllers().send(controllers::SeatNumber::first(), sent.state()));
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
	if(granted_picture)
	{
		QStringList parts;
		if(granted_picture->width)
			parts << QStringLiteral("%1×%2").arg(granted_picture->width).arg(granted_picture->height);
		if(granted_picture->max_fps)
			parts << tr("%1 fps").arg(granted_picture->max_fps);
		parts << (granted_picture->codec == media::VideoCodec::h264 ? QStringLiteral("H.264")
			: granted_picture->codec == media::VideoCodec::h265 ? QStringLiteral("HEVC") : QStringLiteral("HEVC HDR"));
		add(tr("stream"), parts.join(QStringLiteral(", ")));
		if(granted_picture->bitrate_kbps)
			add(tr("bitrate limit"), tr("%1 Mbps").arg(granted_picture->bitrate_kbps / 1000.0, 0, 'f', 1));
	}
	if(video_decoder && video_decoder->DecodeMs() > 0)
		add(tr("decode"), tr("%1 ms").arg(video_decoder->DecodeMs(), 0, 'f', 1));
	if(const double buffered = AudioBufferedMs(); buffered >= 0)
		add(tr("audio buffer"), tr("%1 ms").arg(buffered, 0, 'f', 0));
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

void StreamSession::SetMicProblem(const QString &problem)
{
	// The same problem again is news too, after another try
	if(mic_problem.isEmpty() && problem.isEmpty())
		return;
	mic_problem = problem;
	emit MicProblemChanged();
}

void StreamSession::CheckMicrophone()
{
	if(!mic_ticket)
		return;
	const auto active = ActiveSession();
	const auto state = active ? active->microphone().state(*mic_ticket) : play::Microphone::ConnectState::rejected;
	if(state == play::Microphone::ConnectState::pending)
		return;
	mic_ticket.reset();
	if(state != play::Microphone::ConnectState::rejected)
		return;
	MuteAgain();
	SetMicProblem(tr("The console didn't accept the microphone."));
}

void StreamSession::MuteAgain()
{
	// Back to how it was before, so that unmuting asks the console again
	mic_connected = false;
	if(!muted)
	{
		muted = true;
		ShowMute();
		audio_in.SetPaused(muted);
		WantPartySound();
		emit MutedChanged();
	}
}

void StreamSession::UpdateWarnings(const play::Statistics &statistics, double loss)
{
	if(!warning_timer.isValid() || warning_timer.elapsed() >= PacketLossWarning::sample_interval_ms)
	{
		warning_timer.start();
		const double before = GetPacketLossWarning();
		packet_loss_warning.Sample(loss * 100, packet_loss_limit);
		if(GetPacketLossWarning() != before)
			emit PacketLossWarningChanged();
	}
	if(!history_timer.isValid() || history_timer.elapsed() >= StreamHistory::interval_ms)
	{
		history_timer.start();
		history.Add({.bitrate_mbps = measured_bitrate,
			.round_trip_ms = statistics.link.round_trip.present ? static_cast<double>(statistics.link.round_trip.smoothed_us) / 1000.0 : 0,
			.loss_percent = loss * 100,
			.decode_ms = video_decoder ? video_decoder->DecodeMs() : 0});
	}
}

// What waits to be heard, in this app's buffer and the system's, or -1 without sound
double StreamSession::AudioBufferedMs()
{
	QMutexLocker locker(&audio_out_ring_mutex);
	if(!audio_out.IsOpen() || !audio_out_sample_size)
		return -1;
	// The console's sound is always 48 kHz
	constexpr double rate = 48000;
	const double bytes = static_cast<double>(audio_out_ring_fill + audio_out.Queued());
	return bytes * 1000.0 / static_cast<double>(audio_out_sample_size) / rate;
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

	UpdateWarnings(statistics, packet_loss);
	CheckMicrophone();
	UpdateConnectionDetails(statistics);

	if(!bitrate_timer.isValid())
		bitrate_timer.start();
	else if(bitrate_timer.elapsed() >= BITRATE_WINDOW_MS)
	{
		// The count starts again when the stream reconnects
		if(statistics.video.bytes < bitrate_bytes)
			bitrate_bytes = 0;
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
					orient_tracker.correct_tilt(tilt_correction);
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
			setsu_real_accel = AccelZero::active({event->motion.accel_x, event->motion.accel_y, event->motion.accel_z}, true);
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
void *NewMacMicRequest(StreamSession *session)
{
	return new QPointer<StreamSession>(session);
}

void MacMicRequestCb(Authorization authorization, void *user)
{
	// The answer to the system's question comes on a thread of its own, and the stream can be long
	// over by then. Only the main thread may look whether it is.
	auto request = static_cast<QPointer<StreamSession> *>(user);
	QMetaObject::invokeMethod(qApp, [request, authorization] {
		const std::unique_ptr<QPointer<StreamSession>> session(request);
		if(*session)
			StreamSessionPrivate::SetMicAuthorization(*session, authorization);
	}, Qt::QueuedConnection);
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
