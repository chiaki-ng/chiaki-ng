#pragma once

#include "accountchanges.h"
#include "signinrenewal.h"
#include "streamlifecycle.h"
#include "streamsession.h"
#include "corelibrary.h"
#include "controllermapper.h"
#include <functional>
#include <memory>
#include <set>
#include "consolelist.h"
#include "consolewait.h"
#include "discoverymanager.h"
#include "qmlmainwindow.h"
#include "qmlcontroller.h"
#include "qmlsettings.h"
#include "psnqrsignin.h"
#include "updatecheck.h"
#include "partyvoice.h"
#include "psnsocial.h"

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
    // Asks it to end; what came of it is still reported
    void RequestStop() { stop.request_stop(); }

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
    Q_PROPERTY(bool restartingSession READ restartingSession NOTIFY sessionChanged)
    Q_PROPERTY(bool triesNewSettings READ triesNewSettings NOTIFY sessionChanged)
    Q_PROPERTY(QVariantMap streamProfile READ streamProfile NOTIFY sessionChanged)
    Q_PROPERTY(QList<QmlController*> controllers READ qmlControllers NOTIFY controllersChanged)
    Q_PROPERTY(bool discoveryEnabled READ discoveryEnabled WRITE setDiscoveryEnabled NOTIFY discoveryEnabledChanged)
    Q_PROPERTY(QVariantList hosts READ hosts NOTIFY hostsChanged)
    Q_PROPERTY(QVariantList hiddenHosts READ hiddenHosts NOTIFY hiddenHostsChanged)
    Q_PROPERTY(bool autoConnect READ autoConnect NOTIFY autoConnectChanged)
    Q_PROPERTY(PsnConnectState connectState READ connectState WRITE setConnectState NOTIFY connectStateChanged)
    Q_PROPERTY(quint32 controllerScanCode READ controllerScanCode CONSTANT)
    Q_PROPERTY(ControllerMapper* controllerMapper READ controllerMapper CONSTANT)
    Q_PROPERTY(QString currentControllerType READ currentControllerType NOTIFY currentControllerTypeChanged)
    Q_PROPERTY(bool controllerMappingDefaultMapping READ controllerMappingDefaultMapping NOTIFY controllerMappingDefaultMappingChanged)
    Q_PROPERTY(bool controllerMappingInProgress READ controllerMappingInProgress NOTIFY controllerMappingInProgressChanged)
    Q_PROPERTY(bool controllerMappingAltered READ controllerMappingAltered NOTIFY controllerMappingAlteredChanged)
    Q_PROPERTY(bool enableAnalogStickMapping READ enableAnalogStickMapping WRITE setEnableAnalogStickMapping NOTIFY enableAnalogStickMappingChanged)
    Q_PROPERTY(PsnQrSignIn* qrSignIn READ qrSignIn CONSTANT)
    Q_PROPERTY(UpdateCheck* updates READ updates CONSTANT)
    // Whether the sign-in opens trophies, invitations and games, which takes a QR code
    Q_PROPERTY(bool psnPagesAvailable READ psnPagesAvailable NOTIFY psnTokenChanged)
    // What was played recently on each PS5, by hardware id: name, cover, titleId and lastPlayed (ms)
    Q_PROPERTY(QVariantMap recentlyPlayed READ recentlyPlayed NOTIFY recentlyPlayedChanged)
    // The hardware id of the registered console the last stream was started with, as in hosts
    Q_PROPERTY(QString streamingMac READ streamingMac NOTIFY streamingMacChanged)
    // The game running on it when that stream started, as far as anything here knew; discovery stops meanwhile
    Q_PROPERTY(QString streamingApp READ streamingApp NOTIFY streamingMacChanged)
    // Game and party invitations from friends, newest first, and how many are unread
    Q_PROPERTY(QVariantList invitations READ invitations NOTIFY invitationsChanged)
    Q_PROPERTY(int unreadInvitations READ unreadInvitations NOTIFY invitationsChanged)
    // Party voice chat on this computer
    Q_PROPERTY(PartyVoiceChat* partyVoice READ partyVoice CONSTANT)
    // Messages and friends of the signed-in account
    Q_PROPERTY(PsnSocial *social READ socialObject CONSTANT)
    // The signed-in account: avatar, plus and tier, as far as they are known
    Q_PROPERTY(QVariantMap accountDetails READ accountDetails NOTIFY accountDetailsChanged)
    // The accounts of this profile in the order they were added: id, name, hasOnlineId, picture, inUse and state,
    // which is signedIn, idOnly or expired. Without an online ID the name is the one it got here.
    Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountsChanged)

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
    UpdateCheck *updates() { return &update_check; }
    bool psnPagesAvailable();
    QVariantMap recentlyPlayed() const { return recently_played; }
    QString streamingMac() const { return streaming_mac; }
    QString streamingApp() const { return streaming_app; }
    QVariantList invitations() const { return shown_invitations; }
    int unreadInvitations() const { return unread_invitations; }
    PartyVoiceChat *partyVoice() const { return party_voice.get(); }
    PsnSocial *socialObject() { return &social; }
    QVariantMap accountDetails() const { return account_details; }
    QVariantList accounts() const;
    QList<QmlController*> qmlControllers() const;

    bool discoveryEnabled() const;
    void setDiscoveryEnabled(bool enabled);
    void refreshAuth();

    PsnConnectState connectState() const;
    void setConnectState(PsnConnectState connect_state);
    QVariantList hosts() const;

    QVariantList hiddenHosts() const;

    quint32 controllerScanCode() const { return controller_scan_code; }
    ControllerMapper *controllerMapper() { return &controller_mapper; }

    QString currentControllerType() const { return controller_mapping_controller_type; }

    void controllerMappingChangeButton(QString button);
    void controllerMappingEdited();
    void controllerMappingSave();
    void restoreOriginalControllerMapping();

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
    // Closes the app without asking, once a running stream has ended
    void leaveApp();

    bool zeroCopy()        { return !disable_zero_copy; };
    void disableZeroCopy() { disable_zero_copy = true; };
    void enableZeroCopy()  { disable_zero_copy = false; };

    // Consoles go by the id hosts gives them, which stays theirs however the list changes
    Q_INVOKABLE void deleteHost(const QString &id);
    Q_INVOKABLE void wakeUpHost(const QString &id);
    // For the registered console with this hardware id, or a new one when it is empty
    Q_INVOKABLE void addManualHost(const QString &mac, const QString &address);
    // Ends the registration that is running, which then answers its callback
    Q_INVOKABLE void stopRegistration();
    Q_INVOKABLE void hideHost(const QString &mac_string, const QString &host_nickname);
    Q_INVOKABLE void unhideHost(const QString &mac_string);
    Q_INVOKABLE bool registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback);
    // over_internet plays through PSN even when the console is nearby
    Q_INVOKABLE void connectToHost(const QString &id, bool over_internet = false);
    // Streams from a registered console wherever it is, waiting for it to be found; route is local, remote or empty for either
    Q_INVOKABLE void streamConsole(const QString &mac, const QString &route = QString());
    // As streamConsole, for the command line: it goes before a console set to connect at launch
    void launchConsole(const HostMAC &mac, const LaunchOptions &options);
    // For the console set to connect at launch, when nothing else was asked for
    void useAccountOfSetConsole();
    // A chiaki-ng:// link from outside: checked here, then asked about by streamLinkRequested
    void openLink(const QString &text);
    Q_INVOKABLE void stopSession(bool sleep);
    // Streams from the same console again with the settings as they are now, ending a running stream first
    // With changes, a list of {setting, value}, these are tried first and saved once a stream has connected with them
    Q_INVOKABLE void restartSession(const QVariantList &changes = {});
    Q_INVOKABLE void restartWithSavedSettings();
    // The player is done with the failure screen
    Q_INVOKABLE void dismissStreamMessage();
    // Whether an ended session is about to be followed by another, after a restart or sleep
    bool restartingSession() const { return lifecycle.StreamsAgain(); }
    // Whether the last start used settings that aren't saved yet
    bool triesNewSettings() const { return lifecycle.TriesNewSettings(); }
    bool keepsStreamWindow() const { return lifecycle.KeepsWindow(); }
    void setQuitsAfterStream(bool quits) { lifecycle.SetQuitsAfterStream(quits); }
    // Which of the video settings the stream uses: {ps5, remote}
    QVariantMap streamProfile() const;
    Q_INVOKABLE void sessionGoHome();
    Q_INVOKABLE void enterPin(const QString &pin);
    Q_INVOKABLE QUrl psnLoginUrl() const;
    Q_INVOKABLE bool checkPsnRedirectURL(const QUrl &url) const;
    Q_INVOKABLE bool handlePsnLoginRedirect(const QUrl &url);
    Q_INVOKABLE void stopAutoConnect();
    Q_INVOKABLE void setConsolePin(const QString &id, const QString &console_pin);
    Q_INVOKABLE void forgetConsolePin(const QString &mac);
    // The address a registered console was added with; an empty one removes it, false when it can't be used
    Q_INVOKABLE QString consoleAddress(const QString &mac) const;
    Q_INVOKABLE bool setConsoleAddress(const QString &mac, const QString &address);
    Q_INVOKABLE QString openPsnLink();
    Q_INVOKABLE QString openPlaceboOptionsLink();
    Q_INVOKABLE void initPsnAuth(const QUrl &url, const QJSValue &callback);
    Q_INVOKABLE void psnCancel(bool stop_thread);
    Q_INVOKABLE void refreshPsnToken();
    Q_INVOKABLE void beginControllerMapping(bool reset_mapping);
    // The next controller that is pressed shows a player's own buttons, by seat from 0 for player one
    Q_INVOKABLE void beginPlayerMapping(int seat);
    // A player's own buttons in a stream, on the controller they play with
    Q_INVOKABLE bool mapPlayerButtons(int seat, const QString &vidpid);
    Q_INVOKABLE void creatingControllerMapping(bool creating_controller_mapping);
    Q_INVOKABLE void controllerMappingReset();
    Q_INVOKABLE void controllerMappingQuit();
    Q_INVOKABLE void controllerMappingApply();
    Q_INVOKABLE void autoRegister();
    // Starts signing in to PSN with a QR code, shown through qrSignIn; adding when it is for another account
    Q_INVOKABLE void startQrSignIn(bool adding = false);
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
    // Starts a recently played title on a PS5, then streams from it
    Q_INVOKABLE void continueTitle(const QString &mac, const QString &titleId, bool over_internet = false);
    // Asks PSN again for invitations; also done as one arrives, and every two minutes while nothing would tell
    Q_INVOKABLE void loadInvitations();
    // Has the PS5 with this hardware id join an invitation, then streams from it for a game
    Q_INVOKABLE void joinInvitation(const QString &key, const QString &mac);
    Q_INVOKABLE void dismissInvitation(const QString &key);
    Q_INVOKABLE void dismissAllInvitations();
    // Asks PSN for the avatar and the PlayStation Plus tier, answered through accountDetails
    Q_INVOKABLE void loadAccountDetails();
    // Has the PS5 with this hardware id join the party of the voice chat that runs here, which then moves there.
    // Told with invitationJoinProgress, with the party's id as its key
    Q_INVOKABLE void movePartyVoice(const QString &mac);
    // The invitations were seen, so the badge counts only ones that arrive later
    Q_INVOKABLE void markInvitationsSeen();
    // Signs the account in use out: the core drops it, and its games, trophies and invitations go with it
    // Empty for a sign-in whose account isn't known
    Q_INVOKABLE void signOut(const QString &id);
    // Changes to another account of this profile; false with an error shown while something needs the one in use
    Q_INVOKABLE bool useAccount(const QString &id);
    // The answer to otherAccountRequested: changes to the account and streams from the console
    Q_INVOKABLE void playWithAccount(const QString &id, const QString &console);
    // An account that only registers consoles with a PIN and never signs in
    Q_INVOKABLE bool addAccountById(const QString &id, const QString &name);
    // What an account without a known online ID is called here; empty takes the name away
    Q_INVOKABLE void nameAccount(const QString &id, const QString &name);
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
    // CoreLibrary::PsnUser() is another one now, or none. What was asked for the one before is dropped already.
    void accountInUseChanged();
    // The account in use isn't paired with this console, and the one with this id is
    void otherAccountRequested(const QString &accountId, const QString &accountName, const QString &mac, const QString &name, const QString &host, bool ps5, const QString &duid);
    void autoConnectChanged();
    void wakeupStartInitiated();
    // Nothing needs the window as the stream had it any more
    void streamWindowReleased();
    void quitRequested();
    void wakeupStartFailed();
    void windowTypeUpdated(WindowType type);

    void error(const QString &title, const QString &text);
    void sessionError(const QString &title, const QString &text);
    // incorrect when the console refused the last one
    void sessionPinDialogRequested(bool incorrect);
    void natTypeChecked(const QString &result);
    // How asking for the account's consoles went, and how many PS5s it has
    void psnHostsRefreshed(bool answered, int count);
    void sessionStopDialogRequested();
    void registDialogRequested(const QString &host, bool ps5, const QString &duid);
    // Each console has duid, name, ps5, remotePlayEnabled and registered; error is empty unless listing failed
    void accountConsolesListed(bool ps5, const QVariantList &consoles, const QString &error);
    void recentlyPlayedChanged();
    void streamingMacChanged();
    void invitationsChanged();
    void accountDetailsChanged();
    // A link asks to stream from this registered console; nothing starts until the user says so
    void streamLinkRequested(const QString &name, const QString &mac, const QString &route);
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
        bool discovered = false;

        PsnHost psn_host;
        QString duid;
        RegisteredHost registered_host;
        bool registered = false;

        QString GetHostAddr() const { return discovered ? discovery_host.host_addr : manual_host.GetHost(); }
        bool IsPS5() const { return discovered ? discovery_host.ps5 :
            (registered ? chiaki_target_is_ps5(registered_host.GetTarget()) : true); }
    };

    QList<LibraryConsole> libraryConsoles(const QList<DiscoveryHost> &discovered) const;
    DisplayServer displayServer(const QString &id) const;
    bool connectTo(DisplayServer server, bool over_internet, const LaunchOptions &options = {});
    void cancelRegistrations();
    std::shared_ptr<libchiaking::consoles::Console> consoleToRegister(const QString &host, bool broadcast, libchiaking::consoles::Generation generation) const;
    bool sendWakeup(const DisplayServer &server);
    bool sendWakeup(const QString &host, const QByteArray &regist_key);
    void updateControllers();
    // Which of them may use the menus while several play
    void updateNavigators();
    void updateControllerMappings();
    void applyControllerMappingsAgain();
    void updateDiscoveryHosts();
    void updatePsnHosts();
    void updatePsnHostsThread(CoreLibrary *library, quint64 run, libchiaking::platform::StopToken stop);
    void forgetAccount();
    // Opens the profile that the settings name now
    void openProfile();
    void joinOnConsole(const QString &key, bool party, const QString &mac);
    void followAccounts();
    void tellSignInChanged();
    // What needs the account in use right now, or nothing; the sign-in that is done itself doesn't count
    AccountChanges::Busy accountBusy() const;
    AccountChanges *account_changes = nullptr;
    QList<AccountWork> accountWork();
    void stopPsnHostsUpdate();
    void listAccountConsolesThread(CoreLibrary *library, bool ps5, quint64 run, libchiaking::platform::StopToken stop);
    void stopAccountConsolesListing();
    void stopTitleWork();
    void stopTrophyWork();
    void stopInvitationWork();
    void stopAccountWork();
    void forgetAccountDetails();
    void startStream(const ConsoleWait::Request &request);
    void connectNearby();
    void connectOverInternet();
    void waitGaveUp();
    void endWait();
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
    QTimer *wakeup_start_timer = {};
    QTimer *wakeup_resend_timer = {};
    PsnConnectState psn_connect_state;
    // Before discovery_manager, which searches through it and has to stop first
    std::unique_ptr<CoreLibrary> core;
    std::shared_ptr<SharedSound> shared_sound = std::make_shared<SharedSound>();
    std::unique_ptr<PartyVoiceChat> party_voice;
    // Once the voice chat has left
    bool opens_profile = false;
    // Quits once the voice chat has left
    bool leaves_app = false;
    // After the core, which its calls run on
    PsnSocial social;
    void updateSocial();
    // Friends are invited to the party whose voice chat runs here
    void followParty();
    void connectAlerts();
    void loadAlertSettings();
    void countUnreadInvitations();
    PsnGameInvite::Game streamedGame() const;
    libchiaking::platform::StopSource psn_hosts_stop;
    DiscoveryManager discovery_manager;
    WakingConsoles waking_consoles;
    ConsoleWait console_wait;
    // Looking for consoles was off, and is on only for the wait
    bool discovery_for_wait = false;
    QHash<int, QmlController*> controllers;
    DisplayServer regist_dialog_server;
    // The login PIN typed for this session, saved once the stream has held with it
    QString typed_pin;
    StreamSessionConnectInfo session_info = {};
    void startAgain();
    // Streams again after sleep, once the network is back when that is needed
    void resumeStream();
    // Asks PlayStation for a new sign-in and saves it; false when nobody is signed in
    bool renewSignIn(quint64 account, const SignInRenewal::Answer &answer);
    void renewalFailed(const QString &title);
    // Why the last renewal failed
    bool sign_in_expired = false;
    // Whose sign-in a stream waits for, or 0 for the account in use
    quint64 renewed_account = 0;
    SignInRenewal sign_in_renewal{[this](const SignInRenewal::Answer &answer) {
        return renewSignIn(renewed_account ? renewed_account : settings->Accounts().InUse(), answer);
    }};
    bool canRestart() const;
    void endForRestart();
    void resumeFailed();
    void clearWakeupWait();
    // Closes the app then, if it waits for a message to be read
    void quitAfter(int ms);
    StreamLifecycle lifecycle;
    QTimer *quit_timer = {};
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
    UpdateCheck update_check;
    libchiaking::platform::StopSource account_consoles_stop;
    QFuture<void> account_consoles_future;
    // Numbers each listing, so an answer from one that was stopped is dropped
    quint64 account_consoles_run = 0;
    // Recently played titles and starting them, which ask PSN on a worker
    QVariantMap recently_played;
    QString streaming_mac;
    QString streaming_app;
    // The recently played game just started on the console, for the stream that follows
    QString launched_title;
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
    // The account's details, asked of PSN on their own worker
    QVariantMap account_details;
    libchiaking::platform::StopSource account_stop;
    QFuture<void> account_future;
    quint64 account_run = 0;
    // Invitations, asked of PSN on their own worker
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
    // One arrived while they were being asked for
    bool invitations_wanted = false;
    // PSN may still list these for a while
    std::set<std::string> dismissed_notifications;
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
    bool controller_mapping_swapped = false;
    QMap<QString, QStringList> controller_mapping_applied_controller_mappings = {};
    ControllerMapper controller_mapper;
    QMap<QString, QString> controller_mapping_original_controller_mappings = {};
    bool controller_mapping_reset_requested = false;
    // Whose own buttons the mapper shows, or -1 for the controller's
    int controller_mapping_seat = -1;
    // What that player's buttons were when last saved, which the controller's buttons press outside the stream
    QMap<QString, QStringList> player_mapping_saved;
    // SDL's names of the controller's buttons that were held, to tell a new press
    QStringList player_mapping_held;
    bool player_mapping_wanted = false;
    QStringList PlayerMappingHeld() const;
    bool controller_mapping_in_progress = false;
    bool enable_analog_stick_mapping = false;
    bool settings_allocd = false;
    HostMAC wakeup_mac = {};
    bool wakeup_start = false;
    // The account's consoles as PSN lists them, with those that can't be played
    QList<PsnHost> psn_hosts;
#ifdef CHIAKI_HAVE_WEBENGINE
    SecUaRequestInterceptor * request_interceptor = {};
#endif
};
