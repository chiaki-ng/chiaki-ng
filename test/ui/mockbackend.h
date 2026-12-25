// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TEST_MOCKBACKEND_H
#define CHIAKI_TEST_MOCKBACKEND_H

#include "../fakepsnservice.h"
#include "controllermapper.h"
#include "mockplayers.h"
#include "mockvoice.h"
#include "psnsocial.h"
#include "qmlsettings.h"
#include "streamlifecycle.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QDateTime>
#include <QJSValue>
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <QWindow>
#include <utility>

#include <atomic>

// Stand-ins for what the screens reach through Chiaki. Nothing here touches a console, PSN or the
// GPU; calls are only written down, so a test can check what a screen asked for.

// A window that is never shown, since dialogs of their own hang from it
class MockWindow : public QWindow
{
	Q_OBJECT
	Q_PROPERTY(bool hasVideo MEMBER has_video NOTIFY changed)
	Q_PROPERTY(int droppedFrames MEMBER dropped_frames NOTIFY changed)
	Q_PROPERTY(bool keepVideo MEMBER keep_video NOTIFY changed)
	Q_PROPERTY(bool loadingTransitionComplete MEMBER loading_done NOTIFY loadingTransitionCompleteChanged)
	Q_PROPERTY(int videoMode MEMBER video_mode NOTIFY changed)
	Q_PROPERTY(float ZoomFactor MEMBER zoom NOTIFY changed)
	Q_PROPERTY(int videoPreset MEMBER video_preset NOTIFY changed)
	Q_PROPERTY(bool directStream MEMBER direct_stream NOTIFY changed)
	Q_PROPERTY(int runtimeRendererBackend MEMBER renderer CONSTANT)
	Q_PROPERTY(double queueDepthAverage MEMBER queue_depth NOTIFY changed)
	Q_PROPERTY(double pendingFrameAge MEMBER frame_age NOTIFY changed)
	Q_PROPERTY(int pictureAnalysis MEMBER analysis NOTIFY changed)
	Q_PROPERTY(bool measuresBrightness MEMBER measures NOTIFY changed)
	Q_PROPERTY(QVariantList pictureLevels MEMBER levels NOTIFY changed)
	Q_PROPERTY(QPointF marker MEMBER marker NOTIFY changed)
	Q_PROPERTY(bool markerFollowsPointer MEMBER follows_pointer NOTIFY changed)
	Q_PROPERTY(QRectF menuHandle MEMBER menu_handle NOTIFY changed)

	public:
		// Has to list what QmlMainWindow does
		enum class VideoMode { Normal, Stretch, Zoom };
		Q_ENUM(VideoMode)
		enum class VideoPreset { Fast, Default, HighQuality, HighQualitySpatial, HighQualityAdvancedSpatial, Custom };
		Q_ENUM(VideoPreset)

		using QWindow::QWindow;
		Q_INVOKABLE void grabInput() { input_grabs++; }
		Q_INVOKABLE void releaseInput() { if(input_grabs) input_grabs--; }
		Q_INVOKABLE void requestOverlayUpdate() {}
		Q_INVOKABLE QPointF moveMarker(double x, double y) { marker += QPointF(x, y); follows_pointer = false; emit changed(); return marker; }
		Q_INVOKABLE void setStatsOverlayActive(bool) {}
		Q_INVOKABLE void setOverlayInteractionActive(bool) {}
		Q_INVOKABLE void noteLoadingTransitionComplete() {}
		Q_INVOKABLE void close() { closed = true; }

		bool has_video = true, keep_video = false, loading_done = true, direct_stream = false, measures = true, closed = false;
		int dropped_frames = 2, video_mode = 0, video_preset = 5, renderer = 0, analysis = 0, input_grabs = 0;
		float zoom = -1;
		double queue_depth = 1.2, frame_age = 4.1;
		QPointF marker{0.5, 0.5};
		bool follows_pointer = false;
		QRectF menu_handle;
		QVariantList levels;

	signals:
		void changed();
		void menuRequested();
		void pointerAtTop();
		void loadingTransitionCompleteChanged();
};

class MockSession : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString host MEMBER host CONSTANT)
	Q_PROPERTY(bool connected MEMBER connected NOTIFY ConnectedChanged)
	Q_PROPERTY(double measuredBitrate MEMBER bitrate NOTIFY changed)
	Q_PROPERTY(double averagePacketLoss MEMBER loss NOTIFY changed)
	Q_PROPERTY(bool muted READ GetMuted WRITE SetMuted NOTIFY changed)
	Q_PROPERTY(bool cantDisplay MEMBER cant_display NOTIFY changed)
	Q_PROPERTY(int framesLost MEMBER frames_lost NOTIFY changed)
	Q_PROPERTY(QString connectionNotice MEMBER notice NOTIFY changed)
	Q_PROPERTY(QVariantList connectionDetails MEMBER details NOTIFY changed)
	Q_PROPERTY(QString connectStep MEMBER step NOTIFY changed)
	Q_PROPERTY(QString micProblem MEMBER mic_problem NOTIFY changed)
	Q_PROPERTY(double packetLossWarning MEMBER loss_warning NOTIFY changed)
	Q_PROPERTY(int connectStage MEMBER stage NOTIFY changed)
	Q_PROPERTY(MockPlayers *players MEMBER players CONSTANT)
	Q_PROPERTY(QString voiceChannel MEMBER voice_channel NOTIFY changed)
	Q_PROPERTY(QString afterVoice MEMBER after_voice NOTIFY changed)

	public:
		using QObject::QObject;
		MockPlayers *players = nullptr;
		Q_INVOKABLE void setAudio3d(bool) {}
		Q_INVOKABLE void setConsoleKeyboardText(const QString &text) { if(calls) *calls << QStringLiteral("setConsoleKeyboardText(%1)").arg(text); }
		Q_INVOKABLE void finishConsoleKeyboard(const QString &text, bool accept) { if(calls) *calls << QStringLiteral("finishConsoleKeyboard(%1,%2)").arg(text).arg(accept); }
		QStringList *calls = nullptr;

		bool GetMuted() const { return muted; }
		// As the real one's
		void SetMuted(bool mute)
		{
			if(voice_channel == "party")
				emit PartyMutePressed();
			else if(std::exchange(muted, mute) != mute)
				emit changed();
		}

		QString host = "192.168.1.20", notice;
		bool connected = true, muted = true, cant_display = false;
		double bitrate = 14.6, loss = 0.01, loss_warning = -1;
		QString mic_problem, voice_channel, after_voice = "off";
		int frames_lost = 3, stage = 1;
		QString step = "Requesting the session";
		QVariantList details;

	signals:
		void changed();
		// Capitalised as the real one's
		void ConnectedChanged();
		void PartyMutePressed();
		void consoleKeyboardOpened(const QString &text);
		void consoleKeyboardTextChanged(const QString &text);
		void consoleKeyboardClosed();
};

class MockQrSignIn : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString step MEMBER step NOTIFY changed)
	Q_PROPERTY(QString approvalUrl MEMBER url NOTIFY changed)
	Q_PROPERTY(QString userCode MEMBER code NOTIFY changed)
	Q_PROPERTY(QDateTime expiresAt MEMBER expires NOTIFY changed)
	Q_PROPERTY(QString failure MEMBER failure NOTIFY changed)

	public:
		using QObject::QObject;
		Q_INVOKABLE void cancel() {}
		QString step = "idle", url, code, failure;
		QDateTime expires;

	signals:
		void changed();
		void signedIn(const QString &online_id, const QString &account_id);
};

// Answers a check at once with what a step set, instead of asking GitHub
class MockUpdates : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString state MEMBER state NOTIFY changed)
	Q_PROPERTY(QString latestVersion MEMBER latest NOTIFY changed)
	Q_PROPERTY(QString releaseUrl MEMBER url NOTIFY changed)
	Q_PROPERTY(bool updatedBySystem MEMBER system CONSTANT)
	// What the next check answers
	Q_PROPERTY(QString answer MEMBER answer)
	// Whether the last check counted betas
	Q_PROPERTY(bool lastBetas MEMBER last_betas)

	public:
		using QObject::QObject;
		Q_INVOKABLE void check(bool betas)
		{
			last_betas = betas;
			state = answer;
			latest = answer == "available" ? "2.0.1" : "test";
			url = "https://github.com/chiaki-ng/chiaki-ng/releases";
			emit changed();
		}
		Q_INVOKABLE void reset()
		{
			state = "idle";
			emit changed();
		}
		QString state = "idle", latest, url, answer = "latest";
		bool system = false;
		bool last_betas = false;

	signals:
		void changed();
};

// What would leave the harness: the app starting itself again, and the system's dialogs
class MockSettings : public QmlSettings
{
	Q_OBJECT

	public:
		using QmlSettings::QmlSettings;
		Q_INVOKABLE bool restartApplication() { Note("restartApplication"); return false; }
		Q_INVOKABLE void exportSettings() { Note("exportSettings"); }
		Q_INVOKABLE void importSettings() { Note("importSettings"); }
		Q_INVOKABLE void exportPlaceboSettings() { Note("exportPlaceboSettings"); }
		Q_INVOKABLE void importPlaceboSettings() { Note("importPlaceboSettings"); }
		Q_INVOKABLE QString chooseSteamBasePath() { Note("chooseSteamBasePath"); return {}; }

		QStringList *calls = nullptr;

	private:
		void Note(const QString &name)
		{
			if(calls)
				calls->append(name);
		}
};

class MockBackend : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QObject* window READ windowObject CONSTANT)
	Q_PROPERTY(QmlSettings* settings MEMBER settings CONSTANT)
	Q_PROPERTY(QObject* session READ sessionObject NOTIFY sessionChanged)
	Q_PROPERTY(bool restartingSession READ restartingSession CONSTANT)
	Q_PROPERTY(bool triesNewSettings READ triesNewSettings CONSTANT)
	Q_PROPERTY(QVariantMap streamProfile MEMBER stream_profile CONSTANT)
	Q_PROPERTY(QVariantList controllers MEMBER controllers NOTIFY controllersChanged)
	Q_PROPERTY(bool discoveryEnabled MEMBER discovery NOTIFY discoveryEnabledChanged)
	Q_PROPERTY(QVariantList hosts MEMBER hosts NOTIFY hostsChanged)
	Q_PROPERTY(QVariantList hiddenHosts MEMBER hidden_hosts NOTIFY hiddenHostsChanged)
	Q_PROPERTY(bool autoConnect MEMBER auto_connect NOTIFY autoConnectChanged)
	Q_PROPERTY(PsnConnectState connectState MEMBER connect_state NOTIFY connectStateChanged)
	Q_PROPERTY(quint32 controllerScanCode MEMBER controller_scan_code CONSTANT)
	Q_PROPERTY(ControllerMapper *controllerMapper READ Mapper CONSTANT)
	Q_PROPERTY(QString currentControllerType MEMBER controller_type NOTIFY currentControllerTypeChanged)
	Q_PROPERTY(bool controllerMappingDefaultMapping MEMBER mapping_default NOTIFY controllerMappingDefaultMappingChanged)
	Q_PROPERTY(bool controllerMappingInProgress MEMBER mapping_running NOTIFY controllerMappingInProgressChanged)
	Q_PROPERTY(bool controllerMappingAltered MEMBER mapping_altered NOTIFY controllerMappingAlteredChanged)
	Q_PROPERTY(bool enableAnalogStickMapping MEMBER stick_mapping NOTIFY enableAnalogStickMappingChanged)
	Q_PROPERTY(QObject* qrSignIn READ qrObject CONSTANT)
	Q_PROPERTY(QObject* updates READ updatesObject CONSTANT)
	Q_PROPERTY(bool psnPagesAvailable MEMBER psn_pages NOTIFY psnTokenChanged)
	Q_PROPERTY(QVariantMap recentlyPlayed MEMBER recently_played NOTIFY recentlyPlayedChanged)
	Q_PROPERTY(QString streamingMac MEMBER streaming_mac NOTIFY streamingMacChanged)
	Q_PROPERTY(QString streamingApp MEMBER streaming_app NOTIFY streamingMacChanged)
	Q_PROPERTY(QVariantList invitations MEMBER invitations NOTIFY invitationsChanged)
	Q_PROPERTY(int unreadInvitations MEMBER unread NOTIFY invitationsChanged)
	Q_PROPERTY(PartyVoiceChat* partyVoice READ partyVoice CONSTANT)
	// A value one step leaves for a later one to compare
	Q_PROPERTY(QVariant kept MEMBER kept)
	Q_PROPERTY(PsnSocial *social READ Social CONSTANT)
	Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)
	Q_PROPERTY(QVariantMap accountDetails MEMBER account_details NOTIFY accountDetailsChanged)

	public:
		enum class PsnConnectState
    {
        NotStarted,
        WaitingForInternet,
        InitiatingConnection,
        LinkingConsole,
        RegisteringConsole,
        RegistrationFinished,
        DataConnectionStart,
        DataConnectionFinished,
        ConnectFailed,
        ConnectFailedStart,
        ConnectFailedConsoleUnreachable,
    };
		Q_ENUM(PsnConnectState)

		explicit MockBackend(QmlSettings *settings, Settings *stored, QObject *parent = nullptr);
		QObject *windowObject() { return &window; }
		QObject *sessionObject() { return session; }
		QObject *qrObject() { return &qr; }
		QObject *updatesObject() { return &update_check; }
		ControllerMapper *Mapper() { return &mapper; }
		PsnSocial *Social() { return &social; }
		// As if this controller had been chosen for mapping
		void ChooseController(const QString &vidpid, const QString &name);
		// Fills in consoles, a controller, invitations and trophies that exist nowhere
		void Populate();
		void StartSession(bool connected = true);
		// Things that happen to the list while a screen is open, for the harness
		Q_INVOKABLE void loseFirstConsole();
		Q_INVOKABLE void firstConsoleRests();
		// Two consoles of one name, a nearby one that was also added by address, and PSN's nameless main PS4
		Q_INVOKABLE void makeAwkward();
		// The list made again in another order, as a search does at any moment
		Q_INVOKABLE void shuffleConsoles();
		Q_INVOKABLE void finishQrSignIn();
		// Text from outside that would load something if it were taken for a page
		Q_INVOKABLE void sendUglyError();
		Q_INVOKABLE void shareName();
		Q_INVOKABLE void openStreamLink() { emit streamLinkRequested("Living Room PS5", "aabbccddee01", "local"); }
		Q_INVOKABLE void signInForTest();
		// Conversations, friends and alerts on the app's own logic, with nobody behind them
		void Socialise();
		// What PlayStation Network answers from now on: a name of users::Unanswered::Reason, or nothing to work again
		Q_INVOKABLE void breakPsn(const QString &reason = {});
		Q_INVOKABLE void holdPsn(const QString &call) { psn->Hold(call); }
		Q_INVOKABLE void releasePsn() { psn->LetGo(); }
		Q_INVOKABLE void longConversation();
		Q_INVOKABLE void oddConversation();
		Q_INVOKABLE void tallConversation();
		// A reply gets no answer, and then more is written than is looked through
		Q_INVOKABLE void lostReply();
		Q_INVOKABLE void manyConversations();
		Q_INVOKABLE void manyFriends();
		Q_INVOKABLE void unevenConversation();
		Q_INVOKABLE void conversationGrows();
		Q_INVOKABLE void alertArrives(const QString &kind, const QString &sender);
		Q_INVOKABLE void leaveSession();
		Q_INVOKABLE QString clipboardText() const { return QGuiApplication::clipboard()->text(); }
		Q_INVOKABLE void enterSession(const QString &id);
		// The friends in this order, as their numbers
		Q_INVOKABLE void orderFriends(const QString &numbers);
		// The last of them gets a message and is first now
		Q_INVOKABLE void messageArrives();
		Q_INVOKABLE void startStream() { StartSession(true); }
		Q_INVOKABLE void leavePsn() { social.SignOut(); }
		// Two more accounts, one of which has to sign in again
		Q_INVOKABLE void addAccountsForTest();
		// PlayStation doesn't take the sign-in of the account in use any more
		Q_INVOKABLE void expireForTest();
		Q_INVOKABLE void signInAsForTest(int account, const QString &online_id);
		// A console that only the second account is paired with
		Q_INVOKABLE void askForOtherAccount();
		Q_INVOKABLE void failTrophies() { trophies_fail = true; }
		Q_INVOKABLE void showQrCode();
		// Covers, from pictures the app has itself
		Q_INVOKABLE void showCovers();
		Q_INVOKABLE void refusePin() { emit sessionPinDialogRequested(true); }
		// Adding to Steam goes on until it is finished
		Q_INVOKABLE void slowSteam() { steam_waits = true; }
		Q_INVOKABLE void finishSteam() { steam.call({"Added", true, true}); }
		Q_INVOKABLE void failSession() { emit sessionError("Session ended", "The console closed the connection."); }
		Q_INVOKABLE void failRegistration();
		Q_INVOKABLE void finishRegistration();
		// A console that wasn't there before, which is found a moment after it is registered
		Q_INVOKABLE void registerNewConsole();
		Q_INVOKABLE void failQrSignIn();
		// What PlayStation makes of the address from the browser
		Q_INVOKABLE void failBrowserSignIn() { browser_sign_in.call({"[E] The address is too old.", false, true}); }
		Q_INVOKABLE void finishBrowserSignIn() { browser_sign_in.call({"[I] Signed in", true, true}); }
		// Consoles with names nobody else may see
		Q_INVOKABLE void namePrivately();
		// Registered consoles that exist nowhere
		static void AddConsoles(Settings &settings);
		Q_INVOKABLE void openUrl(const QUrl &) { calls << "openUrl"; }

		PartyVoiceChat *partyVoice() { return &voice.voice; }
		// The screens start as in a build without the library for it
		Q_INVOKABLE void offerVoice() { voice.voice.SetAvailable(true); }
		// What PlayStation says about the party that was gone to
		Q_INVOKABLE void voiceConnects() { voice.Say(libchiaking::party::VoiceChatStage::connecting, 0); }
		Q_INVOKABLE void voiceLive() { voice.Say(libchiaking::party::VoiceChatStage::live); }
		Q_INVOKABLE void voiceCrowded() { voice.Say(libchiaking::party::VoiceChatStage::live, 15, true); }
		Q_INVOKABLE void voiceMemberLeaves() { voice.Say(libchiaking::party::VoiceChatStage::live, 1); }
		Q_INVOKABLE void voiceLost() { voice.Fail(libchiaking::party::VoiceChatProblem::connection_lost); }
		Q_INVOKABLE void voiceMoves() { voice.voice.ConsoleJoined(voice.voice.PartyId()); }
		Q_INVOKABLE void refuseVoice() { voice.Fail(libchiaking::party::VoiceChatProblem::join_refused); }
		// As Play does, without a console
		Q_INVOKABLE void playNow() { StartSession(true); lifecycle.Started(); }
		// As when PlayStation refuses the sign-in
		Q_INVOKABLE void accountEnds() { voice.voice.Finish([this] { voice.voice.AccountLeaves(QString(), false); }, false); }
		Q_INVOKABLE void voiceWithoutMicrophone() { voice.voice.SetHasMicrophone(false); }
		Q_INVOKABLE void movePartyVoice(const QString &mac) { calls << QStringLiteral("movePartyVoice(%1)").arg(mac); }
		MockVoice voice;

		QStringList calls;
		QmlSettings *settings;
		Settings *stored;
		MockWindow window;
		MockQrSignIn qr;
		MockUpdates update_check;
		MockSession *session = nullptr;
		// The app's own decisions about what follows a stream
		StreamLifecycle lifecycle;
		bool restartingSession() const { return lifecycle.StreamsAgain(); }
		bool triesNewSettings() const { return lifecycle.TriesNewSettings(); }
		// Ends the stream as the console or a lost network would; with a title it failed
		void EndSession(const QString &title = {}, const QString &text = {});
		// The settings the last session started with, by name
		QVariantMap started_with;
		QVariantMap stream_profile{{"ps5", true}, {"remote", false}, {"mac", "aabbccddee01"}};
		QVariantList controllers, hosts, hidden_hosts, invitations;
		std::shared_ptr<FakePsnService> psn = std::make_shared<FakePsnService>();
		QVariant kept;
		std::atomic_bool message_arrived = false;
		int grown = 0;
		std::atomic_int psn_refuses = -1;
		// Last, so it stops before what its calls use goes
		PsnSocial social{nullptr, {.settle_ms = 300}};
		QVariantMap recently_played, account_details, addresses;
		// The first console, which the sessions here stand for
		QString streaming_mac = QStringLiteral("aabbccddee01");
		QString streaming_app;
		QJSValue registration, browser_sign_in, steam;
		bool steam_waits = false;
		QString controller_type;
		bool trophies_fail = false;
		ControllerMapper mapper;
		// What was saved for each controller
		QHash<QString, ControllerInputs> saved_mappings;
		QString mapped_controller;
		// Whose own buttons the mapper shows, or -1
		int mapping_seat = -1;
		// As in qmlcontroller.h
		quint32 controller_scan_code = 0x7fff0000;
		bool discovery = true, auto_connect = false, mapping_default = true, mapping_running = false, mapping_altered = false, stick_mapping = false, psn_pages = false;
		int unread = 0;
		PsnConnectState connect_state{};

		Q_INVOKABLE void deleteHost(const QString &id);
		Q_INVOKABLE void wakeUpHost(const QString &id) { calls << QStringLiteral("wakeUpHost(%1)").arg(id) << "wakeUpHost"; }
		Q_INVOKABLE void addManualHost(const QString &mac, const QString &address);
		Q_INVOKABLE void stopRegistration() { calls << "stopRegistration"; }
		Q_INVOKABLE void hideHost(const QString &mac_string, const QString &host_nickname) { calls << "hideHost"; }
		Q_INVOKABLE void unhideHost(const QString &mac_string) ;
		Q_INVOKABLE bool registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback) { calls << QStringLiteral("registerHost(%1)").arg(target) << "registerHost"; registration = callback; return true; }
		Q_INVOKABLE void connectToHost(const QString &id, bool over_internet = false) { calls << QStringLiteral("connectToHost(%1,%2)").arg(id).arg(over_internet) << "connectToHost"; }
		Q_INVOKABLE void streamConsole(const QString &mac, const QString &route = QString()) { calls << "streamConsole"; }
		Q_INVOKABLE void forgetConsolePin(const QString &mac);
		Q_INVOKABLE QString consoleAddress(const QString &mac) { return addresses.value(mac).toString(); }
		Q_INVOKABLE bool setConsoleAddress(const QString &mac, const QString &value);
		Q_INVOKABLE void stopSession(bool sleep);
		Q_INVOKABLE void restartSession(const QVariantList &changes = {});
		Q_INVOKABLE void restartWithSavedSettings();
		Q_INVOKABLE void dismissStreamMessage();
		Q_INVOKABLE void sessionGoHome() { calls << "sessionGoHome"; }
		Q_INVOKABLE void enterPin(const QString &pin) { calls << "enterPin"; }
		Q_INVOKABLE QUrl psnLoginUrl() { calls << "psnLoginUrl"; return {}; }
		Q_INVOKABLE bool checkPsnRedirectURL(const QUrl &url) { calls << "checkPsnRedirectURL"; return {}; }
		Q_INVOKABLE bool handlePsnLoginRedirect(const QUrl &url) { calls << "handlePsnLoginRedirect"; return {}; }
		Q_INVOKABLE void stopAutoConnect() { calls << "stopAutoConnect"; }
		Q_INVOKABLE void setConsolePin(const QString &id, const QString &console_pin) { calls << QStringLiteral("setConsolePin(%1)").arg(id) << "setConsolePin"; }
		Q_INVOKABLE QString openPsnLink() { calls << "openPsnLink"; return {}; }
		Q_INVOKABLE QString openPlaceboOptionsLink() { calls << "openPlaceboOptionsLink"; return {}; }
		Q_INVOKABLE void initPsnAuth(const QUrl &url, const QJSValue &callback) { calls << QStringLiteral("initPsnAuth(%1)").arg(url.toString()) << "initPsnAuth"; browser_sign_in = callback; }
		Q_INVOKABLE void psnCancel(bool stop_thread) { calls << "psnCancel"; }
		Q_INVOKABLE void refreshPsnToken() { calls << "refreshPsnToken"; }
		Q_INVOKABLE void beginControllerMapping(bool reset_mapping) { calls << "beginControllerMapping"; }
		Q_INVOKABLE void beginPlayerMapping(int seat) { calls << "beginPlayerMapping"; mapping_seat = seat; }
		Q_INVOKABLE bool mapPlayerButtons(int seat, const QString &vidpid)
		{
			calls << "mapPlayerButtons";
			mapping_seat = seat;
			ChooseController(vidpid, "DualSense Wireless Controller");
			return true;
		}
		Q_INVOKABLE void creatingControllerMapping(bool creating_controller_mapping) { calls << "creatingControllerMapping"; }
		Q_INVOKABLE void controllerMappingReset() ;
		Q_INVOKABLE void controllerMappingQuit() ;
		Q_INVOKABLE void controllerMappingApply() { calls << "controllerMappingApply"; }
		Q_INVOKABLE void autoRegister() { calls << "autoRegister"; }
		Q_INVOKABLE void startQrSignIn(bool adding = false) { calls << QStringLiteral("startQrSignIn(%1)").arg(adding) << "startQrSignIn"; }
		Q_INVOKABLE void checkNatType() { calls << "checkNatType"; }
		QHash<QString, int> takion_versions;
		Q_INVOKABLE QVariantMap takionVersions(bool ps5) { calls << "takionVersions"; return {{"versions", ps5 ? QVariantList{9, 12, 17} : QVariantList{9}}, {"built", ps5 ? 17 : 9}}; }
		Q_INVOKABLE int consoleTakionVersion(const QString &mac) { calls << "consoleTakionVersion"; return takion_versions.value(mac); }
		Q_INVOKABLE void setConsoleTakionVersion(const QString &mac, int version) { calls << "setConsoleTakionVersion"; takion_versions[mac] = version; }
		Q_INVOKABLE bool renameConsole(const QString &mac, const QString &name);
		Q_INVOKABLE void loadRecentlyPlayed(bool force = false) { calls << "loadRecentlyPlayed"; }
		Q_INVOKABLE void continueTitle(const QString &mac, const QString &titleId, bool over_internet = false) { calls << "continueTitle"; }
		Q_INVOKABLE void loadInvitations() { calls << "loadInvitations"; }
		Q_INVOKABLE void joinInvitation(const QString &key, const QString &mac) { calls << QStringLiteral("joinInvitation(%1,%2)").arg(key, mac) << "joinInvitation"; }
		Q_INVOKABLE void dismissInvitation(const QString &key);
		Q_INVOKABLE void dismissAllInvitations();
		Q_INVOKABLE void loadAccountDetails() { calls << "loadAccountDetails"; }
		Q_INVOKABLE void markInvitationsSeen() { calls << "markInvitationsSeen"; }
		Q_INVOKABLE void signOut(const QString &id);
		QVariantList accounts() const;
		Q_INVOKABLE bool useAccount(const QString &id);
		Q_INVOKABLE void playWithAccount(const QString &id, const QString &console) { calls << QStringLiteral("playWithAccount(%1,%2)").arg(id, console) << "playWithAccount"; }
		Q_INVOKABLE bool addAccountById(const QString &id, const QString &name);
		Q_INVOKABLE void nameAccount(const QString &id, const QString &name);
		Q_INVOKABLE void loadTrophies();
		Q_INVOKABLE void loadTitleTrophies(int index);
		Q_INVOKABLE void listAccountConsoles(bool ps5);
		Q_INVOKABLE bool registerAccountConsole(const QString &duid, const QString &name, bool ps5, const QJSValue &callback) { calls << "registerAccountConsole"; registration = callback; return true; }
		Q_INVOKABLE void createSteamShortcut(QString shortcutName, QString launchOptions, const QJSValue &callback, QString steamDir) { calls << "createSteamShortcut"; steam = callback; callback.call({"Added", true, !steam_waits}); }
		Q_INVOKABLE void setWebEngineHints(QObject *profile) { calls << "setWebEngineHints"; }
		Q_INVOKABLE void clearCookies(QObject *profile) { calls << "clearCookies"; }

	private:
		void StartAgain();
		void TellOfAccounts();

	signals:
		void psnHostsRefreshed(bool answered, int count);
		void sessionChanged(QObject *session);
		void showPsnView();
		void connectStateChanged();
		void controllersChanged();
		void currentControllerTypeChanged();
		void controllerMappingInProgressChanged();
		void controllerMappingDefaultMappingChanged();
		void controllerMappingAlteredChanged();
		void controllerMappingSteamControllerSelected();
		void enableAnalogStickMappingChanged();
		void discoveryEnabledChanged();
		void hostsChanged();
		void hiddenHostsChanged();
		void psnTokenChanged();
		void psnCredsExpired();
		void accountsChanged();
		void accountInUseChanged();
		void otherAccountRequested(const QString &accountId, const QString &accountName, const QString &mac, const QString &name, const QString &host, bool ps5, const QString &duid);
		void autoConnectChanged();
		void wakeupStartInitiated();
		void wakeupStartFailed();
		void error(const QString &title, const QString &text);
		void sessionError(const QString &title, const QString &text);
		void sessionPinDialogRequested(bool incorrect = false);
		void natTypeChecked(const QString &result);
		void sessionStopDialogRequested();
		void registDialogRequested(const QString &host, bool ps5, const QString &duid);
		void accountConsolesListed(bool ps5, const QVariantList &consoles, const QString &error);
		void recentlyPlayedChanged();
		void streamingMacChanged();
		void invitationsChanged();
		void accountDetailsChanged();
		void streamLinkRequested(const QString &name, const QString &mac, const QString &route);
		void invitationJoinProgress(const QString &key, const QString &step, const QString &error);
		void trophiesLoaded(const QVariantMap &summary, const QVariantList &titles, const QString &error);
		void titleTrophiesLoaded(int index, const QVariantList &trophies, const QString &error);
		void titleStartProgress(const QString &mac, const QString &step, const QString &error);
		void psnLoginAccountIdDone(const QString &accountId);
		void psnLoginAccountIdError(const QString &error);
};

#endif // CHIAKI_TEST_MOCKBACKEND_H
