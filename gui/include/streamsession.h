// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STREAMSESSION_H
#define CHIAKI_STREAMSESSION_H

#include "chiakitypes.h"
#include "hidkeyboard.h"
#include "stickinput.h"
#include "keyboardsticks.h"
#include "packetlosswarning.h"
#include "streamhistory.h"
#include "videodecoder.h"

#include <libchiaking/play.hpp>
#include <libchiaking/users.hpp>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

#if CHIAKI_GUI_ENABLE_SETSU
#include <setsu.h>
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
#include <sdeck.h>
#endif

// Using Q_OS_MACOS instead of __APPLE__ doesn't work for the necessary enums to be included
#ifdef __APPLE__
#include <macMicPermission.h>
#endif

#include "exception.h"
#include "audiodevice.h"
#include "hapticblocks.h"
#include "microphoneclaim.h"
#include "rumbleplayer.h"
#include "streamplayers.h"
#include "sharedsound.h"
#include "sessionlog.h"
#include "controllermanager.h"
#include "dualsensewave.h"
#include "hapticroute.h"
#include "settings.h"

#include <QObject>
#include <QImage>
#include <QMouseEvent>
#include <QMutex>
#include <QTimer>
#include <QQueue>
#include <QElapsedTimer>
#include <QThread>
#include <QWaitCondition>
#include <QAtomicInteger>
#if CHIAKI_GUI_ENABLE_SPEEX
#include <QQueue>
#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>
#endif

class CoreLibrary;
class QKeyEvent;
class Settings;

class ChiakiException: public Exception
{
	public:
		explicit ChiakiException(const QString &msg) : Exception(msg) {};
};

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
typedef struct haptic_packet_t
{
   	int16_t haptic_packet[30];
    uint64_t timestamp;
} haptic_packet_t;

class SdeckHapticsWorker;
#endif

	struct StreamSessionConnectInfo
	{
		using SessionStarter = std::function<libchiaking::Expected<std::shared_ptr<libchiaking::play::Session>, libchiaking::play::StartRefusal>(
			libchiaking::media::MediaSink &, libchiaking::play::SessionEvents &, const libchiaking::play::Preferences &)>;

		Settings *settings;
		CoreLibrary *core = nullptr;
		// Starts the session instead of the console, for tests to run one with nothing to connect to
		SessionStarter starter;
		QMap<Qt::Key, int> key_map;
		QMap<int, int> mouse_map;
		QString hw_decoder;
		AVBufferRef *hw_device_ctx;
		QString audio_out_device;
		QString audio_in_device;
		uint32_t log_level_mask;
		bool log_sanitize = true;
		// Knows the names and keys in the settings
		LogRedactor log_redactor = LogRedactor::Shared();
		QString log_file;
		ChiakiTarget target;
		QString host;
		QString nickname;
		QByteArray regist_key;
		QByteArray morning;
		// Who plays, also after another account was taken into use
		quint64 account = 0;
		QString initial_login_pin;
		ChiakiConnectVideoProfile video_profile;
		// A PS5 streaming HEVC asks for HDR when this is on and the screen can show it
		bool hdr_when_supported = false;
		// The Takion version the console streams with, or 0 for the core's own
		unsigned int takion_version = 0;
		double packet_loss_max;
		unsigned int audio_buffer_size;
		int audio_volume;
		bool fullscreen;
		bool zoom;
		bool stretch;
		bool enable_keyboard;
		bool keyboard_controller_enabled;
		bool reconnect_after_drop = false;
		// Over the internet, which has video settings of its own
		bool remote = false;
		// Whether this app ended a stream of the same console moments ago, so it may still be busy with it
		bool just_left = false;
		// Packet loss in percent from which on the stream warns about it
		double packet_loss_limit = 3;
		// Text the console asks for is typed in this app instead of on the console's own keyboard
		bool console_text_here = false;
		bool audio_3d = false;
		bool drop_touches_unless_clicked = false;
		TapClicks touchpad_tap_clicks = TapClicks::Automatic;
		StickOptions stick_options;
		QMap<QString, ControllerPreferences> controller_preferences;
		QString player_one_controller;
		// By seat, 1 to 3
		QMap<int, QString> player_controllers;
		// Who can join on a PS5
		QList<PlayerAccount> player_accounts;
		int light_bar_color = -1;
		// Keys reach a PS5 as a keyboard's own
		bool keyboard_types = false;
		StickGyroMode stick_gyro_mode = StickGyroMode::Off;
		uint32_t stick_gyro_button = 0;
		uint32_t stick_touch_button = 0;
		bool mouse_touch_enabled;
		bool enable_dualsense;
		bool auto_regist;
		float haptic_override;
		ChiakiDisableAudioVideo audio_video_disabled;
		RumbleHapticsIntensity rumble_haptics_intensity;
		bool buttons_by_pos;
		bool enable_idr_on_fec_failure;
		bool start_mic_unmuted;
		bool port_guessing_enabled;
		int port_guess_count;
		int port_guess_socket_count;
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		bool vertical_sdeck;
		bool enable_steamdeck_haptics;
#endif
#if CHIAKI_GUI_ENABLE_SPEEX
		bool speech_processing_enabled;
		int32_t noise_suppress_level;
		int32_t echo_suppress_level;
#endif
		QString duid;
		uint16_t dpad_touch_increment;
		uint dpad_touch_shortcut1;
		uint dpad_touch_shortcut2;
		uint dpad_touch_shortcut3;
		uint dpad_touch_shortcut4;

	StreamSessionConnectInfo() {}
	StreamSessionConnectInfo(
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
			bool stretch);
};

struct MicBuf
{
	int16_t *buf;
	uint32_t size_bytes;
	uint32_t current_byte;
};

enum class PsnFailure { None, ConsoleUnreachable, NoRoute, Other };

class StreamSession : public QObject, private libchiaking::media::MediaSink, private libchiaking::play::SessionEvents
{
	friend class StreamSessionPrivate;
	friend class StreamSessionTest;

	Q_OBJECT
	Q_PROPERTY(QString host READ GetHost CONSTANT)
	Q_PROPERTY(bool connected READ GetConnected NOTIFY ConnectedChanged)
	Q_PROPERTY(double measuredBitrate READ GetMeasuredBitrate NOTIFY MeasuredBitrateChanged)
	Q_PROPERTY(double averagePacketLoss READ GetAveragePacketLoss NOTIFY AveragePacketLossChanged)
	Q_PROPERTY(bool muted READ GetMuted WRITE SetMuted NOTIFY MutedChanged)
	// "party" or "game" while a party voice chat decides about the microphone, or empty
	Q_PROPERTY(QString voiceChannel READ GetVoiceChannel NOTIFY MutedChanged)
	// What the microphone does again once the voice chat ends: "off", "muted" or "on"
	Q_PROPERTY(QString afterVoice READ GetMutedAfterVoice NOTIFY MutedChanged)
	Q_PROPERTY(bool cantDisplay READ GetCantDisplay NOTIFY CantDisplayChanged)
	Q_PROPERTY(int framesLost READ GetFramesLost NOTIFY FramesLostChanged)
	// What is wrong with the connection right now, or empty
	Q_PROPERTY(QString connectionNotice READ GetConnectionNotice NOTIFY ConnectionNoticeChanged)
	// Why the microphone isn't heard, or empty
	Q_PROPERTY(QString micProblem READ GetMicProblem NOTIFY MicProblemChanged)
	// The packet loss to warn about in percent, or -1
	Q_PROPERTY(double packetLossWarning READ GetPacketLossWarning NOTIFY PacketLossWarningChanged)
	// What the start is doing right now, and how far along it is from 0 to 3
	Q_PROPERTY(QString connectStep READ GetConnectStep NOTIFY ConnectStepChanged)
	Q_PROPERTY(int connectStage READ GetConnectStage NOTIFY ConnectStepChanged)
	// The connection in detail, as {name, value} rows
	Q_PROPERTY(QVariantList connectionDetails READ GetConnectionDetails NOTIFY ConnectionDetailsChanged)
	// The others who play along on this console
	Q_PROPERTY(StreamPlayers *players READ GetPlayers CONSTANT)

	private:
		SessionLog log;
		CoreLibrary *core;
		StreamSessionConnectInfo::SessionStarter starter;
		libchiaking::play::Preferences preferences;
		ChiakiTarget target;
		QString nickname;
		QByteArray regist_key;
		QByteArray morning;
		QString duid;
		quint64 account = 0;
		bool auto_regist;
		std::shared_ptr<libchiaking::consoles::Console> console_to_play;
		libchiaking::platform::StopSource start_stop;
		// Stopped for good: a session that fails from here on is not tried again
		std::atomic<bool> stopped = false;
		QThread *session_thread = nullptr;
		bool quit_reported = false;
		// Says that the session is over, once however it came about
		void ReportQuit(ChiakiQuitReason reason, const QString &reason_str);
		mutable QMutex core_session_mutex;
		std::shared_ptr<libchiaking::play::Session> core_session;
		std::optional<libchiaking::media::AudioDecoder> audio_decoder;
		libchiaking::media::AudioFormat audio_format;
		bool audio_raw_pcm = false;
		std::atomic<bool> audio_ready = false;
		std::optional<libchiaking::media::MicrophoneEncoder> mic_encoder;
		bool connected;
		bool muted;
		bool mic_connected;
#ifdef Q_OS_MACOS
		bool mic_authorization;
#endif
		// Turned on and waiting for the system to allow it, which only macOS asks about
		bool mic_asking = false;
		bool allow_unmute;
		int input_block;
		// What was still held when the menus gave the input back, kept from the console until each is let go
		struct HeldBack
		{
			bool taken = false;
			uint32_t buttons = 0;
			bool l2 = false, r2 = false, left = false, right = false;
		} held_back;
		// When the menus last gave the input back
		uint64_t unblocked_at = 0;
		QString host;
		int audio_volume;
		double measured_bitrate = 0;
		QElapsedTimer bitrate_timer;
		uint64_t bitrate_bytes = 0;
		double average_packet_loss = 0;
		int32_t frames_lost = 0;
		int32_t pending_frames_lost = 0;
		double packet_loss_max = 0;
		QList<double> packet_loss_history;
		QAtomicInteger<quint64> decoder_flush_generation{0};
		// Another player has the controls of the Steam Deck itself
		std::atomic<bool> handheld_seated = false;
		bool cant_display = false;
		void RecountHandheldHaptics();
		// The Steam Deck's own haptics are used, which needs the DualSense features on
		bool sdeck_haptics = false;
		int haptics_handheld;
		float rumble_multiplier;
		int ps5_rumble_intensity;
		int ps5_trigger_intensity;
		uint8_t led_color[3];
		uint8_t player_index;
		QHash<int, Controller *> controllers;
		// The controller taking Bluetooth haptics, or -1; the frames arrive on another thread
		int waveform_controller = -1;
		std::atomic<bool> waveform_on = false;
		QMutex waveform_mutex;
		DualSenseWave waveform;
		std::optional<DualSenseWave::Report> waveform_outgoing;
		uint64_t waveform_taken_ms = 0;
		QTimer *waveform_timer = nullptr;
		// Console rumble (PS4 titles) plays with waveform mode off, since the patch keeps the motors still in it
		bool waveform_paused = false;
		std::atomic<bool> waveform_pumping = false;
#if CHIAKI_GUI_ENABLE_SETSU
		Setsu *setsu;
		QMap<QPair<QString, SetsuTrackingId>, uint8_t> setsu_ids;
		ChiakiControllerState setsu_state;
		SetsuDevice *setsu_motion_device;
		libchiaking::controllers::OrientationTracker orient_tracker;
		libchiaking::controllers::AccelZero setsu_accel_zero, setsu_real_accel;
		bool orient_dirty;
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		SDeck *sdeck;
		QMutex sdeck_mutex;
		QThread *sdeck_haptics_thread = nullptr;
		SdeckHapticsWorker *sdeck_haptics_worker = nullptr;
		HapticBlocks sdeck_haptic_blocks;
		ChiakiControllerState sdeck_state;
		bool enable_steamdeck_haptics;
		libchiaking::controllers::OrientationTracker sdeck_orient_tracker;
		libchiaking::controllers::AccelZero sdeck_accel_zero, sdeck_real_accel;
		bool sdeck_orient_dirty;
		bool vertical_sdeck;
#endif
		RumblePlayer *rumble_player = nullptr;
		float PS_TOUCHPAD_MAX_X, PS_TOUCHPAD_MAX_Y;
		ChiakiControllerState keyboard_state;
		KeyboardSticks keyboard_sticks;
		// The core is ending the session by itself, so Stop has nothing left to ask for
		bool leaving = false;
		QString mic_problem;
		MicrophoneClaim microphone_claim;
		// The user's own mute in the party, for the lamp
		bool party_muted = false;
		// The first audio has asked for the microphone
		bool mic_started = false;
		std::shared_ptr<SharedSound> shared_sound;
		std::optional<libchiaking::play::Microphone::ConnectTicket> mic_ticket;
		PacketLossWarning packet_loss_warning;
		double packet_loss_limit = 3;
		QElapsedTimer warning_timer;
		StreamHistory history;
		// Whether the console wants motion corrected by gravity
		bool tilt_correction = true;
		QElapsedTimer history_timer;
		std::optional<libchiaking::media::GrantedPicture> granted_picture;
		QString connect_step;
		int connect_stage = 0;
		QString failure_text;
		bool was_connected = false;
		ChiakiControllerState touch_state;
		QMap<int, uint8_t> touch_tracker;
		int8_t mouse_touch_id;
		ChiakiControllerState dpad_touch_state;
		uint16_t dpad_touch_increment;
		bool keyboard_types = false;
		HidKeyboard typed_keys;
		bool audio_3d = false;
		// The controllers' touches reach the console only while the touchpad is clicked
		std::atomic<bool> drop_touches_unless_clicked{false};
		TapClicks touchpad_tap_clicks = TapClicks::Automatic;
		// The first finger on the screen, while it may still be a tap or a long press, as in the macOS app
		struct ScreenTap
		{
			enum class Phase { Pending, Dragging, Holding };
			int finger = -1;
			QPointF origin;
			Phase phase = Phase::Pending;
		} screen_tap;
		static constexpr int tap_hold_ms = 400;
		static constexpr int tap_pulse_ms = 200;
		static constexpr qreal tap_slop = 48;
		QTimer *tap_hold_timer = nullptr, *tap_pulse_timer = nullptr;
		// A tap's finger stays down while its click lasts
		int tap_pulse_touch = -1;
		bool ScreenTapsClick();
		void EndTapPulse();
		void UpdateScreenClick();
		QMap<QString, ControllerPreferences> controller_preferences;
		QString player_one_controller;
		QMap<int, ControllerTuning> tunings;
		// Player one's controllers; those of the others are with the players
		QSet<int> playing;
		// Connected the last time someone looked who plays
		QSet<int> seen_controllers;
		QSet<int> seated_dualsenses;
		StreamPlayers *players = nullptr;
		// Came to player one with something held that isn't for the game, until it's let go of
		QSet<int> held_controllers;
		// The players' own buttons, by seat from 0 for player one
		QMap<int, ControllerInputs> player_buttons;
		void LoadPlayerButtons(const Settings *settings);
		uint32_t late_buttons = 0;
		QTimer *late_timer = nullptr;
		int keyboard_seat = 0;
		// What the keyboard, the mouse and the touchscreen hold of the controller
		ChiakiControllerState KeyboardState() const;
		// Read where the console's haptics arrive
		std::atomic<float> haptic_gain = 1;
		StickOptions stick_options;
		int light_bar_color = -1;
		QString connection_notice;
		QVariantList connection_details;
		QElapsedTimer details_timer;
		StickGyroMode stick_gyro_mode = StickGyroMode::Off;
		uint32_t stick_gyro_button = 0;
		uint32_t stick_touch_button = 0;
		QHash<int, StickInput> stick_inputs;
		QTimer *stick_timer = nullptr;
		QTimer *retry_timer = nullptr;
		float trigger_override;
		float haptic_override;
		bool keyboard_controller_enabled;
		bool mouse_touch_enabled;
		bool dpad_regular;
		bool dpad_regular_touch_switched;
		uint dpad_touch_shortcut1;
		uint dpad_touch_shortcut2;
		uint dpad_touch_shortcut3;
		uint dpad_touch_shortcut4;
		int8_t dpad_touch_id;
		QPair<uint16_t, uint16_t> dpad_touch_value;
		QTimer *dpad_touch_timer, *dpad_touch_stop_timer;
		RumbleHapticsIntensity rumble_haptics_intensity;
		bool start_mic_unmuted;

		std::unique_ptr<VideoDecoder> video_decoder;

		QString audio_out_device_name;
		QString audio_in_device_name;
		AudioDevice audio_out;
		AudioDevice::Options audio_out_options;
		AudioDevice audio_in;
		AudioDevice::Options audio_in_options;
		size_t audio_out_sample_size;
		QMutex audio_out_ring_mutex;
		QByteArray audio_out_ring_buf;
		size_t audio_out_ring_read_pos = 0;
		size_t audio_out_ring_write_pos = 0;
		size_t audio_out_ring_fill = 0;
		bool audio_out_overflow_logged = false;
		QMutex audio_out_drain_mutex;
		QWaitCondition audio_out_drain_wait;
		QThread *audio_out_drain_thread = nullptr;
		bool audio_out_drain_thread_running = false;
		bool audio_out_drain_requested = false;
		unsigned int audio_buffer_size;
#if CHIAKI_GUI_ENABLE_SPEEX
		SpeexEchoState *echo_state = nullptr;
		int echo_tail_ms = 0;
		SpeexPreprocessState *preprocess_state;
		bool speech_processing_enabled;
		QMutex echo_to_cancel_mutex;
		QQueue<QByteArray> echo_to_cancel;
#endif
		AudioDevice haptics_output;
		// DualSense features are on, so the haptics of one over USB may play
		bool haptics_wanted = false;
		QString haptics_name;
		// A connected controller restarts the retries; older ones stop
		quint64 haptics_retry_generation = 0;
		size_t haptics_retry_attempt = 0;
		MicBuf mic_buf;
		QMutex mic_ring_mutex;
		QByteArray mic_ring_buf;
		size_t mic_ring_read_pos = 0;
		size_t mic_ring_write_pos = 0;
		size_t mic_ring_fill = 0;
		bool mic_ring_drain_queued = false;
		bool mic_ring_overflow_logged = false;
		QAtomicInteger<bool> mic_active = true;
		QMap<Qt::Key, int> key_map;
		// Mouse button index to the controller button it presses
		QMap<int, int> mouse_map;
		// How many keys and mouse buttons hold each button, which is let go of with the last
		QHash<int, int> mapped_held;
		QElapsedTimer connect_timer;

		void StartAudioOutDrainThread();
		void StopAudioOutDrainThread();
		// Lets go of the sound's device for a moment and takes it again, so the haptics can open it first
		void ReleaseAudioOut();
		void ReopenAudioOut();
		void AudioOutDrainThreadMain();
		void QueueAudioOutData(const QByteArray &audio_data);
		void DrainAudioOutRingBuffer();
		void PushAudioFrame(const int16_t *buf, size_t samples_count);
		void PushHapticsFrame(const uint8_t *buf, size_t buf_size);
		void CantDisplayMessage(bool cant_display);
		void SendControllerState(const ChiakiControllerState &state);
		// Every controller's input in one, with what their right sticks stand in for
		ChiakiControllerState ControllersState();
		void ApplyLightBar(Controller *controller);
		// Each controller's settings and whether it plays, once the connected ones are known
		void UpdateTunings();
		QList<int> OpenControllers();
		// with_deck: the Steam Deck's own sensors play along with it
		StickInput::Config StickConfig(Controller *controller, bool with_deck) const;
		void UpdatePlaying();
		// A controller that isn't another player's anymore
		void TakeBack(int controller_id);
		// The game still gets what was pressed, as a short press
		void PressLate(int controller_id, uint32_t buttons);
		// For the controller that plays the console's haptics itself
		void UpdateHapticGain();
		bool DualSensePlays() const;
		// Every connected DualSense, to tell where the haptics go
		QList<HapticRoute::Pad> HapticPads() const;
		bool Plays(int controller_id) const { return playing.contains(controller_id); }
		void SendTypedKeys();
		// What the keyboard and the mouse hold of the controller
		void ForgetKeys();
		void HoldBackForMenus(ChiakiControllerState &state);
		void SetConnectionNotice(const QString &notice);
		void SetMicProblem(const QString &problem);
		// Once the console has answered whether it takes the microphone
		void CheckMicrophone();
		// After losing the microphone
		void MuteAgain();
		MicrophoneChoice MicrophoneNow() const;
		void SwitchMicrophone(bool on);
		void WantPartySound();
		void ShowMute(Controller *controller) const;
		void ShowMute() const;
#if CHIAKI_GUI_ENABLE_SPEEX
		void FitEchoState();
#endif
		void ShareSound(const QByteArray &frame, size_t samples_count);
		// A device chosen in the settings can leave during the stream and come back
		void AudioDeviceRemoved(SDL_AudioDeviceID device);
		void ReturnToChosenAudioOut();
		void ReturnToChosenMic();
		void ReopenMic();
		void UpdateWarnings(const libchiaking::play::Statistics &statistics, double loss);
		double AudioBufferedMs();
		void SetConnectStep(const QString &step, int stage);
		void UpdateConnectionDetails(const libchiaking::play::Statistics &statistics);
		void TypeKey(QKeyEvent *event);
		void SendMicFrame(const int16_t *pcm);
		bool ConfigureAudio(const libchiaking::media::AudioFormat &format, bool raw_pcm);
		void UpdateStatistics();
		void SessionEnded(ChiakiQuitReason reason, const QString &reason_str, PsnFailure psn_failure, bool can_retry);

		void RunSession(libchiaking::platform::StopToken stop);
		auto StartOnCore(const libchiaking::platform::StopToken &stop)
			-> libchiaking::Expected<std::shared_ptr<libchiaking::play::Session>, libchiaking::play::StartRefusal>;
		std::shared_ptr<libchiaking::consoles::Console> PairOverInternet(const libchiaking::platform::StopToken &stop, libchiaking::users::PsUser &user);
		std::shared_ptr<libchiaking::play::Session> ActiveSession() const;

		// What the core calls, on the session's own threads. None of these may wait for the main
		// thread: it waits for the session when it stops one.
		void on_stream_description(const libchiaking::media::StreamDescription &description) override;
		libchiaking::media::VideoResult on_video(const libchiaking::media::VideoUnit &unit) override;
		void on_video_gap() override;
		libchiaking::media::AudioResult on_audio(const libchiaking::media::AudioUnit &unit) override;
		void on_feedback(const libchiaking::controllers::ControllerFeedback &feedback) override;
		void on_state(libchiaking::play::SessionState state) override;
		void on_ended(const libchiaking::play::Outcome &outcome) override;
		void on_connect_progress(const libchiaking::play::ConnectProgress &progress) override;
		void on_login_pin_needed(bool previous_was_wrong) override;
		void on_picture_blocked(bool blocked) override;
		void on_connection_waiting(bool waiting) override;
		void on_keyboard_opened(std::string_view text) override;
		void on_keyboard_text(std::string_view text) override;
		void on_keyboard_closed() override;
		void on_seat_passcode_needed(libchiaking::controllers::SeatNumber seat, bool retry) override;
		void on_seat_joined(libchiaking::controllers::SeatNumber seat, libchiaking::controllers::SeatLight light) override;
		void on_seat_left(libchiaking::controllers::SeatNumber seat) override;
		void on_seat_refused(const libchiaking::play::SeatRefusal &refusal) override;
#ifdef Q_OS_MACOS
		void SetMicAuthorization(Authorization authorization);
#endif
#if CHIAKI_GUI_ENABLE_SETSU
		void HandleSetsuEvent(SetsuEvent *event);
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		void HandleSDeckEvent(SDeckEvent *event);
#endif
		// Nothing may vibrate once the session is over, however long the rest of it takes to end
		void StopVibration();
		void AdjustAdaptiveTriggerPacket(uint8_t *buf, uint8_t type);
		void WaitHaptics();
		void RetryHaptics(quint64 generation);
		// DualSense haptics over Bluetooth, when SDL has the waveform patch and no USB haptics audio is open
		void StartWaveform(int controller_id);
		void StopWaveform();
		void PumpWaveform();
		// Tries waveform mode on each connected DualSense until one takes it, when none has it yet
		void TryWaveform();

	private slots:
		void InitAudio(unsigned int channels, unsigned int rate);
		void InitMic(unsigned int channels, unsigned int rate);
		void InitHaptics();
		void DisconnectHaptics();
		void ConnectHaptics();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		void ConnectSdeckHaptics();
		void StopSdeckHaptics();
#endif
		QList<RumblePlayer::Target> RumbleTargets();
		// The motors and the Bluetooth haptics can't play at once, so one steps aside for the other
		void PauseWaveform(int controller_id);
		void ResumeWaveform(int controller_id);

	public:
		explicit StreamSession(const StreamSessionConnectInfo &connect_info, QObject *parent = nullptr);
		~StreamSession();

		bool IsConnected()	{ return connected; }
		bool IsConnecting()	{ return connect_timer.isValid(); }

		void Start();
		void Stop();
		// Ends the session with the console going into rest mode
		void GoToBed();
		// The same before this computer sleeps, without what would keep it waiting
		void StopForSleep(bool rest_console);
	Q_INVOKABLE bool RequestIDR();
		void ToggleMute();
		// Follows a party voice chat on this computer, which has the microphone while it runs, or nothing
		void SetVoiceChannel(std::optional<VoiceChannel> channel, bool party_muted = false, AfterVoice after = AfterVoice::Restore);
		// What plays beside the stream, for the echo cancelling of both microphones
		void SetSharedSound(std::shared_ptr<SharedSound> sound) { shared_sound = std::move(sound); }
		QString GetVoiceChannel() const;
		QString GetMutedAfterVoice() const;
		void SetLoginPIN(const QString &pin);
		// Whether it is a login PIN at all, which only that sends
		static bool IsLoginPin(const QString &pin);
		// Whether a handheld's own rumble plays: above 0 while a handheld is there and no other controller.
		// Each controller is {handheld, Steam's virtual pad unmasked}; a native Steam Deck counts once by itself.
		struct HandheldCount { bool handheld = false; bool steam_virtual = false; };
		static int HandheldHaptics(bool native_steam_deck, const QList<HandheldCount> &controllers);
		void GoHome();
		QString GetHost() { return host; }
		bool GetConnected() { return connected; }
		QString GetConnectionNotice() const { return connection_notice; }
		QVariantList GetConnectionDetails() const { return connection_details; }
		QString GetMicProblem() const { return mic_problem; }
		double GetPacketLossWarning() const { return packet_loss_warning.Percent().value_or(-1); }
		// The last minute for the graphs of the detailed statistics
		const StreamHistory &GetHistory() const { return history; }
		QString GetConnectStep() const { return connect_step; }
		int GetConnectStage() const { return connect_stage; }
		// Why the session couldn't start or ended early, and what to try; empty when nothing went wrong
		QString GetFailureText() const { return failure_text; }
		// Whether it ever got as far as playing
		bool WasConnected() const { return was_connected; }
		double GetMeasuredBitrate()	{ return measured_bitrate; }
		double GetAveragePacketLoss()	{ return average_packet_loss; }
		quint64 DecoderFlushGeneration() const { return decoder_flush_generation.loadRelaxed(); }
		int GetFramesLost()		{ return frames_lost; }
		bool GetMuted()	{ return muted; }
		void SetMuted(bool enable)	{ if (enable != muted) ToggleMute(); }
		void SetAudioVolume(int volume) { audio_volume = volume; }
		bool GetCantDisplay()	{ return cant_display; }

		ChiakiLog *GetChiakiLog()				{ return log.GetChiakiLog(); }
		QList<Controller *> GetControllers()	{ return controllers.values(); }
		StreamPlayers *GetPlayers()				{ return players; }
		// What was set for each controller, which can change during a stream
		void SetControllerPreferences(const QMap<QString, ControllerPreferences> &preferences);
		VideoDecoder *GetVideoDecoder()	{ return video_decoder.get(); }
		// False once the session has ended, when a decoded frame should no longer be shown
		bool VideoPresented();
		void HandleKeyboardEvent(QKeyEvent *event);
		// Presses or lets go of a button as a key or a mouse button chosen for it does
		void PressMapped(int button, bool press);
		// Whether a mouse button presses a controller button instead of touching the touchpad
		bool PressesWithMouse(Qt::MouseButton button) const { return mouse_map.contains(Settings::MouseButtonIndex(button)); }
		// Lets go of every typed key, as when the window stops getting them
		void ReleaseTypedKeys();
		// The same for the keys that stand in for a controller
		void ReleaseKeys();
		// Answers the console's on-screen keyboard
		Q_INVOKABLE void setConsoleKeyboardText(const QString &text);
		// A PS5 mixes its sound for headphones when asked to
		Q_INVOKABLE void setAudio3d(bool enabled);
		// At once, also for fingers already on the touchpad
		void SetDropTouchesUnlessClicked(bool enabled);
		void SetTouchpadTapClicks(TapClicks mode) { touchpad_tap_clicks = mode; }
		Q_INVOKABLE void finishConsoleKeyboard(const QString &text, bool accept);
		void HandleTouchEvent(QTouchEvent *event, qreal width, qreal height);
		// Lets go of every finger on the screen, as when the system takes the touch away
		void ReleaseTouches();
		void HandleDpadTouchEvent(ChiakiControllerState *state, bool placeholder = false);
		void HandleMouseReleaseEvent(QMouseEvent *event);
		void HandleMousePressEvent(QMouseEvent *event);
		void HandleMouseMoveEvent(QMouseEvent *event, qreal width, qreal height);
#if CHIAKI_GUI_ENABLE_SPEEX
		bool ProcessMicFrame(int16_t *echo_buf);
#endif
		void QueueMicData(const uint8_t *micdata, size_t micdata_size);
		void DrainMicRingBuffer();
		void ReadMic(const QByteArray &micdata);

		void BlockInput(bool block);

	signals:
		void FfmpegFrameAvailable();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		void SdeckHapticPushed(haptic_packet_t packetl, haptic_packet_t packetr);
#endif
		void DualSenseIntensityChanged(uint8_t intensity);
		void SessionQuit(ChiakiQuitReason reason, const QString &reason_str);
		// The console was asked to go into rest mode and stays on
		void RestRefused();
		void LoginPINRequested(bool incorrect);
		void consoleKeyboardOpened(const QString &text);
		void consoleKeyboardTextChanged(const QString &text);
		void consoleKeyboardClosed();
		void ConnectionNoticeChanged();
		void ConnectionDetailsChanged();
		void ConnectStepChanged();
		void MicProblemChanged();
		void PacketLossWarningChanged();
		void DataHolepunchProgress(bool finished);
		void AutoRegistSucceeded(const HostMAC &mac, const QString &nickname);
		void ConsoleLinking();
		void PsnConnectFailed(PsnFailure failure);
		void NicknameReceived(QString nickname);
		void ConnectedChanged();
		void MeasuredBitrateChanged();
		void AveragePacketLossChanged();
		void FramesLostChanged();
		void MutedChanged();
		// The mute button was pressed while the party has the microphone
		void PartyMutePressed();
		void CantDisplayChanged(bool cant_display);
		void FecFailure();

	private slots:
		void UpdateGamepads();
		void DpadSendFeedbackState();
		void SendFeedbackState();
};

Q_DECLARE_METATYPE(ChiakiQuitReason)
Q_DECLARE_METATYPE(PsnFailure)
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
Q_DECLARE_METATYPE(haptic_packet_t)
#endif

#ifdef Q_OS_MACOS
// What to hand to macMicPermission with MacMicRequestCb, which gives it back. The session may be
// deleted before the answer comes.
void *NewMacMicRequest(StreamSession *session);
void MacMicRequestCb(Authorization authorization, void *user);
#endif

#endif // CHIAKI_STREAMSESSION_H
