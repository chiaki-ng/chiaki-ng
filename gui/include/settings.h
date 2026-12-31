// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SETTINGS_H
#define CHIAKI_SETTINGS_H

#include "chiakitypes.h"
#include "stickinput.h"
#include "controllerpreferences.h"

#include "host.h"
#include "savedaccounts.h"

#include <QSettings>

#include <functional>
#include <memory>
#include <optional>
#include <QList>
#include <QMap>
#include <QRect>

class QLockFile;

enum class ControllerButtonExt
{
	// must not overlap with ChiakiControllerButton and ChiakiControllerAnalogButton
	ANALOG_STICK_LEFT_X_UP = (1 << 18),
	ANALOG_STICK_LEFT_X_DOWN = (1 << 19),
	ANALOG_STICK_LEFT_Y_UP = (1 << 20),
	ANALOG_STICK_LEFT_Y_DOWN = (1 << 21),
	ANALOG_STICK_RIGHT_X_UP = (1 << 22),
	ANALOG_STICK_RIGHT_X_DOWN = (1 << 23),
	ANALOG_STICK_RIGHT_Y_UP = (1 << 24),
	ANALOG_STICK_RIGHT_Y_DOWN = (1 << 25),
	ANALOG_STICK_LEFT_X = (1 << 26),
	ANALOG_STICK_LEFT_Y = (1 << 27),
	ANALOG_STICK_RIGHT_X = (1 << 28),
	ANALOG_STICK_RIGHT_Y = (1 << 29),
	MISC1 = (1 << 30),
};

enum class RumbleHapticsIntensity
{
	Off,
	VeryWeak,
	Weak,
	Normal,
	Strong,
	VeryStrong
};

enum class DisconnectAction
{
	AlwaysNothing,
	AlwaysSleep,
	Ask
};

enum class SuspendAction
{
	Nothing,
	Sleep,
};

enum class PlaceboPreset {
	Fast,
	Default,
	HighQuality,
	HighQualitySpatial,
	HighQualityAdvancedSpatial,
	Custom
};

enum class RenderBackend {
	Vulkan,
	OpenGL
};

enum class WindowType {
	SelectedResolution,
	CustomResolution,
	AdjustableResolution,
	Fullscreen,
	Zoom,
	Stretch
};

enum class PlaceboUpscaler {
	None,
	Nearest,
	Bilinear,
	Oversample,
	Bicubic,
	Gaussian,
	CatmullRom,
	Lanczos,
	EwaLanczos,
	EwaLanczosSharp,
	EwaLanczos4Sharpest,
	FSR,
	FSRCNNX8,
	FSRCNNX16
};

enum class PlaceboDownscaler {
	None,
	Box,
	Hermite,
	Bilinear,
	Bicubic,
	Gaussian,
	CatmullRom,
	Mitchell,
	Lanczos
};

enum class PlaceboFrameMixer {
	None,
	Oversample,
	Hermite,
	Linear,
	Cubic
};

enum class PlaceboDeinterlacePreset {
	Default,
};

enum class PlaceboDeinterlaceAlgorithm {
	Weave,
	Bob,
	Yadif,
	Bwdif,
};

enum class PlaceboDebandPreset {
	None,
	Default
};

enum class PlaceboSigmoidPreset {
	None,
	Default
};

enum class PlaceboColorAdjustmentPreset {
	None,
	Neutral
};

enum class PlaceboPeakDetectionPreset {
	None,
	Default,
	HighQuality
};

enum class PlaceboColorMappingPreset {
	None,
	Default,
	HighQuality
};

enum class PlaceboGamutMappingFunction {
	Clip,
	Perceptual,
	SoftClip,
	Relative,
	Saturation,
	Absolute,
	Desaturate,
	Darken,
	Highlight,
	Linear
};

enum class PlaceboToneMappingFunction {
	Clip,
	Spline,
	St209440,
	St209410,
	Bt2390,
	Bt2446a,
	Reinhard,
	Mobius,
	Hable,
	Gamma,
	Linear,
	LinearLight
};

enum class PlaceboToneMappingMetadata {
	Any,
	None,
	Hdr10,
	Hdr10Plus,
	CieY
};

// Whether taps on the touch screen click the touchpad, as in the macOS app
enum class TapClicks
{
	// Only while player one's controller can't click the touchpad itself, so a resting finger doesn't click by mistake
	Automatic = 0,
	Always = 1,
	// The screen only touches
	Off = 2
};

class Settings : public QObject
{
	Q_OBJECT

	private:
		QSettings settings;
		QSettings default_settings;
		QSettings placebo_settings;
		QString time_format;
		QMap<HostMAC, HiddenHost> hidden_hosts;

		// Set once the settings are up to date
		std::optional<SavedAccounts> accounts;
		SavedPairings pairings;
		QMap<QString, RegisteredHost> nickname_registered_hosts;
		QMap<QString, QString> controller_mappings;
		QList<QString> profiles;
		size_t ps4s_registered;
		QMap<int, ManualHost> manual_hosts;
		int manual_hosts_id_next;
		QMap<quint64, QString> home_users;

		void LoadHomeUsers(QSettings *qsettings = nullptr);
		void SaveHomeUsers(QSettings *qsettings = nullptr);

		void LoadRegisteredHosts(QSettings *qsettings = nullptr);
		void SaveRegisteredHosts(QSettings *qsettings = nullptr);
		// Whether the account in use has this pairing, or nobody who is signed in here
		bool IsShown(const RegisteredHost &host) const;
		void IndexNicknames();
		// adds when several accounts may be held afterwards
		void ChangeAccounts(const std::function<void()> &change, bool adds = false);
		// While one of these lives, no other copy of the app changes accounts and pairings, and what another one
		// changed before is read
		class Change
		{
			public:
				explicit Change(Settings &settings);
				~Change();

			private:
				Settings &settings;
		};
		std::unique_ptr<QLockFile> change_lock;
		int changes = 0;
		quint64 told_account = 0;
		QList<SavedAccount> told_accounts;
		SavedAccount told_sign_in;
		void ReadPairings();
		void ForgetConsole(const HostMAC &mac);
		// Says what is another than at the last time, whoever changed it
		void TellOfAccounts(bool anyway = false);

		void LoadHiddenHosts(QSettings *qsettings = nullptr);
		void SaveHiddenHosts(QSettings *qsettings = nullptr);

		void LoadManualHosts(QSettings *qsettings = nullptr);
		void SaveManualHosts(QSettings *qsettings = nullptr);

		void LoadControllerMappings(QSettings *qsettings = nullptr);
		void SaveControllerMappings(QSettings *qsettings = nullptr);

		void LoadProfiles();
		void SaveProfiles();

	public:
		explicit Settings(const QString &conf, QObject *parent = nullptr);
		~Settings() override;

		// False when the file couldn't be written
		bool ExportSettings(QString filepath);
		// False, with everything left as it was, when the file can't be read or isn't an export
		bool ImportSettings(QString filepath);

		void ExportPlaceboSettings(QString filepath);
		void ImportPlaceboSettings(QString filepath);

		QMap<QString, QString> GetPlaceboValues();

		ChiakiDisableAudioVideo GetAudioVideoDisabled() const       { return static_cast<ChiakiDisableAudioVideo>(settings.value("settings/audio_video_disabled", 0).toInt()); }
		void SetAudioVideoDisabled(ChiakiDisableAudioVideo disabled) { settings.setValue("settings/audio_video_disabled", disabled); }

		bool GetDiscoveryEnabled() const		{ return settings.value("settings/auto_discovery", true).toBool(); }
		void SetDiscoveryEnabled(bool enabled)	{ settings.setValue("settings/auto_discovery", enabled); }

		QRect GetGeometry() const;
		void SetGeometry(QRect geometry);

		QRect GetStreamGeometry() const;
		void SetStreamGeometry(QRect geometry);

		bool GetRemotePlayAsk() const           { return settings.value("settings/remote_play_ask", true).toBool(); }
		void SetRemotePlayAsk(bool asked)       { settings.setValue("settings/remote_play_ask", asked); }

		bool GetAddSteamShortcutAsk() const           { return settings.value("settings/add_steam_shortcut_ask", true).toBool(); }
		void SetAddSteamShortcutAsk(bool asked)       { settings.setValue("settings/add_steam_shortcut_ask", asked); }

		// Empty for the system's language
		QString GetLanguage() const { return settings.value("settings/language").toString(); }
		void SetLanguage(const QString &language) { settings.setValue("settings/language", language); }
		bool GetLogVerbose() const 				{ return settings.value("settings/log_verbose", false).toBool(); }
		void SetLogVerbose(bool enabled)		{ settings.setValue("settings/log_verbose", enabled); }
		bool GetLogSanitize() const            { return settings.value("settings/log_sanitize", true).toBool(); }
		void SetLogSanitize(bool enabled)      { settings.setValue("settings/log_sanitize", enabled); }
		bool GetVSyncEnabled() const           { return settings.value("settings/vsync", false).toBool(); }
		void SetVSyncEnabled(bool enabled)     { settings.setValue("settings/vsync", enabled); }
		// Holding each frame to an even pace costs up to a frame of delay, so off as in Moonlight
		bool GetFramePacing() const            { return settings.value("settings/frame_pacing", false).toBool(); }
		void SetFramePacing(bool enabled)      { settings.setValue("settings/frame_pacing", enabled); }
		// Whether checking for updates counts betas; on for someone running one
		bool GetUpdateBetas() const            { return settings.value("settings/update_betas", QStringLiteral(CHIAKI_VERSION).contains('-')).toBool(); }
		void SetUpdateBetas(bool enabled)      { settings.setValue("settings/update_betas", enabled); }
		uint32_t GetLogLevelMask();

		bool GetHideCursor() const				{ return settings.value("settings/hide_cursor", true).toBool(); }
		void SetHideCursor(bool enabled)		{ settings.setValue("settings/hide_cursor", enabled); }

		RumbleHapticsIntensity GetRumbleHapticsIntensity() const;
		void SetRumbleHapticsIntensity(RumbleHapticsIntensity intensity);

		bool GetReconnectAfterDrop() const { return settings.value("settings/reconnect_after_drop", true).toBool(); }
		void SetReconnectAfterDrop(bool enabled) { settings.setValue("settings/reconnect_after_drop", enabled); }
		bool GetDetailedStreamStats() const { return settings.value("settings/detailed_stream_stats", false).toBool(); }
		void SetDetailedStreamStats(bool enabled) { settings.setValue("settings/detailed_stream_stats", enabled); }
		bool GetAudio3d() const { return settings.value("settings/audio_3d", false).toBool(); }
		void SetAudio3d(bool value) { settings.setValue("settings/audio_3d", value); }

		// For games that take any touch on the touchpad as a click
		// Whether taps on the touch screen click the touchpad
		TapClicks GetTouchpadTapClicks() const
		{
			const int mode = settings.value("settings/touchpad_tap_clicks", static_cast<int>(TapClicks::Automatic)).toInt();
			return mode >= static_cast<int>(TapClicks::Automatic) && mode <= static_cast<int>(TapClicks::Off) ? static_cast<TapClicks>(mode) : TapClicks::Automatic;
		}
		void SetTouchpadTapClicks(TapClicks mode) { settings.setValue("settings/touchpad_tap_clicks", static_cast<int>(mode)); }
		bool GetDropTouchesUnlessClicked() const { return settings.value("settings/drop_touches_unless_clicked", false).toBool(); }
		void SetDropTouchesUnlessClicked(bool value) { settings.setValue("settings/drop_touches_unless_clicked", value); }
		// Whether the stream has offered that for a game known to need it, which it does once
		bool GetTouchpadClickOnlyOffered() const { return settings.value("settings/touchpad_click_only_offered", false).toBool(); }
		void SetTouchpadClickOnlyOffered(bool value) { settings.setValue("settings/touchpad_click_only_offered", value); }
		// How much of a stick's way is ignored around its centre, in percent
		QVariantMap GetControllerPreferences(const QString &vidpid) const { return ControllerPreferences::LoadMap(settings, vidpid); }
		QMap<QString, ControllerPreferences> GetAllControllerPreferences() const { return ControllerPreferences::LoadAll(settings); }
		void SetControllerPreference(const QString &vidpid, const QString &key, const QVariant &value) { ControllerPreferences::Save(settings, vidpid, key, value); }
		void ClearControllerPreferences(const QString &vidpid) { ControllerPreferences::Clear(settings, vidpid); }
		// The only controller that plays while it is connected, as vid:pid, or empty for all of them
		QString GetPlayerOneController() const { return settings.value("settings/player_one_controller").toString(); }
		void SetPlayerOneController(const QString &vidpid) { settings.setValue("settings/player_one_controller", vidpid); }
		// What the players who join chose, by seat from 1 to 3
		QMap<int, QString> GetPlayerControllers() const;
		void SetPlayerController(int seat, const QString &vidpid);
		// A player's own buttons, by seat from 0 for player one to 3, as PlayerButtons saves them; empty for the
		// controller's own
		QString GetPlayerButtons(int seat) const;
		void SetPlayerButtons(int seat, const QString &saved);
		int GetStickDeadZone() const { return settings.value("settings/stick_dead_zone", 0).toInt(); }
		void SetStickDeadZone(int value) { settings.setValue("settings/stick_dead_zone", value); }
		bool GetInvertRightStick() const { return settings.value("settings/invert_right_stick", false).toBool(); }
		void SetInvertRightStick(bool value) { settings.setValue("settings/invert_right_stick", value); }
		bool GetSwapSticks() const { return settings.value("settings/swap_sticks", false).toBool(); }
		void SetSwapSticks(bool value) { settings.setValue("settings/swap_sticks", value); }
		// 0xRRGGBB, or -1 to follow the game
		int GetLightBarColor() const { return settings.value("settings/light_bar_color", -1).toInt(); }
		void SetLightBarColor(int value) { settings.setValue("settings/light_bar_color", value); }
		bool GetShowStreamStats() const            { return settings.value("settings/show_stream_stats", false).toBool(); }
		void SetShowStreamStats(bool enabled)      { settings.setValue("settings/show_stream_stats", enabled); }

		bool GetStreamerMode() const		{ return settings.value("settings/streamer_mode", false).toBool(); }
		// The edge of the window the library's rail is on: left, as in the macOS app, or right
		QString GetRailEdge() const		{ return settings.value("settings/rail_edge").toString() == "right" ? "right" : "left"; }
		void SetRailEdge(const QString &edge)	{ settings.setValue("settings/rail_edge", edge == "right" ? "right" : "left"); }
		void SetStreamerMode(bool enabled)	{ settings.setValue("settings/streamer_mode", enabled); }

		bool GetButtonsByPosition() const 		{ return settings.value("settings/buttons_by_pos", false).toBool(); }
		void SetButtonsByPosition(bool enabled) { settings.setValue("settings/buttons_by_pos", enabled); }

		bool GetAllowJoystickBackgroundEvents() const { return settings.value("settings/allow_joystick_background_events", true).toBool(); }
		void SetAllowJoystickBackgroundEvents(bool enabled) { settings.setValue("settings/allow_joystick_background_events", enabled); }

		bool GetStartMicUnmuted() const          { return settings.value("settings/start_mic_unmuted", false).toBool(); }
		void SetStartMicUnmuted(bool unmuted) { return settings.setValue("settings/start_mic_unmuted", unmuted); }

		// In party voice chat, so that its members can't see this computer's address. Hidden as well when the
		// settings can't be read, as whoever chose it counts on it
		bool GetPartyVoiceHidesAddress() const { return settings.status() != QSettings::NoError || settings.value("settings/party_voice_hides_address", false).toBool(); }
		void SetPartyVoiceHidesAddress(bool hides) { settings.setValue("settings/party_voice_hides_address", hides); }

#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		bool GetVerticalDeckEnabled() const       { return settings.value("settings/gyro_inverted", false).toBool(); }
		void SetVerticalDeckEnabled(bool enabled) { settings.setValue("settings/gyro_inverted", enabled); }

		bool GetSteamDeckHapticsEnabled() const   { return settings.value("settings/steamdeck_haptics", false).toBool(); }
		void SetSteamDeckHapticsEnabled(bool enabled) { settings.setValue("settings/steamdeck_haptics", enabled); }
#endif

		bool GetAutomaticConnect() const         { return settings.value("settings/automatic_connect", false).toBool(); }
		void SetAutomaticConnect(bool autoconnect)    { settings.setValue("settings/automatic_connect", autoconnect); }

		bool GetFullscreenDoubleClickEnabled() const	   { return settings.value("settings/fullscreen_doubleclick", false).toBool(); }
		void SetFullscreenDoubleClickEnabled(bool enabled) { settings.setValue("settings/fullscreen_doubleclick", enabled); }

		bool GetIDROnFECFailureEnabled() const	   { return settings.value("settings/idr_on_fec_failure", false).toBool(); }
		void SetIDROnFECFailureEnabled(bool enabled) { settings.setValue("settings/idr_on_fec_failure", enabled); }

		float GetHapticOverride() const 			{ return settings.value("settings/haptic_override", 1.0).toFloat(); }
		void SetHapticOverride(float override)	{ settings.setValue("settings/haptic_override", override); }

		ChiakiVideoResolutionPreset GetResolutionLocalPS4() const;
		ChiakiVideoResolutionPreset GetResolutionRemotePS4() const;
		ChiakiVideoResolutionPreset GetResolutionLocalPS5() const;
		ChiakiVideoResolutionPreset GetResolutionRemotePS5() const;
		void SetResolutionLocalPS4(ChiakiVideoResolutionPreset resolution);
		void SetResolutionRemotePS4(ChiakiVideoResolutionPreset resolution);
		void SetResolutionLocalPS5(ChiakiVideoResolutionPreset resolution);
		void SetResolutionRemotePS5(ChiakiVideoResolutionPreset resolution);

		/**
		 * @return 0 if set to "automatic"
		 */
		ChiakiVideoFPSPreset GetFPSLocalPS4() const;
		ChiakiVideoFPSPreset GetFPSRemotePS4() const;
		ChiakiVideoFPSPreset GetFPSLocalPS5() const;
		ChiakiVideoFPSPreset GetFPSRemotePS5() const;
		void SetFPSLocalPS4(ChiakiVideoFPSPreset fps);
		void SetFPSRemotePS4(ChiakiVideoFPSPreset fps);
		void SetFPSLocalPS5(ChiakiVideoFPSPreset fps);
		void SetFPSRemotePS5(ChiakiVideoFPSPreset fps);

		unsigned int GetBitrateLocalPS4() const;
		unsigned int GetBitrateRemotePS4() const;
		unsigned int GetBitrateLocalPS5() const;
		unsigned int GetBitrateRemotePS5() const;
		void SetBitrateLocalPS4(unsigned int bitrate);
		void SetBitrateRemotePS4(unsigned int bitrate);
		void SetBitrateLocalPS5(unsigned int bitrate);
		void SetBitrateRemotePS5(unsigned int bitrate);

		ChiakiCodec GetCodecPS4() const;
		ChiakiCodec GetCodecLocalPS5() const;
		ChiakiCodec GetCodecRemotePS5() const;
		void SetCodecPS4(ChiakiCodec codec);
		void SetCodecLocalPS5(ChiakiCodec codec);
		void SetCodecRemotePS5(ChiakiCodec codec);
		// Whether a PS5 streaming HEVC asks for HDR when the screen can show it
		bool GetHdrLocalPS5() const;
		bool GetHdrRemotePS5() const;
		void SetHdrLocalPS5(bool enabled);
		void SetHdrRemotePS5(bool enabled);
		// The Takion version a console streams with, by its hardware id; 0 lets the core choose
		unsigned int GetConsoleTakionVersion(const HostMAC &mac) const;
		void SetConsoleTakionVersion(const HostMAC &mac, unsigned int version);
		// Whether the user named the console, so its own name doesn't replace the chosen one
		bool GetConsoleRenamed(const HostMAC &mac) const;
		void SetConsoleRenamed(const HostMAC &mac, bool renamed);

		int GetDisplayTargetContrast() const;
		void SetDisplayTargetContrast(int contrast);

		int GetDisplayTargetPeak() const;
		void SetDisplayTargetPeak(int peak);

		int GetDisplayTargetTrc() const;
		void SetDisplayTargetTrc(int trc);

		int GetDisplayTargetPrim() const;
		void SetDisplayTargetPrim(int prim);


		QString GetHardwareDecoder() const;
		void SetHardwareDecoder(const QString &hw_decoder);
		bool GetUseZeroCopy() const { return settings.value("settings/use_zero_copy", true).toBool(); }
		void SetUseZeroCopy(bool enabled) { settings.setValue("settings/use_zero_copy", enabled); }
		bool GetVulkanDeferredSwap() const { return settings.value("settings/vulkan_deferred_swap", false).toBool(); }
		void SetVulkanDeferredSwap(bool enabled) { settings.setValue("settings/vulkan_deferred_swap", enabled); }

		WindowType GetWindowType() const;
		void SetWindowType(WindowType type);

		uint GetCustomResolutionWidth() const;
		void SetCustomResolutionWidth(uint width);

		uint GetCustomResolutionHeight() const;
		void SetCustomResolutionHeight(uint length);

		PlaceboPreset GetPlaceboPreset() const;
		void SetPlaceboPreset(PlaceboPreset preset);

		RenderBackend GetRenderBackend() const;
		void SetRenderBackend(RenderBackend backend);
		// Set while Vulkan starts up and cleared once it has shown a frame, so a launch that
		// crashed inside the Vulkan driver or a Vulkan layer can be told apart on the next one
		bool GetVulkanStartupPending() const { return settings.value("settings/vulkan_startup_pending", false).toBool(); }
		void SetVulkanStartupPending(bool pending) { settings.setValue("settings/vulkan_startup_pending", pending); }
		void Sync();

		float GetZoomFactor() const;
		void SetZoomFactor(float factor);

		float GetPacketLossReportedMax() const;
		void SetPacketLossReportedMax(float reported_max);

		RegisteredHost GetAutoConnectHost() const;
		HostMAC GetAutoConnectMac() const;
		void SetAutoConnectHost(const QByteArray &mac);

		// What to be told of from friends, as PsnAlertSettings saves it
		QByteArray GetPsnAlerts() const;
		void SetPsnAlerts(const QByteArray &alerts);

		int GetAudioVolume() const;
		void SetAudioVolume(int volume);

		unsigned int GetAudioBufferSizeDefault() const;

		/**
		 * @return 0 if set to "automatic"
		 */
		unsigned int GetAudioBufferSizeRaw() const;

		/**
		 * @return actual size to be used, default value if GetAudioBufferSizeRaw() would return 0
		 */
		unsigned int GetAudioBufferSize() const;
		void SetAudioBufferSize(unsigned int size);
		
		QString GetAudioOutDevice() const;
		void SetAudioOutDevice(QString device_name);

		QString GetAudioInDevice() const;
		void SetAudioInDevice(QString device_name);

		uint GetWifiDroppedNotif() const;
		void SetWifiDroppedNotif(uint percent);

		bool GetPortGuessingEnabled() const;
		void SetPortGuessingEnabled(bool enabled);
		int GetPortGuessCount() const;
		void SetPortGuessCount(int count);
		int GetPortGuessSocketCount() const;
		void SetPortGuessSocketCount(int count);

		QString GetPsnAuthToken() const;

		QString GetPsnRefreshToken() const;

		QString GetPsnAuthTokenExpiry() const;

		QString GetCurrentProfile() const;
		void SetCurrentProfile(QString profile);

		bool GetKeyboardEnabled() const;
		void SetKeyboardEnabled(bool enabled);

		// Keys go to a PS5 as a keyboard's own, instead of as a controller
		bool GetKeyboardTypesOnConsole() const { return settings.value("settings/keyboard_types_on_console", false).toBool(); }
		void SetKeyboardTypesOnConsole(bool enabled) { settings.setValue("settings/keyboard_types_on_console", enabled); }

		// Text the console asks for is typed here even while a controller is connected
		bool GetConsoleTextHere() const { return settings.value("settings/console_text_here", false).toBool(); }
		void SetConsoleTextHere(bool enabled) { settings.setValue("settings/console_text_here", enabled); }

		StickGyroMode GetStickGyroMode() const;
		void SetStickGyroMode(StickGyroMode mode) { settings.setValue("settings/stick_gyro_mode", static_cast<int>(mode)); }
		// Buttons as the stream menu's shortcuts save them: 0 for none, then the buttons in order
		uint GetStickGyroButton() const { return settings.value("settings/stick_gyro_button", 12).toUInt(); }
		void SetStickGyroButton(uint button) { settings.setValue("settings/stick_gyro_button", button); }
		// The touchpad button by default (15): its tap clicks, and held it moves a finger with the right stick
		uint GetStickTouchButton() const { return settings.value("settings/stick_touch_button", 15).toUInt(); }
		void SetStickTouchButton(uint button) { settings.setValue("settings/stick_touch_button", button); }

		bool GetMouseTouchEnabled() const;
		void SetMouseTouchEnabled(bool enabled);

		bool GetDpadTouchEnabled() const;
		void SetDpadTouchEnabled(bool enabled);

		uint16_t GetDpadTouchIncrement() const;
		void SetDpadTouchIncrement(uint16_t increment);

		uint GetDpadTouchShortcut1() const;
		void SetDpadTouchShortcut1(uint button);

		uint GetDpadTouchShortcut2() const;
		void SetDpadTouchShortcut2(uint button);

		uint GetDpadTouchShortcut3() const;
		void SetDpadTouchShortcut3(uint button);

		uint GetDpadTouchShortcut4() const;
		void SetDpadTouchShortcut4(uint button);

		bool GetStreamMenuEnabled() const;
		void SetStreamMenuEnabled(bool enabled);

		uint GetStreamMenuShortcut1() const;
		void SetStreamMenuShortcut1(uint button);

		uint GetStreamMenuShortcut2() const;
		void SetStreamMenuShortcut2(uint button);

		uint GetStreamMenuShortcut3() const;
		void SetStreamMenuShortcut3(uint button);

		uint GetStreamMenuShortcut4() const;
		void SetStreamMenuShortcut4(uint button);

		void DeleteProfile(QString profile);

		QString GetPsnAccountId() const;

		// Only asked for when registering a PS4 below system software 7.0
		QString GetPsnOnlineId() const;

		QString GetPsnDeviceId() const;

		// App access belongs to one account, so another account's sign-in does not pick it up
		quint64 GetPsnAppAccount() const { return GetPsnAppToken().isEmpty() && GetPsnAppRefreshToken().isEmpty() ? 0 : accounts->InUse(); }
		QString GetPsnAppToken() const { return accounts->Current().app_token; }
		qint64 GetPsnAppTokenExpiry() const { return accounts->Current().app_token_expiry; }
		QString GetPsnAppRefreshToken() const { return accounts->Current().app_refresh_token; }

		// Not GetTimeFormat, which windows.h turns into GetTimeFormatW
		QString GetExpiryFormat() const   { return time_format; }
		void ClearKeyMapping();

#if CHIAKI_GUI_ENABLE_SPEEX
		bool GetSpeechProcessingEnabled() const;
		int GetNoiseSuppressLevel() const;
		int GetEchoSuppressLevel() const;

		void SetSpeechProcessingEnabled(bool enabled);
		void SetNoiseSuppressLevel(int reduceby);
		void SetEchoSuppressLevel(int reduceby);
#endif

		ChiakiConnectVideoProfile GetVideoProfileLocalPS4();
		ChiakiConnectVideoProfile GetVideoProfileRemotePS4();
		ChiakiConnectVideoProfile GetVideoProfileLocalPS5();
		ChiakiConnectVideoProfile GetVideoProfileRemotePS5();

		DisconnectAction GetDisconnectAction();
		void SetDisconnectAction(DisconnectAction action);

		SuspendAction GetSuspendAction();
		void SetSuspendAction(SuspendAction action);

		PlaceboUpscaler GetPlaceboUpscaler() const;
		void SetPlaceboUpscaler(PlaceboUpscaler upscaler);

		PlaceboUpscaler GetPlaceboPlaneUpscaler() const;
		void SetPlaceboPlaneUpscaler(PlaceboUpscaler upscaler);
		
		PlaceboDownscaler GetPlaceboDownscaler() const;
		void SetPlaceboDownscaler(PlaceboDownscaler downscaler);

		PlaceboDownscaler GetPlaceboPlaneDownscaler() const;
		void SetPlaceboPlaneDownscaler(PlaceboDownscaler downscaler);

		PlaceboFrameMixer GetPlaceboFrameMixer() const;
		bool GetDirectFrameMapping() const { return settings.value("settings/direct_frame_mapping", true).toBool(); }
		void SetDirectFrameMapping(bool enabled) { settings.setValue("settings/direct_frame_mapping", enabled); }
		void SetPlaceboFrameMixer(PlaceboFrameMixer frame_mixer);

		bool GetPlaceboDeinterlaceEnabled() const;
		void SetPlaceboDeinterlaceEnabled(bool enabled);
		PlaceboDeinterlacePreset GetPlaceboDeinterlacePreset() const;
		void SetPlaceboDeinterlacePreset(PlaceboDeinterlacePreset preset);
		PlaceboDeinterlaceAlgorithm GetPlaceboDeinterlaceAlgorithm() const;
		void SetPlaceboDeinterlaceAlgorithm(PlaceboDeinterlaceAlgorithm algorithm);
		bool GetPlaceboDeinterlaceSkipSpatial() const;
		void SetPlaceboDeinterlaceSkipSpatial(bool skip);
		QString GetPlaceboDeinterlacePresetValue() const;
		QString GetPlaceboDeinterlaceAlgorithmValue() const;

		float GetPlaceboAntiringingStrength() const;
		void SetPlaceboAntiringingStrength(float strength);

		bool GetPlaceboDebandEnabled() const;
		void SetPlaceboDebandEnabled(bool enabled);

		PlaceboDebandPreset GetPlaceboDebandPreset() const;
		void SetPlaceboDebandPreset(PlaceboDebandPreset preset);

		int GetPlaceboDebandIterations() const;
		void SetPlaceboDebandIterations(int iterations);

		float GetPlaceboDebandThreshold() const;
		void SetPlaceboDebandThreshold(float threshold);

		float GetPlaceboDebandRadius() const;
		void SetPlaceboDebandRadius(float radius);
		
		float GetPlaceboDebandGrain() const;
		void SetPlaceboDebandGrain(float grain);
		
		bool GetPlaceboSigmoidEnabled() const;
		void SetPlaceboSigmoidEnabled(bool enabled);

		PlaceboSigmoidPreset GetPlaceboSigmoidPreset() const;
		void SetPlaceboSigmoidPreset(PlaceboSigmoidPreset preset);
		
		float GetPlaceboSigmoidCenter() const;
		void SetPlaceboSigmoidCenter(float center);

		float GetPlaceboSigmoidSlope() const;
		void SetPlaceboSigmoidSlope(float slope);

		bool GetPlaceboColorAdjustmentEnabled() const;
		void SetPlaceboColorAdjustmentEnabled(bool enabled);

		PlaceboColorAdjustmentPreset GetPlaceboColorAdjustmentPreset() const;
		void SetPlaceboColorAdjustmentPreset(PlaceboColorAdjustmentPreset preset);

		float GetPlaceboColorAdjustmentBrightness() const;
		void SetPlaceboColorAdjustmentBrightness(float brightness);

		float GetPlaceboColorAdjustmentContrast() const;
		void SetPlaceboColorAdjustmentContrast(float contrast);

		float GetPlaceboColorAdjustmentSaturation() const;
		void SetPlaceboColorAdjustmentSaturation(float saturation);

		float GetPlaceboColorAdjustmentHue() const;
		void SetPlaceboColorAdjustmentHue(float hue);

		float GetPlaceboColorAdjustmentGamma() const;
		void SetPlaceboColorAdjustmentGamma(float gamma);

		float GetPlaceboColorAdjustmentTemperature() const;
		void SetPlaceboColorAdjustmentTemperature(float temperature);

		bool GetPlaceboPeakDetectionEnabled() const;
		void SetPlaceboPeakDetectionEnabled(bool enabled);

		PlaceboPeakDetectionPreset GetPlaceboPeakDetectionPreset() const;
		void SetPlaceboPeakDetectionPreset(PlaceboPeakDetectionPreset preset);

		float GetPlaceboPeakDetectionPeakSmoothingPeriod() const;
		void SetPlaceboPeakDetectionPeakSmoothingPeriod(float period);

		float GetPlaceboPeakDetectionSceneThresholdLow() const;
		void SetPlaceboPeakDetectionSceneThresholdLow(float threshold_low);

		float GetPlaceboPeakDetectionSceneThresholdHigh() const;
		void SetPlaceboPeakDetectionSceneThresholdHigh(float threshold_high);

		float GetPlaceboPeakDetectionPeakPercentile() const;
		void SetPlaceboPeakDetectionPeakPercentile(float percentile);

		float GetPlaceboPeakDetectionBlackCutoff() const;
		void SetPlaceboPeakDetectionBlackCutoff(float cutoff);

		bool GetPlaceboPeakDetectionAllowDelayedPeak() const;
		void SetPlaceboPeakDetectionAllowDelayedPeak(bool allowed);

		bool GetPlaceboColorMappingEnabled() const;
		void SetPlaceboColorMappingEnabled(bool enabled);

		PlaceboColorMappingPreset GetPlaceboColorMappingPreset() const;
		void SetPlaceboColorMappingPreset(PlaceboColorMappingPreset preset);

		PlaceboGamutMappingFunction GetPlaceboGamutMappingFunction() const;
		void SetPlaceboGamutMappingFunction(PlaceboGamutMappingFunction function);

		float GetPlaceboGamutMappingPerceptualDeadzone() const;
		void SetPlaceboGamutMappingPerceptualDeadzone(float deadzone);

		float GetPlaceboGamutMappingPerceptualStrength() const;
		void SetPlaceboGamutMappingPerceptualStrength(float strength);

		float GetPlaceboGamutMappingColorimetricGamma() const;
		void SetPlaceboGamutMappingColorimetricGamma(float gamma);

		float GetPlaceboGamutMappingSoftClipKnee() const;
		void SetPlaceboGamutMappingSoftClipKnee(float knee);

		float GetPlaceboGamutMappingSoftClipDesat() const;
		void SetPlaceboGamutMappingSoftClipDesat(float strength);

		int GetPlaceboGamutMappingLut3dSizeI() const;
		void SetPlaceboGamutMappingLut3dSizeI(int size);

		int GetPlaceboGamutMappingLut3dSizeC() const;
		void SetPlaceboGamutMappingLut3dSizeC(int size);

		int GetPlaceboGamutMappingLut3dSizeH() const;
		void SetPlaceboGamutMappingLut3dSizeH(int size);

		bool GetPlaceboGamutMappingLut3dTricubicEnabled() const;
		void SetPlaceboGamutMappingLut3dTricubicEnabled(bool enabled);

		bool GetPlaceboGamutMappingGamutExpansionEnabled() const;
		void SetPlaceboGamutMappingGamutExpansionEnabled(bool enabled);

		PlaceboToneMappingFunction GetPlaceboToneMappingFunction() const;
		void SetPlaceboToneMappingFunction(PlaceboToneMappingFunction function);

		float GetPlaceboToneMappingKneeAdaptation() const;
		void SetPlaceboToneMappingKneeAdaptation(float knee);

		float GetPlaceboToneMappingKneeMinimum() const;
		void SetPlaceboToneMappingKneeMinimum(float knee);

		float GetPlaceboToneMappingKneeMaximum() const;
		void SetPlaceboToneMappingKneeMaximum(float knee);

		float GetPlaceboToneMappingKneeDefault() const;
		void SetPlaceboToneMappingKneeDefault(float knee);

		float GetPlaceboToneMappingKneeOffset() const;
		void SetPlaceboToneMappingKneeOffset(float knee);

		float GetPlaceboToneMappingSlopeTuning() const;
		void SetPlaceboToneMappingSlopeTuning(float slope);

		float GetPlaceboToneMappingSlopeOffset() const;
		void SetPlaceboToneMappingSlopeOffset(float offset);

		float GetPlaceboToneMappingSplineContrast() const;
		void SetPlaceboToneMappingSplineContrast(float contrast);

		float GetPlaceboToneMappingReinhardContrast() const;
		void SetPlaceboToneMappingReinhardContrast(float contrast);

		float GetPlaceboToneMappingLinearKnee() const;
		void SetPlaceboToneMappingLinearKnee(float knee);

		float GetPlaceboToneMappingExposure() const;
		void SetPlaceboToneMappingExposure(float exposure);

		bool GetPlaceboToneMappingInverseToneMappingEnabled() const;
		void SetPlaceboToneMappingInverseToneMappingEnabled(bool enabled);

		PlaceboToneMappingMetadata GetPlaceboToneMappingMetadata() const;
		void SetPlaceboToneMappingMetadata(PlaceboToneMappingMetadata function);

		int GetPlaceboToneMappingToneLutSize() const;
		void SetPlaceboToneMappingToneLutSize(int size);

		float GetPlaceboToneMappingContrastRecovery() const;
		void SetPlaceboToneMappingContrastRecovery(float recovery);

		float GetPlaceboToneMappingContrastSmoothness() const;
		void SetPlaceboToneMappingContrastSmoothness(float smoothness);

		void PlaceboSettingsApply();

		// The consoles that the account in use can play on. Those of another account that is signed in here
		// aren't among them.
		QList<RegisteredHost> GetRegisteredHosts() const;
		// A pairing of a console, beside those that other accounts have with it
		void AddRegisteredHost(const RegisteredHost &host);
		// Anything but a new pairing. What is saved is read again, given to change and saved; false when the console was
		// deleted or registered again since known was read.
		bool ChangePairing(const RegisteredHost &known, const std::function<void(RegisteredHost &)> &change);
		// Takes the console away with the pairings of every account
		void RemoveRegisteredHost(const HostMAC &mac);
		bool GetRegisteredHostRegistered(const HostMAC &mac) const;
		RegisteredHost GetRegisteredHost(const HostMAC &mac) const;
		// Every pairing of every account, so a console can be in it more than once
		QList<RegisteredHost> GetAllPairings() const { return pairings.All(); }
		// Each console once, also those of other accounts
		QList<RegisteredHost> GetConsoles() const { return pairings.registered.values(); }
		bool IsConsoleKnown(const HostMAC &mac) const { return pairings.registered.contains(mac); }
		// Account 0 is the one in use
		std::optional<RegisteredHost> GetPairing(const HostMAC &mac, quint64 account) const { return pairings.Find(mac, account, accounts->InUse()); }
		void RemovePairing(const HostMAC &mac, quint64 account);
		// The account to change to for a console that the one in use isn't paired with, or 0
		quint64 OtherAccountOf(const HostMAC &mac) const;

		// The accounts of this profile. GetPsn is about the one in use.
		const SavedAccounts &Accounts() const { return *accounts; }
		// Writes an account where it is; false when it isn't held, as it was signed out meanwhile
		bool SaveAccount(const SavedAccount &account);
		// Reads an account again and gives it to change, which says whether to save it. False when it isn't held or
		// nothing is to be saved. No other copy of the app writes meanwhile.
		bool ChangeAccount(quint64 id, const std::function<bool(SavedAccount &account)> &change);
		// Somebody signed in. A new account waits beside the one in use, where there is one.
		void AddAccount(const SavedAccount &account);
		// Somebody signed in, and their account is in use from now on
		void SignedIn(const SavedAccount &account);
		bool UseAccount(quint64 id);
		// As UseAccount, until the app is closed: for what starts a stream by itself, as only a person's choice is kept
		bool UseAccountHere(quint64 id);
		// Takes the account of the pairing with this key, which the command line gives, when the one in use isn't
		// paired with that console
		void UseAccountOfKey(const QByteArray &regist_key);
		// Whose pairing has this key, or the account in use
		quint64 AccountOfKey(const QByteArray &regist_key) const;
		// When it was in use, the first of the others is from now on. Its consoles stay registered.
		void RemoveAccount(quint64 id);
		void AddAccountById(quint64 id, const QString &name);
		// Whether this is still the sign-in of the account, also when another copy of the app was faster
		bool HasSignIn(quint64 id, const QString &refresh_token);
		// PlayStation doesn't take this refresh token any more. The account stays, to sign in again when it is needed,
		// or is signed out when it is the only one. False when another one is saved by now, which is left.
		bool ExpireAccount(quint64 id, const QString &refused);
		void SetAccountPicture(quint64 id, const QString &address);
		// What an account without a known online ID is called here
		void NameAccount(quint64 id, const QString &name);
		QList<HiddenHost> GetHiddenHosts() const 					{ return hidden_hosts.values(); }
		void AddHiddenHost(const HiddenHost &host);
		void RemoveHiddenHost(const HostMAC &mac);
		bool GetHiddenHostHidden(const HostMAC &mac) const			{ return hidden_hosts.contains(mac); }
		HiddenHost GetHiddenHost(const HostMAC &mac) const 			{ return hidden_hosts[mac]; }
		bool GetNicknameRegisteredHostRegistered(const QString &nickname) const { return nickname_registered_hosts.contains(nickname); }
		RegisteredHost GetNicknameRegisteredHost(const QString &nickname) const { return nickname_registered_hosts[nickname]; }
		size_t GetPS4RegisteredHostsRegistered() const { return ps4s_registered; }
		QList<QString> GetProfiles() const                          { return profiles; }

		// Accounts with no PSN sign-in that consoles are paired with, by account id
		QMap<quint64, QString> GetHomeUsers() const					{ return home_users; }
		void SetHomeUser(quint64 account, const QString &name);
		void RemoveHomeUser(quint64 account);

		QList<ManualHost> GetManualHosts() const 					{ return manual_hosts.values(); }
		int SetManualHost(const ManualHost &host);
		void RemoveManualHost(int id);
		bool GetManualHostExists(int id)							{ return manual_hosts.contains(id); }
		ManualHost GetManualHost(int id) const						{ return manual_hosts[id]; }

		QMap<QString, QString> GetControllerMappings() const		{ return controller_mappings; }
		void SetControllerMapping(const QString &vidpid, const QString &mapping);
		void RemoveControllerMapping(const QString &vidpid);

		static QString GetChiakiControllerButtonName(int);
		void SetControllerButtonMapping(int, Qt::Key);
		QMap<int, Qt::Key> GetControllerMapping();
		QMap<Qt::Key, int> GetControllerMappingForDecoding();
		// The controller button a mouse button presses, by MouseButtons' index; 0 for none, which leaves it the touchpad
		int GetMouseButtonMapping(int mouse);
		void SetMouseButtonMapping(int mouse, int chiaki_button);
		// Mouse button index to controller button, for the ones that press one
		QMap<int, int> GetMouseMappingForDecoding();
		// The mouse buttons that can press a controller button, in their order on the settings page
		static constexpr Qt::MouseButton MouseButtons[] = {Qt::LeftButton, Qt::RightButton, Qt::MiddleButton, Qt::BackButton, Qt::ForwardButton};
		static int MouseButtonIndex(Qt::MouseButton button);

	signals:
		void RegisteredHostsUpdated();
		void PsnSignInUpdated();
		// Another account is in use now, or none
		void AccountInUseChanged();
		// The list of accounts, or what is shown of one
		void AccountsUpdated();
		void HiddenHostsUpdated();
		void ManualHostsUpdated();
		void ControllerMappingsUpdated();
		void PlayerButtonsChanged(int seat);
		void CurrentProfileChanged();
		void ProfilesUpdated();
		void PlaceboSettingsUpdated();
};

#endif // CHIAKI_SETTINGS_H
