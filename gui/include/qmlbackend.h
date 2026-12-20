#pragma once

#include "streamsession.h"
#include "corelibrary.h"
#include <functional>
#include <memory>
#include "discoverymanager.h"
#include "qmlmainwindow.h"
#include "qmlcontroller.h"
#include "qmlsettings.h"
#include "psnqrsignin.h"

#include <QObject>
#include <QMutex>
#include <QThread>
#include <QJSValue>
#include <QSet>
#include <QUrl>
#include <QFutureWatcher>
#include <QFuture>
#include <QAtomicInteger>
#ifdef CHIAKI_HAVE_WEBENGINE
#include <QQuickWebEngineProfile>
#include <QWebEngineUrlRequestInterceptor>
#endif

class SystemdInhibit;
#ifdef Q_OS_MACOS
    class MacWakeSleep;
#elif defined(Q_OS_WINDOWS)
    class WindowsWakeSleep;
#endif

// Runs one blocking pairing with the core on its own thread
class QmlRegist : public QObject
{
    Q_OBJECT

public:
    using Pairing = std::function<std::shared_ptr<libchiaking::consoles::Console>(libchiaking::consoles::PairingWatcher &, const libchiaking::platform::StopToken &, QString &)>;

    QmlRegist(Pairing pairing, QObject *parent = nullptr);
    ~QmlRegist();

    // Ends the pairing now and reports that it failed, for when the core is about to close
    void Cancel();

signals:
    void log(QString msg);
    void failed(QString reason);
    void success(HostMAC mac);

private:
    class Steps;

    libchiaking::platform::StopSource stop;
    QThread *thread = {};
};

#ifdef CHIAKI_HAVE_WEBENGINE
class SecUaRequestInterceptor : public QWebEngineUrlRequestInterceptor {
    Q_OBJECT

public:
    SecUaRequestInterceptor(QString version, QObject *p = Q_NULLPTR) : QWebEngineUrlRequestInterceptor(p) { chrome_version = version; };
    void interceptRequest(QWebEngineUrlRequestInfo &info) override {
#ifdef Q_OS_WINDOWS
        info.setHttpHeader("Sec-Ch-Ua", QString("\"Not(A:Brand\";v=\"99\", \"Microsoft Edge\";v=\"%1\", \"Chromium\";v=\"%1\"").arg(chrome_version).toUtf8());
#else
        info.setHttpHeader("Sec-Ch-Ua", QString("\"Not(A:Brand\";v=\"99\", \"Google Chrome\";v=\"%1\", \"Chromium\";v=\"%1\"").arg(chrome_version).toUtf8());
#endif
    }
private:
    QString chrome_version;
};
#endif
class QmlBackend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QmlMainWindow* window READ qmlWindow CONSTANT)
    Q_PROPERTY(QmlSettings* settings READ qmlSettings CONSTANT)
    Q_PROPERTY(StreamSession* session READ qmlSession NOTIFY sessionChanged)
    Q_PROPERTY(QList<QmlController*> controllers READ qmlControllers NOTIFY controllersChanged)
    Q_PROPERTY(bool discoveryEnabled READ discoveryEnabled WRITE setDiscoveryEnabled NOTIFY discoveryEnabledChanged)
    Q_PROPERTY(QVariantList hosts READ hosts NOTIFY hostsChanged)
    Q_PROPERTY(QVariantList hiddenHosts READ hiddenHosts NOTIFY hiddenHostsChanged)
    Q_PROPERTY(bool autoConnect READ autoConnect NOTIFY autoConnectChanged)
    Q_PROPERTY(PsnConnectState connectState READ connectState WRITE setConnectState NOTIFY connectStateChanged)
    Q_PROPERTY(QVariantList currentControllerMapping READ currentControllerMapping NOTIFY currentControllerMappingChanged)
    Q_PROPERTY(QString currentControllerType READ currentControllerType NOTIFY currentControllerTypeChanged)
    Q_PROPERTY(bool controllerMappingDefaultMapping READ controllerMappingDefaultMapping NOTIFY controllerMappingDefaultMappingChanged)
    Q_PROPERTY(bool controllerMappingInProgress READ controllerMappingInProgress NOTIFY controllerMappingInProgressChanged)
    Q_PROPERTY(bool controllerMappingAltered READ controllerMappingAltered NOTIFY controllerMappingAlteredChanged)
    Q_PROPERTY(bool enableAnalogStickMapping READ enableAnalogStickMapping WRITE setEnableAnalogStickMapping NOTIFY enableAnalogStickMappingChanged)
    Q_PROPERTY(PsnQrSignIn* qrSignIn READ qrSignIn CONSTANT)
    // Whether the sign-in opens trophies, invitations and games, which takes a QR code
    Q_PROPERTY(bool psnPagesAvailable READ psnPagesAvailable NOTIFY psnTokenChanged)
    // What was played recently on each PS5, by hardware id: name, cover, titleId and lastPlayed (ms)
    Q_PROPERTY(QVariantMap recentlyPlayed READ recentlyPlayed NOTIFY recentlyPlayedChanged)
    // Game and party invitations from friends, newest first, and how many are unread
    Q_PROPERTY(QVariantList invitations READ invitations NOTIFY invitationsChanged)
    Q_PROPERTY(int unreadInvitations READ unreadInvitations NOTIFY invitationsChanged)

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
    Q_ENUM(PsnConnectState);
    QmlBackend(Settings *settings, QmlMainWindow *window);
    ~QmlBackend();

    QmlMainWindow *qmlWindow() const;
    QmlSettings *qmlSettings() const;
    StreamSession *qmlSession() const;
    PsnQrSignIn *qrSignIn() { return &qr_sign_in; }
    bool psnPagesAvailable();
    QVariantMap recentlyPlayed() const { return recently_played; }
    QVariantList invitations() const { return shown_invitations; }
    int unreadInvitations() const { return unread_invitations; }
    QList<QmlController*> qmlControllers() const;

    bool discoveryEnabled() const;
    void setDiscoveryEnabled(bool enabled);
    void refreshAuth();

    PsnConnectState connectState() const;
    void setConnectState(PsnConnectState connect_state);
    QVariantList hosts() const;

    QVariantList hiddenHosts() const;

    QVariantList currentControllerMapping() const;

    QString currentControllerType() const { return controller_mapping_controller_type; }

    void controllerMappingChangeButton(QString button);

    void controllerMappingUpdate(Controller *controller);

    bool controllerMappingDefaultMapping() const { return controller_mapping_default_mapping; }
    void setControllerMappingDefaultMapping(bool is_default_mapping);

    bool controllerMappingAltered() const { return controller_mapping_altered; }
    void setControllerMappingAltered(bool altered);

    bool controllerMappingInProgress() const  {return controller_mapping_in_progress; }
    void setControllerMappingInProgress(bool is_in_progress);

    bool enableAnalogStickMapping() const { return enable_analog_stick_mapping; }
    void setEnableAnalogStickMapping(bool enabled);

    void finishAutoRegister(const HostMAC &mac, const QString &nickname);

    bool autoConnect() const;

    void psnConnector();

    void createSession(const StreamSessionConnectInfo &connect_info);

    void psnSessionStart();
    void startSession(bool emit_session_changed = true);


    void checkNickname(QString nickname);

    bool closeRequested();

    void setAllowJoystickBackgroundEvents();

    void setIsAppActive();

    void profileChanged();
    bool prepareFrameForPresentation(VideoDecoderFrame &frame, bool use_opengl_renderer);
    void prepareStartupPresentation(bool present_warmup);
    void applyStartupWindowSizing();

    void goToSleep();

    bool zeroCopy()        { return !disable_zero_copy; };
    void disableZeroCopy() { disable_zero_copy = true; };
    void enableZeroCopy()  { disable_zero_copy = false; };

    Q_INVOKABLE void deleteHost(int index);
    Q_INVOKABLE void wakeUpHost(int index, QString nickname = QString());
    Q_INVOKABLE void addManualHost(int index, const QString &address);
    Q_INVOKABLE void hideHost(const QString &mac_string, const QString &host_nickname);
    Q_INVOKABLE void unhideHost(const QString &mac_string);
    Q_INVOKABLE bool registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback);
    Q_INVOKABLE void connectToHost(int index, QString nickname = QString());
    Q_INVOKABLE void stopSession(bool sleep);
    Q_INVOKABLE void sessionGoHome();
    Q_INVOKABLE void enterPin(const QString &pin);
    Q_INVOKABLE QUrl psnLoginUrl() const;
    Q_INVOKABLE bool checkPsnRedirectURL(const QUrl &url) const;
    Q_INVOKABLE bool handlePsnLoginRedirect(const QUrl &url);
    Q_INVOKABLE void stopAutoConnect();
    Q_INVOKABLE void setConsolePin(int index, QString console_pin);
    Q_INVOKABLE QString openPsnLink();
    Q_INVOKABLE QString openPlaceboOptionsLink();
    Q_INVOKABLE void initPsnAuth(const QUrl &url, const QJSValue &callback);
    Q_INVOKABLE void psnCancel(bool stop_thread);
    Q_INVOKABLE void refreshPsnToken();
    Q_INVOKABLE void beginControllerMapping(bool reset_mapping);
    Q_INVOKABLE void creatingControllerMapping(bool creating_controller_mapping);
    Q_INVOKABLE void updateButton(int chiaki_button, QString physical_button, int new_index);
    Q_INVOKABLE void controllerMappingSelectButton();
    Q_INVOKABLE void controllerMappingReset();
    Q_INVOKABLE void controllerMappingQuit();
    Q_INVOKABLE void controllerMappingButtonQuit();
    Q_INVOKABLE void controllerMappingApply();
    Q_INVOKABLE void autoRegister();
    // Starts signing in to PSN with a QR code, shown through qrSignIn
    Q_INVOKABLE void startQrSignIn();
    // Finds out how open this network is, answered by natTypeChecked
    Q_INVOKABLE void checkNatType();
    // The Takion versions a console of this generation can stream with, newest last, and which the core uses
    Q_INVOKABLE QVariantMap takionVersions(bool ps5) const;
    Q_INVOKABLE int consoleTakionVersion(const QString &mac) const;
    Q_INVOKABLE void setConsoleTakionVersion(const QString &mac, int version);
    // Renames a registered console; false with an error shown when the name can't be used
    Q_INVOKABLE bool renameConsole(const QString &mac, const QString &name);
    // Asks PSN again for recently played titles, at most once a minute unless forced
    Q_INVOKABLE void loadRecentlyPlayed(bool force = false);
    // Starts a recently played title on the PS5 at hostIndex, then streams from it
    Q_INVOKABLE void continueTitle(int hostIndex, const QString &mac, const QString &titleId);
    // Asks PSN again for invitations; also done every two minutes while signed in
    Q_INVOKABLE void loadInvitations();
    // Has the PS5 with this hardware id join an invitation, then streams from it for a game
    Q_INVOKABLE void joinInvitation(int index, const QString &mac);
    Q_INVOKABLE void dismissInvitation(int index);
    // The invitations were seen, so the badge counts only ones that arrive later
    Q_INVOKABLE void markInvitationsSeen();
    // Signs out of PSN: the core drops the account, and its games, trophies and invitations go with it
    Q_INVOKABLE void signOut();
    // The account's trophy summary and titles, answered by trophiesLoaded
    Q_INVOKABLE void loadTrophies();
    // One title's trophies, by its index in the last trophiesLoaded, answered by titleTrophiesLoaded
    Q_INVOKABLE void loadTitleTrophies(int index);
    // Lists the consoles on the signed-in PSN account, answered by accountConsolesListed
    Q_INVOKABLE void listAccountConsoles(bool ps5);
    // Registers a console on the PSN account without a PIN; callback(message, ok, done) like registerHost
    Q_INVOKABLE bool registerAccountConsole(const QString &duid, const QString &name, bool ps5, const QJSValue &callback);
#if CHIAKI_GUI_ENABLE_STEAM_SHORTCUT
    Q_INVOKABLE void createSteamShortcut(QString shortcutName, QString launchOptions, const QJSValue &callback, QString steamDir);
#endif
#ifdef CHIAKI_HAVE_WEBENGINE
    Q_INVOKABLE void setWebEngineHints(QQuickWebEngineProfile *profile);
    Q_INVOKABLE void clearCookies(QQuickWebEngineProfile *profile);
#endif

signals:
    void sessionChanged(StreamSession *session);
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
    void windowTypeUpdated(WindowType type);

    void error(const QString &title, const QString &text);
    void sessionError(const QString &title, const QString &text);
    void sessionPinDialogRequested();
    void natTypeChecked(const QString &result);
    void sessionStopDialogRequested();
    void registDialogRequested(const QString &host, bool ps5, const QString &duid);
    // Each console has duid, name, ps5, remotePlayEnabled and registered; error is empty unless listing failed
    void accountConsolesListed(bool ps5, const QVariantList &consoles, const QString &error);
    void recentlyPlayedChanged();
    void invitationsChanged();
    // How joining is going: joining, then joined or failed with a reason
    void invitationJoinProgress(const QString &key, const QString &step, const QString &error);
    void trophiesLoaded(const QVariantMap &summary, const QVariantList &titles, const QString &error);
    void titleTrophiesLoaded(int index, const QVariantList &trophies, const QString &error);
    // How starting a title is going: starting, then playing or failed with a reason
    void titleStartProgress(const QString &mac, const QString &step, const QString &error);
    void psnLoginAccountIdDone(const QString &accountId);
    void psnLoginAccountIdError(const QString &error);

private:
    struct DisplayServer {
        bool valid = false;

        DiscoveryHost discovery_host;
        ManualHost manual_host;
        bool discovered;

        PsnHost psn_host;
        QString duid;
        RegisteredHost registered_host;
        bool registered;

        QString GetHostAddr() const { return discovered ? discovery_host.host_addr : manual_host.GetHost(); }
        bool IsPS5() const { return discovered ? discovery_host.ps5 :
            (registered ? chiaki_target_is_ps5(registered_host.GetTarget()) : true); }
    };

    DisplayServer displayServerAt(int index) const;
    void cancelRegistrations();
    std::shared_ptr<libchiaking::consoles::Console> consoleToRegister(const QString &host, bool broadcast, libchiaking::consoles::Generation generation) const;
    bool sendWakeup(const DisplayServer &server);
    bool sendWakeup(const QString &host, const QByteArray &regist_key);
    void updateControllers();
    void updateControllerMappings();
    void updateDiscoveryHosts();
    void updatePsnHosts();
    void updatePsnHostsThread(CoreLibrary *library, quint64 run, libchiaking::platform::StopToken stop);
    std::optional<RegisteredHost> registeredHostOf(const PsnHost &psn_host) const;
    QList<PsnHost> visiblePsnHosts() const;
    void stopPsnHostsUpdate();
    void listAccountConsolesThread(CoreLibrary *library, bool ps5, quint64 run, libchiaking::platform::StopToken stop);
    void stopAccountConsolesListing();
    void stopTitleWork();
    void stopTrophyWork();
    void stopInvitationWork();
    void updateAudioVolume();
    void resumeFromSleep();
    uint32_t getStreamShortcut() const;
    void updateStreamShortcut();
    QString getExecutable();
    void teardownSession();
    void savedPinRefused();
    void stopNatCheck();
    void rememberTypedPin();

    Settings *settings = {};
    QmlSettings *settings_qml = {};
    QmlMainWindow *window = {};
    StreamSession *session = {};
    QThread *frame_thread = {};
    QTimer *psn_reconnect_timer = {};
    QTimer *psn_auto_connect_timer = {};
    QTimer *wakeup_start_timer = {};
    QTimer *wakeup_resend_timer = {};
    int psn_reconnect_tries = 0;
    PsnConnectState psn_connect_state;
    // Before discovery_manager, which searches through it and has to stop first
    std::unique_ptr<CoreLibrary> core;
    libchiaking::platform::StopSource psn_hosts_stop;
    DiscoveryManager discovery_manager;
    QList<QString> waking_sleeping_nicknames;
    QHash<int, QmlController*> controllers;
    DisplayServer regist_dialog_server;
    // The login PIN typed for this session, saved once the stream has held with it
    QString typed_pin;
    StreamSessionConnectInfo session_info = {};
    SystemdInhibit *sleep_inhibit = {};
#ifdef Q_OS_MACOS
    MacWakeSleep *mac_wake_sleep = {};
#elif defined(Q_OS_WINDOWS)
    WindowsWakeSleep *windows_wake_sleep = {};
#endif
    bool controller_mapping_default_mapping = false;
    bool controller_mapping_altered = false;
    bool updating_psn_hosts = false;
    quint64 psn_hosts_run = 0;
    QFutureWatcher<void> psn_hosts_watcher;
    PsnQrSignIn qr_sign_in;
    libchiaking::platform::StopSource account_consoles_stop;
    QFuture<void> account_consoles_future;
    // Numbers each listing, so an answer from one that was stopped is dropped
    quint64 account_consoles_run = 0;
    // Recently played titles and starting them, which ask PSN on a worker
    QVariantMap recently_played;
    QHash<QString, std::vector<libchiaking::consoles::InstalledTitle>> recent_titles;
    qint64 recently_played_at = 0;
    libchiaking::platform::StopSource title_stop;
    QFuture<void> title_future;
    libchiaking::platform::StopSource recent_stop;
    QFuture<void> recent_future;
    // Numbers the work on this core and account, so answers from before a profile change are dropped
    quint64 title_run = 0;
    // Trophies, asked of PSN on their own worker
    std::vector<libchiaking::trophies::TrophyTitle> trophy_titles;
    libchiaking::platform::StopSource trophy_stop;
    QFuture<void> trophy_future;
    quint64 trophy_run = 0;
    // Invitations, asked of PSN on their own worker and every two minutes
    std::vector<libchiaking::consoles::GameInvitation> game_invitations;
    QVariantList shown_invitations;
    int unread_invitations = 0;
    QTimer *invitation_timer = {};
    libchiaking::platform::StopSource invitation_stop;
    QFuture<void> invitation_future;
    quint64 invitation_run = 0;
    // Joining and dismissing run apart from the polls, so a poll never refuses them
    libchiaking::platform::StopSource invitation_action_stop;
    QFuture<void> invitation_action_future;
    // Dismissals run on their own, so several can be in flight and none holds up a join
    QList<QFuture<void>> invitation_dismissals;
    QSet<QString> seen_invitations;
    QFuture<void> psn_hosts_future;
    libchiaking::platform::StopSource nat_stop;
    QFuture<void> nat_future;
    quint64 nat_run = 0;
    bool disable_zero_copy = false;
    QMutex hw_transfer_state_mutex;
    QSet<int> logged_hw_transfer_formats;
    QSet<int> logged_hw_transfer_failures;
    QAtomicInteger<int> pending_recovered_frame = 0;
    Controller *controller_mapping_controller = {};
    QMap<QString, QStringList> controller_guids_to_update = {};
    int controller_mapping_id = -1;
    QString controller_mapping_controller_guid = "";
    QString controller_mapping_controller_vid_pid = "";
    QString controller_mapping_controller_type = "";
    QMap<QString, QStringList> controller_mapping_controller_mappings = {};
    QMap<QString, QStringList> controller_mapping_applied_controller_mappings = {};
    QMap<QString, QString> controller_mapping_physical_button_mappings = {};
    QMap<QString, QString> controller_mapping_original_controller_mappings = {};
    bool controller_mapping_reset_requested = false;
    bool controller_mapping_in_progress = false;
    bool enable_analog_stick_mapping = false;
    bool resume_session = false;
    bool settings_allocd = false;
    HostMAC auto_connect_mac = {};
    QString auto_connect_nickname = "";
    QString wakeup_nickname = "";
    bool wakeup_start = false;
    QMap<QString, PsnHost> psn_hosts = {};
    QMap<QString, PsnHost> psn_nickname_hosts = {};
#ifdef CHIAKI_HAVE_WEBENGINE
    SecUaRequestInterceptor * request_interceptor = {};
#endif
};
