// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TEST_MOCKBACKEND_H
#define CHIAKI_TEST_MOCKBACKEND_H

#include "qmlsettings.h"

#include <QDateTime>
#include <QJSValue>
#include <QObject>
#include <QUrl>
#include <QVariant>
#include <QWindow>

// Stand-ins for what the screens reach through Chiaki. Nothing here touches a console, PSN or the
// GPU; calls are only written down, so a test can check what a screen asked for.

// A window that is never shown, since dialogs of their own hang from it
class MockWindow : public QWindow
{
	Q_OBJECT
	Q_PROPERTY(bool hasVideo MEMBER has_video NOTIFY changed)
	Q_PROPERTY(int droppedFrames MEMBER dropped_frames NOTIFY changed)
	Q_PROPERTY(bool keepVideo MEMBER keep_video NOTIFY changed)
	Q_PROPERTY(bool loadingTransitionComplete MEMBER loading_done NOTIFY changed)
	Q_PROPERTY(int videoMode MEMBER video_mode NOTIFY changed)
	Q_PROPERTY(float ZoomFactor MEMBER zoom NOTIFY changed)
	Q_PROPERTY(int videoPreset MEMBER video_preset NOTIFY changed)
	Q_PROPERTY(bool directStream MEMBER direct_stream NOTIFY changed)
	Q_PROPERTY(int runtimeRendererBackend MEMBER renderer CONSTANT)
	Q_PROPERTY(double queueDepthAverage MEMBER queue_depth NOTIFY changed)
	Q_PROPERTY(double pendingFrameAge MEMBER frame_age NOTIFY changed)
	Q_PROPERTY(int pictureAnalysis MEMBER analysis NOTIFY changed)
	Q_PROPERTY(bool measuresBrightness MEMBER measures CONSTANT)
	Q_PROPERTY(QVariantList pictureLevels MEMBER levels NOTIFY changed)

	public:
		// Has to list what QmlMainWindow does
		enum class VideoMode { Normal, Stretch, Zoom };
		Q_ENUM(VideoMode)
		enum class VideoPreset { Fast, Default, HighQuality, HighQualitySpatial, HighQualityAdvancedSpatial, Custom };
		Q_ENUM(VideoPreset)

		using QWindow::QWindow;
		Q_INVOKABLE void grabInput() { input_grabs++; }
		Q_INVOKABLE void releaseInput() { input_grabs--; }
		Q_INVOKABLE void requestOverlayUpdate() {}
		Q_INVOKABLE void setStatsOverlayActive(bool) {}
		Q_INVOKABLE void setOverlayInteractionActive(bool) {}
		Q_INVOKABLE void noteLoadingTransitionComplete() {}
		Q_INVOKABLE void close() { closed = true; }

		bool has_video = true, keep_video = false, loading_done = true, direct_stream = false, measures = true, closed = false;
		int dropped_frames = 2, video_mode = 0, video_preset = 5, renderer = 0, analysis = 0, input_grabs = 0;
		float zoom = -1;
		double queue_depth = 1.2, frame_age = 4.1;
		QVariantList levels;

	signals:
		void changed();
};

class MockSession : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString host MEMBER host CONSTANT)
	Q_PROPERTY(bool connected MEMBER connected NOTIFY connectedChanged)
	Q_PROPERTY(double measuredBitrate MEMBER bitrate NOTIFY changed)
	Q_PROPERTY(double averagePacketLoss MEMBER loss NOTIFY changed)
	Q_PROPERTY(bool muted MEMBER muted NOTIFY changed)
	Q_PROPERTY(bool cantDisplay MEMBER cant_display NOTIFY changed)
	Q_PROPERTY(int framesLost MEMBER frames_lost NOTIFY changed)
	Q_PROPERTY(QString connectionNotice MEMBER notice NOTIFY changed)
	Q_PROPERTY(QVariantList connectionDetails MEMBER details NOTIFY changed)

	public:
		using QObject::QObject;
		Q_INVOKABLE void setAudio3d(bool) {}
		Q_INVOKABLE void setConsoleKeyboardText(const QString &) {}
		Q_INVOKABLE void finishConsoleKeyboard(const QString &, bool) {}

		QString host = "192.168.1.20", notice;
		bool connected = true, muted = true, cant_display = false;
		double bitrate = 14.6, loss = 0.01;
		int frames_lost = 3;
		QVariantList details;

	signals:
		void changed();
		void connectedChanged();
		void ConsoleKeyboardOpened(const QString &text);
		void ConsoleKeyboardTextChanged(const QString &text);
		void ConsoleKeyboardClosed();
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
		QString step, url, code, failure;
		QDateTime expires;

	signals:
		void changed();
};

class MockBackend : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QObject* window READ windowObject CONSTANT)
	Q_PROPERTY(QmlSettings* settings MEMBER settings CONSTANT)
	Q_PROPERTY(QObject* session READ sessionObject NOTIFY sessionChanged)
	Q_PROPERTY(QVariantList controllers MEMBER controllers NOTIFY controllersChanged)
	Q_PROPERTY(bool discoveryEnabled MEMBER discovery NOTIFY discoveryEnabledChanged)
	Q_PROPERTY(QVariantList hosts MEMBER hosts NOTIFY hostsChanged)
	Q_PROPERTY(QVariantList hiddenHosts MEMBER hidden_hosts NOTIFY hiddenHostsChanged)
	Q_PROPERTY(bool autoConnect MEMBER auto_connect NOTIFY autoConnectChanged)
	Q_PROPERTY(PsnConnectState connectState MEMBER connect_state NOTIFY connectStateChanged)
	Q_PROPERTY(QVariantList currentControllerMapping MEMBER mapping NOTIFY currentControllerMappingChanged)
	Q_PROPERTY(QString currentControllerType MEMBER controller_type NOTIFY currentControllerTypeChanged)
	Q_PROPERTY(bool controllerMappingDefaultMapping MEMBER mapping_default NOTIFY controllerMappingDefaultMappingChanged)
	Q_PROPERTY(bool controllerMappingInProgress MEMBER mapping_running NOTIFY controllerMappingInProgressChanged)
	Q_PROPERTY(bool controllerMappingAltered MEMBER mapping_altered NOTIFY controllerMappingAlteredChanged)
	Q_PROPERTY(bool enableAnalogStickMapping MEMBER stick_mapping NOTIFY enableAnalogStickMappingChanged)
	Q_PROPERTY(QObject* qrSignIn READ qrObject CONSTANT)
	Q_PROPERTY(bool psnPagesAvailable MEMBER psn_pages NOTIFY psnTokenChanged)
	Q_PROPERTY(QVariantMap recentlyPlayed MEMBER recently_played NOTIFY recentlyPlayedChanged)
	Q_PROPERTY(QVariantList invitations MEMBER invitations NOTIFY invitationsChanged)
	Q_PROPERTY(int unreadInvitations MEMBER unread NOTIFY invitationsChanged)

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

		explicit MockBackend(QmlSettings *settings, QObject *parent = nullptr);
		QObject *windowObject() { return &window; }
		QObject *sessionObject() { return session; }
		QObject *qrObject() { return &qr; }
		// Fills in consoles, a controller, invitations and trophies that exist nowhere
		void Populate();
		void StartSession();

		QStringList calls;
		QmlSettings *settings;
		MockWindow window;
		MockQrSignIn qr;
		MockSession *session = nullptr;
		QVariantList controllers, hosts, hidden_hosts, mapping, invitations;
		QVariantMap recently_played;
		QString controller_type;
		bool discovery = true, auto_connect = false, mapping_default = true, mapping_running = false, mapping_altered = false, stick_mapping = false, psn_pages = false;
		int unread = 0;
		PsnConnectState connect_state{};

		Q_INVOKABLE void deleteHost(int index) { calls << "deleteHost"; }
		Q_INVOKABLE void wakeUpHost(int index, QString nickname = QString()) { calls << "wakeUpHost"; }
		Q_INVOKABLE void addManualHost(int index, const QString &address) { calls << "addManualHost"; }
		Q_INVOKABLE void hideHost(const QString &mac_string, const QString &host_nickname) { calls << "hideHost"; }
		Q_INVOKABLE void unhideHost(const QString &mac_string) { calls << "unhideHost"; }
		Q_INVOKABLE bool registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback) { calls << "registerHost"; return {}; }
		Q_INVOKABLE void connectToHost(int index, QString nickname = QString()) { calls << "connectToHost"; }
		Q_INVOKABLE void stopSession(bool sleep) { calls << "stopSession"; }
		Q_INVOKABLE void sessionGoHome() { calls << "sessionGoHome"; }
		Q_INVOKABLE void enterPin(const QString &pin) { calls << "enterPin"; }
		Q_INVOKABLE QUrl psnLoginUrl() { calls << "psnLoginUrl"; return {}; }
		Q_INVOKABLE bool checkPsnRedirectURL(const QUrl &url) { calls << "checkPsnRedirectURL"; return {}; }
		Q_INVOKABLE bool handlePsnLoginRedirect(const QUrl &url) { calls << "handlePsnLoginRedirect"; return {}; }
		Q_INVOKABLE void stopAutoConnect() { calls << "stopAutoConnect"; }
		Q_INVOKABLE void setConsolePin(int index, QString console_pin) { calls << "setConsolePin"; }
		Q_INVOKABLE QString openPsnLink() { calls << "openPsnLink"; return {}; }
		Q_INVOKABLE QString openPlaceboOptionsLink() { calls << "openPlaceboOptionsLink"; return {}; }
		Q_INVOKABLE void initPsnAuth(const QUrl &url, const QJSValue &callback) { calls << "initPsnAuth"; }
		Q_INVOKABLE void psnCancel(bool stop_thread) { calls << "psnCancel"; }
		Q_INVOKABLE void refreshPsnToken() { calls << "refreshPsnToken"; }
		Q_INVOKABLE void beginControllerMapping(bool reset_mapping) { calls << "beginControllerMapping"; }
		Q_INVOKABLE void creatingControllerMapping(bool creating_controller_mapping) { calls << "creatingControllerMapping"; }
		Q_INVOKABLE void updateButton(int chiaki_button, QString physical_button, int new_index) { calls << "updateButton"; }
		Q_INVOKABLE void controllerMappingSelectButton() { calls << "controllerMappingSelectButton"; }
		Q_INVOKABLE void controllerMappingReset() { calls << "controllerMappingReset"; }
		Q_INVOKABLE void controllerMappingQuit() { calls << "controllerMappingQuit"; }
		Q_INVOKABLE void controllerMappingButtonQuit() { calls << "controllerMappingButtonQuit"; }
		Q_INVOKABLE void controllerMappingApply() { calls << "controllerMappingApply"; }
		Q_INVOKABLE void autoRegister() { calls << "autoRegister"; }
		Q_INVOKABLE void startQrSignIn() { calls << "startQrSignIn"; }
		Q_INVOKABLE void checkNatType() { calls << "checkNatType"; }
		Q_INVOKABLE QVariantMap takionVersions(bool ps5) { calls << "takionVersions"; return {}; }
		Q_INVOKABLE int consoleTakionVersion(const QString &mac) { calls << "consoleTakionVersion"; return {}; }
		Q_INVOKABLE void setConsoleTakionVersion(const QString &mac, int version) { calls << "setConsoleTakionVersion"; }
		Q_INVOKABLE bool renameConsole(const QString &mac, const QString &name) { calls << "renameConsole"; return {}; }
		Q_INVOKABLE void loadRecentlyPlayed(bool force = false) { calls << "loadRecentlyPlayed"; }
		Q_INVOKABLE void continueTitle(int hostIndex, const QString &mac, const QString &titleId) { calls << "continueTitle"; }
		Q_INVOKABLE void loadInvitations() { calls << "loadInvitations"; }
		Q_INVOKABLE void joinInvitation(int index, const QString &mac) { calls << "joinInvitation"; }
		Q_INVOKABLE void dismissInvitation(int index) { calls << "dismissInvitation"; }
		Q_INVOKABLE void markInvitationsSeen() { calls << "markInvitationsSeen"; }
		Q_INVOKABLE void signOut() { calls << "signOut"; }
		Q_INVOKABLE void loadTrophies() { calls << "loadTrophies"; }
		Q_INVOKABLE void loadTitleTrophies(int index) { calls << "loadTitleTrophies"; }
		Q_INVOKABLE void listAccountConsoles(bool ps5) { calls << "listAccountConsoles"; }
		Q_INVOKABLE bool registerAccountConsole(const QString &duid, const QString &name, bool ps5, const QJSValue &callback) { calls << "registerAccountConsole"; return {}; }
		Q_INVOKABLE void createSteamShortcut(QString shortcutName, QString launchOptions, const QJSValue &callback, QString steamDir) { calls << "createSteamShortcut"; }
		Q_INVOKABLE void setWebEngineHints(QObject *profile) { calls << "setWebEngineHints"; }
		Q_INVOKABLE void clearCookies(QObject *profile) { calls << "clearCookies"; }

	signals:
		void sessionChanged(QObject *session);
		void showPsnView();
		void connectStateChanged();
		void controllersChanged();
		void currentControllerMappingChanged();
		void currentControllerTypeChanged();
		void controllerMappingInProgressChanged();
		void controllerMappingDefaultMappingChanged();
		void controllerMappingButtonSelected(QString button);
		void controllerMappingAlteredChanged();
		void controllerMappingSteamControllerSelected();
		void enableAnalogStickMappingChanged();
		void discoveryEnabledChanged();
		void hostsChanged();
		void hiddenHostsChanged();
		void psnTokenChanged();
		void psnCredsExpired();
		void autoConnectChanged();
		void wakeupStartInitiated();
		void wakeupStartFailed();
		void error(const QString &title, const QString &text);
		void sessionError(const QString &title, const QString &text);
		void sessionPinDialogRequested();
		void natTypeChecked(const QString &result);
		void sessionStopDialogRequested();
		void registDialogRequested(const QString &host, bool ps5, const QString &duid);
		void accountConsolesListed(bool ps5, const QVariantList &consoles, const QString &error);
		void recentlyPlayedChanged();
		void invitationsChanged();
		void invitationJoinProgress(const QString &key, const QString &step, const QString &error);
		void trophiesLoaded(const QVariantMap &summary, const QVariantList &titles, const QString &error);
		void titleTrophiesLoaded(int index, const QVariantList &trophies, const QString &error);
		void titleStartProgress(const QString &mac, const QString &step, const QString &error);
		void psnLoginAccountIdDone(const QString &accountId);
		void psnLoginAccountIdError(const QString &error);
};

#endif // CHIAKI_TEST_MOCKBACKEND_H
