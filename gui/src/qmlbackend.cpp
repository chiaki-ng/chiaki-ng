#include "partyvoicecore.h"
#include "partyvoicestream.h"
#include "qmlbackend.h"
#include "appversion.h"
#include "playerbuttons.h"
#include "invitationlist.h"
#include "keepuntil.h"
#include "consolelist.h"
#include "qmlsettings.h"
#include "qmlmainwindow.h"
#include "streamsession.h"
#include "controllermanager.h"
#include "psnaccountid.h"
#include "psntoken.h"
#include "systemdinhibit.h"

#include <QCoreApplication>
#include <QThread>

#ifdef Q_OS_MACOS
#include "macWakeSleep.h"
#elif defined(Q_OS_WINDOWS)
#include "windowsWakeSleep.h"
#endif
#if CHIAKI_GUI_ENABLE_STEAM_SHORTCUT
#include "steamtools.h"
#endif

#ifdef CHIAKI_HAVE_WEBENGINE
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QWebEngineClientHints>
#endif
#include <QWebEngineCookieStore>
#endif
#include <QUrlQuery>
#include <QMetaObject>
#include <QtGlobal>
#include <QGuiApplication>
#include <QPixmap>
#include <QImageReader>
#include <QProcessEnvironment>
#include <QDesktopServices>
#include <QtConcurrent>
#include <QTimer>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include <libavutil/pixfmt.h>
}

static bool detailedVerboseTelemetryEnabled()
{
    return qEnvironmentVariableIntValue("CHIAKI_VERBOSE_LOG_NOISE") == 1;
}

#define CHIAKI_NOISY_DEBUG() if (!detailedVerboseTelemetryEnabled()) {} else qCDebug(chiakiGui)
// How long the app waits for a voice chat to end when it has to close
#define VOICE_LEAVE_WAIT_MS 2000
#define LOGIN_PIN_HOLD_MS 5000

static void logDecoderDeliveryStats(qint64 now_us, int32_t frames_lost, bool recovered)
{
    static qint64 last_sample_us = 0;
    static qint64 last_log_us = 0;
    static qint64 min_interval_us = 0;
    static qint64 max_interval_us = 0;
    static qint64 sum_interval_us = 0;
    static int samples = 0;
    static int lost_samples = 0;
    static int recovered_samples = 0;

    if (frames_lost > 0)
        lost_samples += frames_lost;
    if (recovered)
        recovered_samples++;

    if (last_sample_us != 0) {
        const qint64 interval_us = now_us - last_sample_us;
        if (min_interval_us == 0 || interval_us < min_interval_us)
            min_interval_us = interval_us;
        if (interval_us > max_interval_us)
            max_interval_us = interval_us;
        sum_interval_us += interval_us;
        samples++;
    }
    last_sample_us = now_us;

    if (last_log_us == 0)
        last_log_us = now_us;
    else if (now_us - last_log_us >= 1000000 && samples > 0) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] arrival interval_us_min=" << min_interval_us
            << " interval_us_max=" << max_interval_us
            << " interval_us_avg=" << (sum_interval_us / samples)
            << " frames_lost=" << lost_samples
            << " recovered=" << recovered_samples
            << " samples=" << samples;
        last_log_us = now_us;
        min_interval_us = 0;
        max_interval_us = 0;
        sum_interval_us = 0;
        samples = 0;
        lost_samples = 0;
        recovered_samples = 0;
    }
}

static void logDecoderHandoffStats(qint64 now_us, qint64 handoff_us, double pts)
{
    static qint64 last_log_us = 0;
    static qint64 min_handoff_us = 0;
    static qint64 max_handoff_us = 0;
    static qint64 sum_handoff_us = 0;
    static int samples = 0;

    if (handoff_us < 0)
        handoff_us = 0;
    if (handoff_us >= 12000) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] handoff_outlier_us=" << handoff_us
            << " pts=" << pts;
    }
    if (min_handoff_us == 0 || handoff_us < min_handoff_us)
        min_handoff_us = handoff_us;
    if (handoff_us > max_handoff_us)
        max_handoff_us = handoff_us;
    sum_handoff_us += handoff_us;
    samples++;

    if (last_log_us == 0)
        last_log_us = now_us;
    else if (now_us - last_log_us >= 1000000 && samples > 0) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] handoff_us_min=" << min_handoff_us
            << " handoff_us_max=" << max_handoff_us
            << " handoff_us_avg=" << (sum_handoff_us / samples)
            << " pts=" << pts
            << " samples=" << samples;
        last_log_us = now_us;
        min_handoff_us = 0;
        max_handoff_us = 0;
        sum_handoff_us = 0;
        samples = 0;
    }
}

static void logDecoderFramePtsStats(qint64 now_us, double pts, float duration)
{
    static qint64 last_log_us = 0;
    static double last_pts = -1.0;
    static qint64 min_interval_us = 0;
    static qint64 max_interval_us = 0;
    static qint64 sum_interval_us = 0;
    static qint64 min_duration_us = 0;
    static qint64 max_duration_us = 0;
    static qint64 sum_duration_us = 0;
    static int samples = 0;

    if (last_pts >= 0.0) {
        const qint64 interval_us = static_cast<qint64>((pts - last_pts) * 1000000.0 + 0.5);
        if (min_interval_us == 0 || interval_us < min_interval_us)
            min_interval_us = interval_us;
        if (interval_us > max_interval_us)
            max_interval_us = interval_us;
        sum_interval_us += interval_us;
        samples++;
    }
    last_pts = pts;

    const qint64 duration_us = static_cast<qint64>(duration * 1000000.0 + 0.5);
    if (min_duration_us == 0 || duration_us < min_duration_us)
        min_duration_us = duration_us;
    if (duration_us > max_duration_us)
        max_duration_us = duration_us;
    sum_duration_us += duration_us;

    if (last_log_us == 0)
        last_log_us = now_us;
    else if (now_us - last_log_us >= 1000000 && samples > 0) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] pts interval_us_min=" << min_interval_us
            << " interval_us_max=" << max_interval_us
            << " interval_us_avg=" << (sum_interval_us / samples)
            << " duration_us_min=" << min_duration_us
            << " duration_us_max=" << max_duration_us
            << " duration_us_avg=" << (sum_duration_us / samples)
            << " samples=" << samples;
        last_log_us = now_us;
        min_interval_us = 0;
        max_interval_us = 0;
        sum_interval_us = 0;
        min_duration_us = 0;
        max_duration_us = 0;
        sum_duration_us = 0;
        samples = 0;
    }
}

static inline bool frame_has_planes(const AVFrame *frame)
{
    if (!frame)
        return false;
    if (frame->hw_frames_ctx)
        return true; // zero copy frames still map via hw context
    const int planes = av_pix_fmt_count_planes(static_cast<AVPixelFormat>(frame->format));
    return frame->data[0] && planes > 0;
}

static bool frame_can_use_direct_render(const AVFrame *frame, bool use_opengl_renderer)
{
    if (!frame || !frame->hw_frames_ctx)
        return true;

    switch (frame->format) {
    case AV_PIX_FMT_VULKAN:
        return true;
#ifdef Q_OS_LINUX
    case AV_PIX_FMT_VAAPI:
        return !use_opengl_renderer;
#endif
    default:
        return false;
    }
}

#define PSN_DEVICES_TRIES 2
#define WAKEUP_WAIT_SECONDS 25
// A wakeup is one UDP packet, so it is resent this often while a session waits for the console to wake
#define WAKEUP_RESEND_MS 1000
static QMutex chiaki_log_mutex;
static ChiakiLog *chiaki_log_ctx = nullptr;
static QtMessageHandler qt_msg_handler = nullptr;

static void msg_handler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    QMutexLocker lock(&chiaki_log_mutex);
    if (!chiaki_log_ctx) {
        qt_msg_handler(type, context, msg);
        return;
    }
    ChiakiLogLevel chiaki_level;
    switch (type) {
    case QtDebugMsg:
        chiaki_level = CHIAKI_LOG_DEBUG;
        break;
    case QtInfoMsg:
        chiaki_level = CHIAKI_LOG_INFO;
        break;
    case QtWarningMsg:
        chiaki_level = CHIAKI_LOG_WARNING;
        break;
    case QtCriticalMsg:
        chiaki_level = CHIAKI_LOG_ERROR;
        break;
    case QtFatalMsg:
        chiaki_level = CHIAKI_LOG_ERROR;
        break;
    }
    chiaki_log(chiaki_log_ctx, chiaki_level, "%s", qPrintable(msg));
}

using libchiaking::AccountId;
namespace consoles = libchiaking::consoles;
namespace platform = libchiaking::platform;
namespace users = libchiaking::users;

namespace {

QString pairingStepString(consoles::PairingStep step)
{
    switch (step) {
    case consoles::PairingStep::starting:
        return QCoreApplication::translate("Registration", "Starting registration");
    case consoles::PairingStep::opening_account_session:
        return QCoreApplication::translate("Registration", "Opening a PSN session");
    case consoles::PairingStep::waking_console:
        return QCoreApplication::translate("Registration", "Waking the console");
    case consoles::PairingStep::reaching_console:
        return QCoreApplication::translate("Registration", "Reaching the console");
    case consoles::PairingStep::sending_request:
        return QCoreApplication::translate("Registration", "Sending the registration request");
    case consoles::PairingStep::waiting_for_answer:
        return QCoreApplication::translate("Registration", "Waiting for the console's answer");
    case consoles::PairingStep::saving:
        return QCoreApplication::translate("Registration", "Saving the registration");
    }
    return {};
}

QString pairingFailureString(const consoles::PairingFailure &failure)
{
    using Reason = consoles::PairingFailure::Reason;
    switch (failure.reason) {
    case Reason::address_not_for_generation:
        return QCoreApplication::translate("Registration", "This address can't reach that kind of console");
    case Reason::unreachable:
        return QCoreApplication::translate("Registration", "The console could not be reached");
    case Reason::refused:
        return QCoreApplication::translate("Registration", "The console refused the registration. Check the PIN and the PSN account");
    case Reason::unreadable_reply:
    case Reason::malformed:
        return QCoreApplication::translate("Registration", "The console's answer could not be read");
    case Reason::timed_out:
        return QCoreApplication::translate("Registration", "The console did not answer in time");
    case Reason::cancelled:
        return QCoreApplication::translate("Registration", "Registration cancelled");
    case Reason::busy:
        return QCoreApplication::translate("Registration", "Another registration is running");
    case Reason::not_saved:
        return QCoreApplication::translate("Registration", "The registration could not be saved");
    case Reason::remote_play_disabled:
        return QCoreApplication::translate("Registration", "Remote Play is turned off on the console");
    case Reason::internet_pairing_missing:
    case Reason::not_available:
        return QCoreApplication::translate("Registration", "Registration is not available");
    case Reason::unanswered:
        return QCoreApplication::translate("Registration", "PSN did not answer");
    case Reason::needs_online_id:
        return QCoreApplication::translate("Registration", "A PS4 below system software 7.0 can only be registered while signed in to PSN");
    case Reason::session_playing:
        return QCoreApplication::translate("Registration", "A session is running");
    }
    return QCoreApplication::translate("Registration", "Registration failed");
}

}

class QmlRegist::Steps final : public consoles::PairingWatcher
{
public:
    explicit Steps(QmlRegist *regist) : regist(regist) {}

    void on_progress(const consoles::PairingProgress &progress) override
    {
        QMetaObject::invokeMethod(regist, [regist = regist, step = pairingStepString(progress.step)] {
            emit regist->log(step);
        }, Qt::QueuedConnection);
    }

private:
    QmlRegist *regist;
};

QmlRegist::QmlRegist(Pairing pairing, QObject *parent)
    : QObject(parent)
{
    thread = QThread::create([this, pairing = std::move(pairing), token = stop.token()] {
        Steps steps(this);
        QString failure;
        const auto console = pairing(steps, token, failure);
        QMetaObject::invokeMethod(this, [this, console, failure] {
            if (console) {
                emit success(CoreLibrary::MacOf(*console));
            } else {
                emit failed(failure);
            }
            deleteLater();
        }, Qt::QueuedConnection);
    });
    thread->setObjectName("regist");
    thread->start();
}

QmlRegist::~QmlRegist()
{
    stop.request_stop();
    thread->wait();
    delete thread;
}

void QmlRegist::Cancel()
{
    stop.request_stop();
    thread->wait();
    emit failed(QCoreApplication::translate("Registration", "Registration cancelled"));
    delete this;
}

QmlBackend::QmlBackend(Settings *settings, QmlMainWindow *window)
    : QObject(window)
    , settings(settings)
    , settings_qml(new QmlSettings(settings, this))
    , window(window)
    , party_voice(MakePartyVoice([this] { return core.get(); }, [this] { return this->settings; }, shared_sound))
{
    connect(party_voice.get(), &PartyVoiceChat::Changed, this, &QmlBackend::followParty);
    qt_msg_handler = qInstallMessageHandler(msg_handler);
    qCInfo(chiakiGui).noquote() << AppStartedLine();

    const char *uri = "org.streetpea.chiaking";
    qmlRegisterSingletonInstance(uri, 1, 0, "Chiaki", this);
    qmlRegisterUncreatableType<QmlMainWindow>(uri, 1, 0, "ChiakiWindow", {});
    qmlRegisterUncreatableType<QmlSettings>(uri, 1, 0, "ChiakiSettings", {});
    qmlRegisterUncreatableType<StreamSession>(uri, 1, 0, "ChiakiSession", {});
    qmlRegisterUncreatableType<StreamPlayers>(uri, 1, 0, "ChiakiPlayers", {});
    connect(this, &QmlBackend::sessionChanged, this, &QmlBackend::updateNavigators);
    qmlRegisterUncreatableType<PsnQrSignIn>(uri, 1, 0, "ChiakiQrSignIn", {});
    qmlRegisterUncreatableType<UpdateCheck>(uri, 1, 0, "ChiakiUpdateCheck", {});
    qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/Theme.qml")), uri, 1, 0, "Theme");
    connectAlerts();
    // The core saved the account to Settings before saying so: tell the screens and list its consoles
    connect(&qr_sign_in, &PsnQrSignIn::signedIn, this, [this](const QString &online_id, const QString &account_id) { account_changes->SignedIn(SavedAccounts::IdOf(account_id), online_id); });

    QObject *frame_obj = new QObject();
    frame_thread = new QThread(frame_obj);
    frame_thread->setObjectName("frame");
    frame_thread->start();
    frame_obj->moveToThread(frame_thread);

    connect(&psn_hosts_watcher, &QFutureWatcher<void>::finished, [this]{ this->updating_psn_hosts = false; });

    setConnectState(PsnConnectState::NotStarted);
    connect(settings_qml, &QmlSettings::audioVolumeChanged, this, &QmlBackend::updateAudioVolume);
    connect(settings_qml, &QmlSettings::placeboChanged, window, &QmlMainWindow::updatePlacebo);
    connect(settings_qml, &QmlSettings::framePacingChanged, window, [this, window] { window->setFramePacing(settings_qml->framePacing()); });
        connect(settings_qml,
            &QmlSettings::vSyncEnabledChanged,
            window,
            &QmlMainWindow::updateVSync,
            Qt::QueuedConnection);
    connect(settings_qml,
            &QmlSettings::vulkanDeferredSwapChanged,
            window,
            &QmlMainWindow::updateVulkanDeferredSwap,
            Qt::QueuedConnection);
    connect(settings_qml, &QmlSettings::streamMenuEnabledChanged, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut1Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut2Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut3Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut4Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hiddenHostsChanged);
    connect(settings, &Settings::ManualHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::CurrentProfileChanged, this, &QmlBackend::profileChanged);
    connect(&discovery_manager, &DiscoveryManager::HostsUpdated, this, &QmlBackend::updateDiscoveryHosts);
    core = std::make_unique<CoreLibrary>(settings);
    followAccounts();
    party_voice->SetAvailable(core->IsOpen() && core->Chiaki().party_voice().available());
    connect(this, &QmlBackend::sessionChanged, this, [this] {
        social.SetStreaming(session != nullptr);
        social.Game()->SetGame(session ? std::optional(streamedGame()) : std::nullopt);
    });
    loadAlertSettings();
    updateSocial();
    discovery_manager.SetCore(core.get());
    discovery_manager.SetSettings(settings);
    setDiscoveryEnabled(true);
    // Before SDL starts, as it reads most controllers' buttons only then
    ControllerManager::SetButtonsByPos(settings->GetButtonsByPosition());
    connect(settings_qml, &QmlSettings::buttonsByPositionChanged, this, [this] { ControllerManager::SetButtonsByPos(this->settings->GetButtonsByPosition()); });
    connect(ControllerManager::GetInstance(), &ControllerManager::AvailableControllersUpdated, this, &QmlBackend::updateControllers);
    // Ctrl+C or a terminate signal leaves as the app does when it quits: out of a voice chat and a stream first,
    // without asking anything
    connect(ControllerManager::GetInstance(), &ControllerManager::QuitRequested, this, &QmlBackend::leaveApp);
    connect(settings_qml, &QmlSettings::allowJoystickBackgroundEventsChanged, this, &QmlBackend::setAllowJoystickBackgroundEvents);
    connect(window, &QmlMainWindow::activeChanged, this, &QmlBackend::setIsAppActive);
    // With OpenGL the stream menu is a window of its own, and only it hears that it lost the focus
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this, &QmlBackend::setIsAppActive);
    connect(this, &QmlBackend::sessionChanged, this, &QmlBackend::setIsAppActive);
    setAllowJoystickBackgroundEvents();
    setIsAppActive();
    ControllerManager::GetInstance()->SetIsAppActive(window->isActive());
    connect(&controller_mapper, &ControllerMapper::mappingChanged, this, &QmlBackend::controllerMappingEdited);
    connect(&controller_mapper, &ControllerMapper::saveWanted, this, &QmlBackend::controllerMappingSave);
    controller_mapper.SetInputHeld([this](const QString &input) {
        if(controller_mapping_seat >= 0)
            return player_mapping_held.contains(input.mid(PlayerButtons::MapperInput({}).size()));
        return controller_mapping_controller && controller_mapping_controller->IsInputHeld(input);
    });
    connect(&controller_mapper, &ControllerMapper::inputWanted, this, [this](bool wanted) {
        // A player's buttons are the controller's, as SDL names them, and not its own numbers
        if(controller_mapping_seat >= 0)
            player_mapping_wanted = wanted;
        else if(controller_mapping_controller)
            controller_mapping_controller->IsUpdatingMappingButton(wanted);
    });
    connect(&controller_mapper, &ControllerMapper::busyChanged, this, [this] {
        // One controller can show up as two devices
        for(QmlController *controller : std::as_const(controllers))
            controller->setMuted(controller_mapper.Busy() && controller->GetVIDPID() == controller_mapping_controller_vid_pid);
    });
    updateControllers();
    updateControllerMappings();
    connect(settings, &Settings::ControllerMappingsUpdated, this, &QmlBackend::updateControllerMappings);
    connect(this, &QmlBackend::controllersChanged, this, &QmlBackend::updateControllerMappings);
    connect(&waking_consoles, &WakingConsoles::changed, this, &QmlBackend::hostsChanged);
    connect(&console_wait, &ConsoleWait::tryInternet, this, &QmlBackend::connectOverInternet);
    connect(&console_wait, &ConsoleWait::gaveUp, this, &QmlBackend::waitGaveUp);
    console_wait.StartSet(settings->GetAutoConnectHost().GetServerMAC());
    wakeup_start_timer = new QTimer(this);
    wakeup_start_timer->setSingleShot(true);
    wakeup_resend_timer = new QTimer(this);
    wakeup_resend_timer->setInterval(WAKEUP_RESEND_MS);
    quit_timer = new QTimer(this);
    quit_timer->setSingleShot(true);
    connect(quit_timer, &QTimer::timeout, this, &QmlBackend::dismissStreamMessage);
    connect(wakeup_start_timer, &QTimer::timeout, this, [this]
    {
        emit wakeupStartFailed();
    });
    connect(wakeup_resend_timer, &QTimer::timeout, this, [this]
    {
        // stop once the console woke up, the wait was cancelled or it timed out
        if(!wakeup_start || !wakeup_start_timer->isActive())
        {
            wakeup_resend_timer->stop();
            return;
        }
        // the console this session is waiting for, not whichever was woken last
        if(session_info.host.isEmpty())
            return;
        try {
            discovery_manager.SendWakeup(session_info.host, session_info.regist_key);
        } catch (const Exception &e) {
            qCWarning(chiakiGui) << "Failed to resend Wakeup packet:" << e.what();
        }
    });
    sleep_inhibit = new SystemdInhibit(QGuiApplication::applicationName(), tr("Remote Play session"), "sleep", "delay", this);
    connect(sleep_inhibit, &SystemdInhibit::sleep, this, &QmlBackend::goToSleep);
    connect(sleep_inhibit, &SystemdInhibit::resume, this, &QmlBackend::resumeFromSleep);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, sleep_inhibit, &SystemdInhibit::simulateUserActivity);
#ifdef Q_OS_MACOS
    mac_wake_sleep = new MacWakeSleep(this);
    connect(mac_wake_sleep, &MacWakeSleep::wokeUp, this, &QmlBackend::resumeFromSleep);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, mac_wake_sleep, &MacWakeSleep::simulateUserActivity);
#elif defined(Q_OS_WINDOWS)
    windows_wake_sleep = new WindowsWakeSleep(this);
    connect(windows_wake_sleep, &WindowsWakeSleep::wokeUp, this, &QmlBackend::resumeFromSleep);
    connect(windows_wake_sleep, &WindowsWakeSleep::sleeping, this, &QmlBackend::goToSleep);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, windows_wake_sleep, &WindowsWakeSleep::simulateUserActivity);
#endif
    refreshPsnToken();
}

bool QmlBackend::prepareFrameForPresentation(VideoDecoderFrame &frame, bool use_opengl_renderer)
{
    if (!frame.frame)
        return false;

    if (frame.frame->format == AV_PIX_FMT_NONE)
        return false;

    if (!frame.frame->hw_frames_ctx)
        return frame_has_planes(frame.frame);

    const bool direct_render = !disable_zero_copy && frame_can_use_direct_render(frame.frame, use_opengl_renderer);
    if (direct_render)
        return frame_has_planes(frame.frame);

    const int format = frame.frame->format;
    {
        QMutexLocker locker(&hw_transfer_state_mutex);
        if (!logged_hw_transfer_formats.contains(format)) {
            logged_hw_transfer_formats.insert(format);
            const char *format_name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(format));
            qCInfo(chiakiGui) << "Transferring hardware-decoded frames to software for presentation:"
                              << (format_name ? format_name : "unknown");
        }
    }

    AVFrame *sw_frame = av_frame_alloc();
    if (!sw_frame)
        return false;

    if (av_hwframe_transfer_data(sw_frame, frame.frame, 0) < 0) {
        bool should_log_failure = false;
        {
            QMutexLocker locker(&hw_transfer_state_mutex);
            if (!logged_hw_transfer_failures.contains(format)) {
                logged_hw_transfer_failures.insert(format);
                should_log_failure = true;
            }
        }
        if (should_log_failure) {
            const char *format_name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(format));
            qCWarning(chiakiGui) << "Failed to transfer hardware frame for presentation:"
                                 << (format_name ? format_name : "unknown");
        }
        av_frame_free(&sw_frame);
        return false;
    }

    av_frame_copy_props(sw_frame, frame.frame);
    av_frame_free(&frame.frame);
    frame.frame = sw_frame;
    return frame_has_planes(frame.frame);
}

QmlBackend::~QmlBackend()
{
    teardownSession();
    // Children outlive members, but what runs on the core has to end before it closes
    // Told to stop first and waited for last, as a call needs up to a second to notice
    social.SignOut();
    party_voice->FinishNow();
    // An account that signs out while the voice chat leaves is still signed out
    account_changes->FinishSignOuts();
    stopPsnHostsUpdate();
    qr_sign_in.Stop();
    stopAccountConsolesListing();
    stopNatCheck();
    stopTitleWork();
    stopTrophyWork();
    stopAccountWork();
    stopInvitationWork();
    social.Stop();
    qDeleteAll(findChildren<QmlRegist *>(Qt::FindDirectChildrenOnly));
    qDeleteAll(findChildren<StreamSession *>(Qt::FindDirectChildrenOnly));
#ifdef CHIAKI_HAVE_WEBENGINE
    if(request_interceptor)
        request_interceptor->deleteLater();
#endif
    frame_thread->quit();
    frame_thread->wait();
    frame_thread->parent()->deleteLater();
}

void QmlBackend::teardownSession()
{
    if (!session)
        return;

    chiaki_log_mutex.lock();
    chiaki_log_ctx = nullptr;
    chiaki_log_mutex.unlock();
    core->SetSessionLog(nullptr);

    // 1) Stop any new signal deliveries from the session, most importantly the
    //    frame-thread FfmpegFrameAvailable handler.
    session->disconnect();
    party_voice->disconnect(session);

    // 2) Drain the frame thread's already-queued lambdas. QMetaObject::invoke
    //    queues this barrier *after* any in-flight FfmpegFrameAvailable call, so
    //    blocking until it runs guarantees no handler still touches `session`
    //    before we schedule its deletion below. Without this, deleteLater's
    //    asynchronous free races the frame thread reading `session`, which is the
    //    use-after-free crash in session->GetVideoDecoder().
    if (QObject *frame_ctx = frame_thread ? frame_thread->parent() : nullptr) {
        QMetaObject::invokeMethod(frame_ctx, []() {}, Qt::BlockingQueuedConnection);
    }

    // 3) Safe now: schedule the deferred delete and drop the member.
    session->deleteLater();
    session = nullptr;
}

QmlMainWindow *QmlBackend::qmlWindow() const
{
    return window;
}

QmlSettings *QmlBackend::qmlSettings() const
{
    return settings_qml;
}

StreamSession *QmlBackend::qmlSession() const
{
    return session;
}

void QmlBackend::updateAudioVolume()
{
    if(session)
        session->SetAudioVolume(settings->GetAudioVolume());
}

void QmlBackend::goToSleep()
{
    qCInfo(chiakiGui) << "About to sleep";
    lifecycle.Sleep(session);
    // What waits for the internet does so again after waking
    if (lifecycle.StreamsAgain())
        sign_in_renewal.Cancel();
    if (session) {
        session->StopForSleep(settings->GetSuspendAction() == SuspendAction::Sleep);
    }
#ifdef Q_OS_WINDOWS
    else
        windows_wake_sleep->readyToSleep();
#endif
}
void QmlBackend::resumeFromSleep()
{
    if (lifecycle.Wake(session)) {
        qCInfo(chiakiGui) << "Resuming session...";
        resumeStream();
    }
}

void QmlBackend::resumeStream()
{
    if (!lifecycle.StartsNow() || session)
        return;
    if (session_info.duid.isEmpty()) {
        startAgain();
        return;
    }
    emit showPsnView();
    setConnectState(PsnConnectState::WaitingForInternet);
    renewed_account = session_info.account;
    sign_in_renewal.Patiently([this] { startAgain(); }, [this] { resumeFailed(); });
}

void QmlBackend::resumeFailed()
{
    lifecycle.Stop();
    lifecycle.NoticeShown();
    setConnectState(PsnConnectState::ConnectFailed);
    emit streamWindowReleased();
    quitAfter(StreamLifecycle::notice_ms);
}

QList<QmlController*> QmlBackend::qmlControllers() const
{
    return controllers.values();
}

void QmlBackend::profileChanged()
{
    // A voice chat leaves with the core it was joined with, which can take a few seconds
    opens_profile = true;
    party_voice->Finish([this] {
        if (!std::exchange(opens_profile, false))
            return;
        // On the profile and the core it was asked on
        account_changes->FinishSignOuts();
        openProfile();
    });
}

void QmlBackend::openProfile()
{
    QString profile = settings->GetCurrentProfile();
    Settings *settings_copy = new Settings(profile);
    sign_in_renewal.Cancel();
    // A sign-in on its way is still saved for the profile it belongs to, but no longer of use here
    QObjectList requests;
    for(auto *request : findChildren<PSNToken *>(Qt::FindDirectChildrenOnly))
        requests.append(request);
    for(auto *request : findChildren<PSNAccountID *>(Qt::FindDirectChildrenOnly))
        requests.append(request);
    for(QObject *request : std::as_const(requests))
    {
        request->disconnect(this);
        request->setProperty("otherProfile", true);
    }
    if(settings_allocd)
        DeleteAfter(settings, requests);
    settings_allocd = true;
    settings = settings_copy;
    emit hostsChanged();
    applyControllerMappingsAgain();
    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hiddenHostsChanged);
    connect(settings, &Settings::ManualHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::CurrentProfileChanged, this, &QmlBackend::profileChanged);
    connect(settings, &Settings::ControllerMappingsUpdated, this, &QmlBackend::updateControllerMappings);
    settings_qml->setSettings(settings);
    discovery_manager.SetSettings(settings);
    // Only one core can be open, and what runs on this one has to end before it closes
    discovery_manager.SetCore(nullptr);
    social.SignOut();
    stopPsnHostsUpdate();
    qr_sign_in.Stop();
    stopAccountConsolesListing();
    stopNatCheck();
    stopTitleWork();
    stopTrophyWork();
    forgetAccountDetails();
    stopInvitationWork();
    // Nobody waits for a console to join any more
    emit invitationJoinProgress(QString(), QStringLiteral("stopped"), QString());
    // Nor for a game to start
    emit titleStartProgress(QString(), QString(), QString());
    party_voice->AccountLeaves();
    social.Stop();
    cancelRegistrations();
    lifecycle.Stop();
    clearWakeupWait();
    if (session) {
        teardownSession();
        // Before it is deleted, as the window keeps it
        emit sessionChanged(nullptr);
    }
    qDeleteAll(findChildren<StreamSession *>(Qt::FindDirectChildrenOnly));
    sleep_inhibit->release();
    // It names the old settings and the old core
    session_info = {};
    core.reset();
    core = std::make_unique<CoreLibrary>(settings);
    followAccounts();
    party_voice->SetAvailable(core->IsOpen() && core->Chiaki().party_voice().available());
    // Another profile may be another account, with other games and consoles
    psn_hosts.clear();
    recent_titles.clear();
    trophy_titles.clear();
    game_invitations.clear();
    shown_invitations.clear();
    seen_invitations.clear();
    unread_invitations = 0;
    emit invitationsChanged();
    recently_played.clear();
    recently_played_at = 0;
    emit recentlyPlayedChanged();
    discovery_manager.SetCore(core.get());
    loadAlertSettings();
    updateSocial();
    window->setSettings(settings);
    setDiscoveryEnabled(true);

    console_wait.Stop();
    console_wait.StartSet(settings->GetAutoConnectHost().GetServerMAC());
    emit autoConnectChanged();
    useAccountOfSetConsole();
    emit accountsChanged();
    emit accountInUseChanged();
    refreshPsnToken();
    emit hostsChanged();
    emit hiddenHostsChanged();
}

bool QmlBackend::discoveryEnabled() const
{
    return discovery_manager.GetActive();
}

void QmlBackend::setDiscoveryEnabled(bool enabled)
{
    discovery_manager.SetActive(enabled);
    emit discoveryEnabledChanged();
}

QmlBackend::PsnConnectState QmlBackend::connectState() const
{
    return psn_connect_state;
}

void QmlBackend::checkNickname(QString nickname)
{
    if(!session)
        return;
    if(!settings->GetNicknameRegisteredHostRegistered(nickname))
    {
        emit error(tr("PS4 Console Unregistered"), tr("Can't proceed...please register your PS4 console locally"));
        session->Stop();
    }
}

void QmlBackend::setConnectState(PsnConnectState connect_state)
{
    psn_connect_state = connect_state;
    // With a session the window waits until the failure has been read
    if(connect_state == PsnConnectState::ConnectFailed && !session)
    {
        if(!this->settings->GetGeometry().isEmpty())
        {
            window->setGeometry(this->settings->GetGeometry());
            window->normalTime();
        }
        else
            window->showMaximized();
    }
    emit connectStateChanged();
}

QList<LibraryConsole> QmlBackend::libraryConsoles(const QList<DiscoveryHost> &discovered) const
{
    QList<NearbyConsole> nearby;
    for (const auto &host : discovered) {
        const HostMAC mac = host.GetHostMAC();
        nearby.append({mac, host.host_name, host.host_addr, host.ps5, settings->GetHiddenHostHidden(mac) && !settings->GetRegisteredHostRegistered(mac)});
    }
    // The address of a console that only another account is paired with is no console of its own
    QList<ManualHost> manual = settings->GetManualHosts();
    manual.removeIf([this](const ManualHost &host) { return host.GetRegistered() && settings->OtherAccountOf(host.GetMAC()); });
    return ListConsoles(nearby, manual, settings->GetRegisteredHosts(), psn_hosts, waking_consoles.Ids());
}

QVariantList QmlBackend::hosts() const
{
    QVariantList out;
    const auto discovered = discovery_manager.GetHosts();
    const QSet<QString> waking = waking_consoles.Ids();
    for (const auto &console : libraryConsoles(discovered)) {
        using Place = LibraryConsole::Place;
        QVariantMap m;
        m["id"] = console.id;
        m["discovered"] = console.place == Place::Nearby;
        m["manual"] = !console.manual.isEmpty();
        m["registered"] = console.registered.has_value() || console.place == Place::Internet;
        m["display"] = true;
        m["duid"] = "";
        m["state"] = "unknown";
        if (console.registered) {
            m["name"] = console.registered->GetServerNickname();
            m["mac"] = console.registered->GetServerMAC().ToString();
            m["ps5"] = chiaki_target_is_ps5(console.registered->GetTarget());
            m["pinSaved"] = !console.registered->GetConsolePin().isEmpty();
        }
        switch (console.place) {
        case Place::Nearby: {
            const auto &host = discovered.at(console.nearby);
            const HostMAC host_mac = host.GetHostMAC();
            bool hidden = settings->GetHiddenHostHidden(host_mac);
            if (console.registered && hidden) {
                settings->RemoveHiddenHost(host_mac);
                hidden = false;
            }
            // Update hidden host nickname if it's changed
            if (hidden) {
                auto hidden_host = settings->GetHiddenHost(host_mac);
                if (hidden_host.GetNickname() != host.host_name) {
                    hidden_host.SetNickname(host.host_name);
                    settings->RemoveHiddenHost(host_mac);
                    settings->AddHiddenHost(hidden_host);
                }
            }
            // A name the user chose outranks the one the console gives itself
            if (!console.registered || !settings->GetConsoleRenamed(host_mac))
                m["name"] = host.host_name;
            m["address"] = host.host_addr;
            m["ps5"] = host.ps5;
            m["mac"] = host_mac.ToString();
            m["state"] = DiscoveryHostStateString(host.state);
            m["app"] = host.running_app_name;
            m["titleId"] = host.running_app_titleid;
            m["display"] = !hidden;
            // PSN lists it as well: one registered here can also be played over the internet
            if (console.registered)
                m["internet"] = console.psn_host.has_value();
            else if (console.psn_host)
                m["duid"] = console.psn_host->GetDuid();
            m["otherAccount"] = !console.registered && settings->OtherAccountOf(host_mac);
            break;
        }
        case Place::Address:
            m["address"] = console.manual.first().GetHost();
            if (console.registered)
                m["internet"] = console.psn_host.has_value();
            else
                m["name"] = console.manual.first().GetHost();
            break;
        case Place::Internet:
            m["address"] = "";
            m["duid"] = console.psn_host->GetDuid();
            if (!console.registered) {
                m["name"] = console.psn_host->GetName();
                m["ps5"] = console.psn_host->IsPS5();
            }
            break;
        case Place::Away:
            // Registered, but nothing has heard from it: off, away or on another network
            m["away"] = true;
            // Just told to wake or sleep, so it is likely to be back soon
            m["waking"] = waking.contains(console.id);
            m["address"] = console.registered->GetLastAddress();
            break;
        }
        out.append(m);
    }
    return out;
}

bool QmlBackend::psnPagesAvailable()
{
    return core && core->PsnAppUser() != nullptr;
}

bool QmlBackend::autoConnect() const
{
    return console_wait.IsWaiting();
}

void QmlBackend::psnCancel(bool stop_thread)
{
    Q_UNUSED(stop_thread);
    lifecycle.Stop();
    if (session)
        session->Stop();
    else if (sign_in_renewal.IsPending())
    {
        // Waiting for the internet, with no session to end yet
        sign_in_renewal.Cancel();
        resumeFailed();
    }
}

void QmlBackend::psnSessionStart()
{
    startSession(true);
}

void QmlBackend::startSession(bool emit_session_changed)
{
    if (window)
        window->armVerbosePlaceboQuietWindow();

    applyStartupWindowSizing();
    if (emit_session_changed)
        prepareStartupPresentation(true);

    try {
        // A session over PSN is already underway: this is it reaching the console
        if (session_info.duid.isEmpty())
            session->Start();
    } catch (const Exception &e) {
        if (window) {
            window->resetPlaceboQueue();
            window->requestOverlayUpdate();
        }
        teardownSession();
        emit sessionChanged(nullptr);
        emit error(tr("Stream failed"), tr("Failed to start Stream Session: %1").arg(e.what()));
        return;
    }

    if (emit_session_changed)
        emit sessionChanged(session);

    sleep_inhibit->inhibit();
}

void QmlBackend::createSession(const StreamSessionConnectInfo &connect_info)
{
    pending_recovered_frame.storeRelaxed(0);

    if (autoConnect()) {
        console_wait.Stop();
        discovery_for_wait = false;
        emit autoConnectChanged();
    }

    // This one goes first
    sign_in_renewal.Cancel();

    if (opens_profile || leaves_app)
        return;
    if (session) {
        qCWarning(chiakiGui) << "Another session is already active";
        return;
    }

    session_info = connect_info;
    typed_pin.clear();
    // Playing over the internet needs a sign-in the core still trusts
    if (!connect_info.duid.isEmpty())
        core->ReloadSignIn();
    session_info.core = core.get();
    // HDR is asked for when it's on, the PS5 streams HEVC and the window's screen can show it
    if (chiaki_target_is_ps5(session_info.target) && session_info.video_profile.codec == CHIAKI_CODEC_H265
            && session_info.hdr_when_supported && window && window->displaySupportsHdr())
        session_info.video_profile.codec = CHIAKI_CODEC_H265_HDR;
    qCInfo(chiakiGui) << "Streaming" << (session_info.video_profile.codec == CHIAKI_CODEC_H265_HDR ? "HDR" : "SDR");
    KeepPsnId(settings, session_info.regist_key, chiaki_target_is_ps5(session_info.target), session_info.duid);
    window->setStreamMaxFPS(connect_info.video_profile.max_fps);
    disable_zero_copy = !settings->GetUseZeroCopy();
    {
        QMutexLocker locker(&hw_transfer_state_mutex);
        logged_hw_transfer_formats.clear();
        logged_hw_transfer_failures.clear();
    }
    QStringList availableDecoders = settings_qml->availableDecoders();
    if (!session_info.hw_decoder.isEmpty()
        && session_info.hw_decoder != "auto"
        && session_info.hw_decoder != "none"
        && !availableDecoders.contains(session_info.hw_decoder)) {
        qCInfo(chiakiGui) << "Configured hw decoder" << session_info.hw_decoder
                          << "is not currently available, falling back to auto";
        session_info.hw_decoder = "auto";
    }
    bool use_opengl_renderer = window && window->runtimeRendererBackend() == static_cast<int>(RenderBackend::OpenGL);
    bool prefer_cuda = window && window->nvidiaCard() && availableDecoders.contains("cuda");
    auto fallbackVulkanDecoderForOpenGL = [&]() {
        if (!use_opengl_renderer || session_info.hw_decoder != "vulkan")
            return;

        bool fallbackApplied = false;
#if defined(Q_OS_LINUX)
        if (prefer_cuda)
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to cuda";
            session_info.hw_decoder = "cuda";
            fallbackApplied = true;
        }
        else
        if (availableDecoders.contains("vaapi"))
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to vaapi";
            session_info.hw_decoder = "vaapi";
            fallbackApplied = true;
        }
#elif defined(Q_OS_WIN)
        if (prefer_cuda)
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to cuda";
            session_info.hw_decoder = "cuda";
            fallbackApplied = true;
        }
        else
        if (availableDecoders.contains("d3d11va"))
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to d3d11va";
            session_info.hw_decoder = "d3d11va";
            fallbackApplied = true;
        }
#elif defined(Q_OS_MACOS)
        if (availableDecoders.contains("videotoolbox"))
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to videotoolbox";
            session_info.hw_decoder = "videotoolbox";
            fallbackApplied = true;
        }
#endif
        if (!fallbackApplied)
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to software decoder";
            session_info.hw_decoder.clear();
        }
    };
    if(session_info.hw_decoder == "auto")
    {
        session_info.hw_decoder = QString();
#if defined(Q_OS_LINUX)
        if(!use_opengl_renderer && availableDecoders.contains("vulkan"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting vulkan";
            session_info.hw_decoder = "vulkan";
        }
        else if(prefer_cuda)
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting cuda";
            session_info.hw_decoder = "cuda";
        }
        else if(availableDecoders.contains("vaapi"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting vaapi";
            session_info.hw_decoder = "vaapi";
        }
#elif defined(Q_OS_WIN)
        if(!use_opengl_renderer && availableDecoders.contains("vulkan"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting vulkan";
            session_info.hw_decoder = "vulkan";
        }
        else if(prefer_cuda)
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting cuda";
            session_info.hw_decoder = "cuda";
        }
        else if(availableDecoders.contains("d3d11va"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting d3d11va";
            session_info.hw_decoder = "d3d11va";
        }
#elif defined(Q_OS_MACOS)
        if(availableDecoders.contains("videotoolbox"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting videotoolbox";
            session_info.hw_decoder = "videotoolbox";
        }
#endif
    }
    fallbackVulkanDecoderForOpenGL();
    if (session_info.hw_decoder == "vulkan") {
        session_info.hw_device_ctx = window->vulkanHwDeviceCtx();
        if (!session_info.hw_device_ctx)
        {
            session_info.hw_decoder.clear();
            qCInfo(chiakiGui) << "vulkan video decoding not supported by your gpu driver, retrying other hw video decoders";
#if defined(Q_OS_LINUX)
            if(prefer_cuda)
            {
                qCInfo(chiakiGui) << "Falling back to cuda";
                session_info.hw_decoder = "cuda";
            }
            else if(availableDecoders.contains("vaapi"))
            {
                qCInfo(chiakiGui) << "Falling back to vaapi";
                session_info.hw_decoder = "vaapi";
            }
#elif defined(Q_OS_WIN)
            if(prefer_cuda)
            {
                qCInfo(chiakiGui) << "Falling back to cuda";
                session_info.hw_decoder = "cuda";
            }
            else if(availableDecoders.contains("d3d11va"))
            {
                qCInfo(chiakiGui) << "Falling back to d3d11va";
                session_info.hw_decoder = "d3d11va";
            }
#endif
        }
        if(session_info.hw_decoder.isEmpty())
            qCInfo(chiakiGui) << "Falling back to software decoder";
    }

    try {
        session = new StreamSession(session_info, this);
        session->SetSharedSound(shared_sound);
        connect(settings_qml, &QmlSettings::dropTouchesUnlessClickedChanged, session, [this, made = session] {
            made->SetDropTouchesUnlessClicked(settings_qml->dropTouchesUnlessClicked());
        });
        connect(settings_qml, &QmlSettings::touchpadTapClicksChanged, session, [this, made = session] {
            made->SetTouchpadTapClicks(static_cast<TapClicks>(settings_qml->touchpadTapClicks()));
        });
        FollowPartyVoice(session, party_voice.get());
    } catch (const Exception &e) {
        emit error(tr("Stream failed"), tr("Failed to initialize Stream Session: %1").arg(e.what()));
        return;
    }

    connect(session, &StreamSession::FfmpegFrameAvailable, frame_thread->parent(), [this, use_opengl_renderer]() {
        VideoDecoder *decoder = session->GetVideoDecoder();
        if (!decoder) {
            qCCritical(chiakiGui) << "Session has no FFmpeg decoder";
            return;
        }
        int32_t frames_lost;
        VideoDecoderFrame frame = decoder->PullFrame(&frames_lost);
        if (!frame.frame)
            return;
        if (!session->VideoPresented()) {
            av_frame_free(&frame.frame);
            return;
        }
        logDecoderDeliveryStats(static_cast<qint64>(chiaki_time_now_monotonic_us()), frames_lost, frame.recovered);
        logDecoderFramePtsStats(static_cast<qint64>(chiaki_time_now_monotonic_us()), frame.pts, frame.duration);
        if (frame.recovered)
            pending_recovered_frame.storeRelaxed(1);

        const qint64 prepare_begin_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
        if (!prepareFrameForPresentation(frame, use_opengl_renderer))
        {
            av_frame_free(&frame.frame);
            return;
        }
        const qint64 prepare_end_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
        if (prepare_end_us >= prepare_begin_us && prepare_end_us - prepare_begin_us >= 5000) {
            CHIAKI_NOISY_DEBUG().nospace()
                << "[decode] prepare_frame_us=" << (prepare_end_us - prepare_begin_us)
                << " pts=" << frame.pts;
        }

        if (pending_recovered_frame.fetchAndStoreRelaxed(0) != 0) {
            frame.recovered = true;
        }

        const qint64 delivery_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
        QmlMainWindow *target_window = window;
        QMetaObject::invokeMethod(target_window, [target_window, frame, frames_lost, delivery_us]() mutable {
            target_window->presentFrame(frame, frames_lost, delivery_us);
        });
    });

    StreamSession *session_for_connections = session;
    connect(session, &StreamSession::SessionQuit, this, [this, session_for_connections](ChiakiQuitReason reason, const QString &reason_str) {
        if (session != session_for_connections)
            return;

        const bool is_error = chiaki_quit_reason_is_error(reason);
        // A time limit or a trial that ran out is no error, but still has to be told
        const bool failed = is_error || !session->GetFailureText().isEmpty();
        if (failed && !lifecycle.StreamsAgain()) {
            // What happened and what to try, then what a bug report needs
            QString m = session->GetFailureText();
            const QString detail = reason_str.isEmpty() ? QCoreApplication::translate("QuitReason", chiaki_quit_reason_string(reason)) : reason_str;
            if (is_error)
                m += (m.isEmpty() ? QString() : QStringLiteral("\n\n")) + tr("Reason: %1").arg(detail);
            emit sessionError(!is_error ? tr("The stream has ended") : session->WasConnected() ? tr("Connection stopped")
                : session_info.auto_regist ? tr("Couldn't register the console") : tr("Couldn't start the stream"), m);
        }
        const StreamLifecycle::Next next = lifecycle.Ended(session->WasConnected(), failed, session_info.auto_regist);
        clearWakeupWait();

        chiaki_log_mutex.lock();
        chiaki_log_ctx = nullptr;
        chiaki_log_mutex.unlock();
        core->SetSessionLog(nullptr);
        pending_recovered_frame.storeRelaxed(0);
        {
            QMutexLocker locker(&hw_transfer_state_mutex);
            logged_hw_transfer_formats.clear();
            logged_hw_transfer_failures.clear();
        }

        teardownSession();
        emit sessionChanged(session);
        switch (next) {
        case StreamLifecycle::Next::Again:
            QTimer::singleShot(0, this, &QmlBackend::startAgain);
            break;
        case StreamLifecycle::Next::Resume:
            QTimer::singleShot(0, this, &QmlBackend::resumeStream);
            break;
        case StreamLifecycle::Next::Quit:
            emit quitRequested();
            break;
        case StreamLifecycle::Next::QuitAfterNotice:
            quitAfter(StreamLifecycle::notice_ms);
            break;
        case StreamLifecycle::Next::Nothing:
            if (lifecycle.QuitPending())
                quitAfter(StreamLifecycle::failure_ms);
            break;
        }

        sleep_inhibit->release();
        setDiscoveryEnabled(true);
#ifdef Q_OS_WINDOWS
        windows_wake_sleep->readyToSleep();
#endif
    });

    connect(session->GetPlayers(), &StreamPlayers::NavigatorsChanged, this, &QmlBackend::updateNavigators);
    connect(settings_qml, &QmlSettings::controllerPreferencesChanged, session, [this, session = session] {
        session->SetControllerPreferences(settings->GetAllControllerPreferences());
    });

    connect(session, &StreamSession::RestRefused, this, [this] {
        lifecycle.NoticeShown();
        emit error(tr("Rest mode"), tr("Your console didn't go into rest mode. It's still on."));
    });

    connect(session, &StreamSession::LoginPINRequested, this, [this](bool incorrect) {
        const bool saved_pin_sent = incorrect && typed_pin.isEmpty() && !session_info.initial_login_pin.isEmpty();
        typed_pin.clear();
        // One saved by a version that didn't check it can't be sent, so it is forgotten and the user asked
        if (!session_info.initial_login_pin.isEmpty() && !StreamSession::IsLoginPin(session_info.initial_login_pin)) {
            qCInfo(chiakiGui) << "The saved login PIN isn't 4 digits, forgetting it";
            savedPinRefused();
        }
        if (!session_info.initial_login_pin.isEmpty() && incorrect == false) {
            session->SetLoginPIN(session_info.initial_login_pin);
            return;
        }
        if (saved_pin_sent)
            savedPinRefused();
        emit sessionPinDialogRequested(incorrect);
    });

    connect(session, &StreamSession::ConnectedChanged, this, &QmlBackend::rememberTypedPin);

    connect(session, &StreamSession::ConsoleLinking, this, [this]() {
        // Keeps the PSN view up until the console has been reached, as it can still fail till then
        if (connectState() == PsnConnectState::LinkingConsole)
            return;
        setConnectState(PsnConnectState::LinkingConsole);
        psnSessionStart();
    });

    connect(session, &StreamSession::PsnConnectFailed, this, [this](PsnFailure failure) {
        switch (failure) {
        case PsnFailure::ConsoleUnreachable:
            setConnectState(PsnConnectState::ConnectFailedConsoleUnreachable);
            break;
        case PsnFailure::NoRoute:
            setConnectState(PsnConnectState::ConnectFailedStart);
            break;
        default:
            setConnectState(PsnConnectState::ConnectFailed);
            break;
        }
    });

    connect(session, &StreamSession::DataHolepunchProgress, this, [this](bool finished) {
        if(finished)
        {
            setConnectState(PsnConnectState::DataConnectionFinished);
        }
        else
            setConnectState(PsnConnectState::DataConnectionStart);
    });

    connect(session, &StreamSession::NicknameReceived, this, &QmlBackend::checkNickname);

    connect(session, &StreamSession::AutoRegistSucceeded, this, &QmlBackend::finishAutoRegister);

    connect(session, &StreamSession::ConnectedChanged, this, [this, session_for_connections]() {
        if (session != session_for_connections)
            return;

        if (session_for_connections->IsConnected()) {
            lifecycle.Connected(settings_qml);
            setDiscoveryEnabled(false);
        }
    });
    chiaki_log_mutex.lock();
    chiaki_log_ctx = session->GetChiakiLog();
    chiaki_log_mutex.unlock();
    core->SetSessionLog(session->GetChiakiLog());

    if(connect_info.duid.isEmpty())
    {
        if(wakeup_mac.GetValue())
        {
            wakeup_start = true;
            wakeup_start_timer->start(WAKEUP_WAIT_SECONDS * 1000);
            wakeup_resend_timer->start();
            emit wakeupStartInitiated();
            QTimer::singleShot(0, this, &QmlBackend::updateDiscoveryHosts);
        }
        else
        {
            startSession(true);
        }
    }
    else
    {
        setDiscoveryEnabled(false);
        emit showPsnView();
        setConnectState(session_info.auto_regist ? PsnConnectState::RegisteringConsole : PsnConnectState::InitiatingConnection);
        session->Start();
    }
    // Only now, as the screens ask while they change whether this is the last stream going on
    if (session)
        lifecycle.Started();
}

bool QmlBackend::closeRequested()
{
    using OnClose = StreamLifecycle::OnClose;
    const DisconnectAction action = settings->GetDisconnectAction();
    switch (lifecycle.CloseRequested(session, session && session->IsConnected(), action == DisconnectAction::Ask ? OnClose::Ask
        : action == DisconnectAction::AlwaysSleep ? OnClose::Rest : OnClose::Stop)) {
    case StreamLifecycle::Close::Window:
        sign_in_renewal.Cancel();
        return true;
    case StreamLifecycle::Close::Ask:
        emit sessionStopDialogRequested();
        break;
    case StreamLifecycle::Close::Rest:
        session->GoToBed();
        session->Stop();
        break;
    case StreamLifecycle::Close::Stop:
        session->Stop();
        break;
    }
    return false;
}

void QmlBackend::leaveApp()
{
    lifecycle.Leave();
    console_wait.Stop();
    sign_in_renewal.Cancel();
    if (!session) {
        // The screens stay until the voice chat has left, but not for long
        leaves_app = true;
        const auto quit = std::make_shared<bool>(false);
        const auto quit_once = [this, quit] {
            if (!std::exchange(*quit, true))
                emit quitRequested();
        };
        QTimer::singleShot(VOICE_LEAVE_WAIT_MS, this, quit_once);
        party_voice->Finish(quit_once);
        return;
    }
    party_voice->leave();
    session->Stop();
    QTimer::singleShot(party_voice->StreamLeaveWaitMs(), this, [this] {
        lifecycle.Leave(true);
        emit quitRequested();
    });
}

void QmlBackend::clearWakeupWait()
{
    wakeup_start = false;
    wakeup_start_timer->stop();
    wakeup_resend_timer->stop();
    wakeup_mac = {};
}

void QmlBackend::quitAfter(int ms)
{
    if (lifecycle.QuitPending())
        quit_timer->start(ms);
}

void QmlBackend::dismissStreamMessage()
{
    quit_timer->stop();
    const bool quit = lifecycle.Dismiss();
    emit streamWindowReleased();
    if (quit)
        emit quitRequested();
}

void QmlBackend::deleteHost(const QString &id)
{
    for (const auto &console : libraryConsoles(discovery_manager.GetHosts())) {
        if (console.id != id)
            continue;
        for (const auto &host : console.manual)
            settings->RemoveManualHost(host.GetID());
        return;
    }
}

void QmlBackend::wakeUpHost(const QString &id)
{
    const auto server = displayServer(id);
    if (!server.valid || !server.registered)
        return;
    waking_consoles.Add(server.registered_host.GetServerMAC());
    const QString wake_host = server.GetHostAddr();
    const QByteArray wake_regist_key = server.registered_host.GetRPRegistKey();
    QTimer::singleShot(0, this, [this, wake_host, wake_regist_key]() {
        if(!sendWakeup(wake_host, wake_regist_key))
            qCWarning(chiakiGui) << "Couldn't wakeup server";
    });
}

void QmlBackend::setConsolePin(const QString &id, const QString &console_pin)
{
    auto server = displayServer(id);
    // Nothing clears it
    if (!server.valid || !server.registered_host.GetServerMAC().GetValue() || (!console_pin.isEmpty() && !StreamSession::IsLoginPin(console_pin)))
        return;
    settings->ChangePairing(server.registered_host, [&](RegisteredHost &host) { host.SetConsolePin(host, console_pin); });
}

void QmlBackend::hideHost(const QString &mac_string, const QString &host_nickname)
{
    QByteArray mac_array = QByteArray::fromHex(mac_string.toUtf8());
    if (mac_array.size() != 6)
    {
        qCCritical(chiakiGui) << "Invalid host mac:" << mac_string.toUtf8();
        qCCritical(chiakiGui) << "Aborting hidden host creation because mac string couldn't be converted to a valid host mac!";
        qCCritical(chiakiGui) << "Received an array of unexpected size. Expected: 6 bytes, Received:" << mac_array.size() << "bytes";
        return;
    }
    HostMAC mac((const uint8_t *)mac_array.constData());
    HiddenHost hidden_host(mac, host_nickname);
    settings->AddHiddenHost(hidden_host);
    emit hostsChanged();
}

void QmlBackend::unhideHost(const QString &mac_string)
{
    QByteArray mac_array = QByteArray::fromHex(mac_string.toUtf8());
    const char *mac_ptr = mac_array.constData();
    if (mac_array.size() != 6)
    {
        qCCritical(chiakiGui) << " Aborting hidden host creation because mac string couldn't be converted to a valid host mac!";
        return;
    }
    HostMAC mac((const uint8_t *)mac_ptr);
    settings->RemoveHiddenHost(mac);
    emit hostsChanged();
}

QVariantList QmlBackend::hiddenHosts() const
{
    QVariantList out;
    for (const auto &host : settings->GetHiddenHosts()) {
        QVariantMap m;
        m["name"] = host.GetNickname();
        m["mac"] = host.GetMAC().ToString();
        out.append(m);
    }
    return out;
}


void QmlBackend::stopRegistration()
{
    for (QmlRegist *regist : findChildren<QmlRegist *>(Qt::FindDirectChildrenOnly))
        regist->RequestStop();
}

void QmlBackend::cancelRegistrations()
{
    for (QmlRegist *regist : findChildren<QmlRegist *>(Qt::FindDirectChildrenOnly))
        regist->Cancel();
}

std::shared_ptr<consoles::Console> QmlBackend::consoleToRegister(const QString &host, bool broadcast, consoles::Generation generation) const
{
    QList<std::shared_ptr<consoles::Console>> nearby;
    for (const auto &console : core->Chiaki().consoles().everything()) {
        if (console->generation() != generation)
            continue;
        if (!broadcast) {
            const auto address = console->last_address();
            if (address && QString::fromStdString(address->text()) == host)
                return console;
            continue;
        }
        const auto presence = console->presence();
        if (presence == consoles::Presence::ready || presence == consoles::Presence::rest_mode)
            nearby.append(console);
    }
    // A broadcast means the user doesn't know the address, so it has to be plain which console they
    // mean: the only one not registered yet, or the only one there is when registering one again
    QList<std::shared_ptr<consoles::Console>> unregistered;
    for (const auto &console : std::as_const(nearby)) {
        if (!console->is_paired())
            unregistered.append(console);
    }
    if (unregistered.size() == 1)
        return unregistered.first();
    return unregistered.isEmpty() && nearby.size() == 1 ? nearby.first() : nullptr;
}

bool QmlBackend::registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback)
{
    std::shared_ptr<users::PsUser> user;
    if (target == CHIAKI_TARGET_PS4_8) {
        // The core registers these with the signed in user's online id
        settings->ChangeAccount(settings->Accounts().InUse(), [&](SavedAccount &account) {
            account.name = psn_id;
            return true;
        });
        core->ReloadSignIn();
        user = core->PsnUser();
        if (!user) {
            emit error(tr("Sign in to PSN"), tr("A PS4 below system software 7.0 can only be registered while signed in to PSN."));
            return false;
        }
    } else {
        const quint64 typed = SavedAccounts::IdOfTyped(psn_id);
        if (!typed) {
            emit error(tr("Invalid Account-ID"), tr("The PSN Account-ID is 12 characters that end in =, or the account's number."));
            return false;
        }
        auto added = core->Chiaki().users().add_home_user(AccountId{typed}, "chiaki-ng");
        if (!added) {
            emit error(tr("Invalid Account-ID"), tr("This PSN Account-ID can't be used."));
            return false;
        }
        user = std::move(added.value());
    }

    const auto generation = chiaki_target_is_ps5(static_cast<ChiakiTarget>(target)) ? consoles::Generation::ps5 : consoles::Generation::ps4;
    const auto found = consoleToRegister(host, broadcast, generation);
    if (broadcast && !found) {
        emit error(tr("Console Not Found"), tr("Enter the console's address: no single unregistered console was found on this network."));
        return false;
    }
    auto address = consoles::Host::create(host.toStdString(), generation);
    if (!found && !address) {
        emit error(tr("Invalid Address"), tr("%1 can't be used as this console's address.").arg(host));
        return false;
    }
    const bool pin_ok = consoles::PairingPin::create(pin.toUInt()).has_value();
    if (!pin_ok) {
        emit error(tr("Invalid PIN"), tr("The PIN must have %1 digits.").arg(consoles::PairingPin::digit_count));
        return false;
    }

    auto *regist = new QmlRegist([library = core.get(), user, found, address, generation, pin = pin.toUInt()]
        (consoles::PairingWatcher &steps, const platform::StopToken &stop, QString &failure) -> std::shared_ptr<consoles::Console> {
        // The console knows its firmware once it has been found; otherwise it's taken to be the newest
        auto paired = found
            ? library->Chiaki().consoles().pair_at_home(*user, *found, *consoles::PairingPin::create(pin), stop, &steps)
            : library->Chiaki().consoles().pair_at_home(*user, address.value(), generation, *consoles::PairingPin::create(pin), stop, &steps);
        if (!paired) {
            failure = pairingFailureString(paired.error());
            return nullptr;
        }
        return paired.value();
    }, this);
    connect(regist, &QmlRegist::log, this, [callback](const QString &msg) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({msg, true, false});
    });
    connect(regist, &QmlRegist::failed, this, [this, callback](const QString &reason) {
        QJSValue cb = callback;
        if (cb.isCallable()) {
            cb.call({reason, false, true});
        }

        regist_dialog_server = {};
    });
    connect(regist, &QmlRegist::success, this, [this, host, cpin, callback, account = user->account_id().value()](const HostMAC &mac) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({QString(), true, true});

        // The core's save reached Settings before this, since it was queued first
        const auto paired = settings->GetPairing(mac, account);
        if (!paired)
            return;
        settings->ChangePairing(*paired, [&](RegisteredHost &saved) { saved.SetConsolePin(saved, cpin); });
        if(regist_dialog_server.discovered == false)
        {
            ManualHost manual_host = regist_dialog_server.manual_host;
            if(manual_host.GetHost().isEmpty())
                manual_host.SetHost(host);
            manual_host.Register(*paired);
            settings->SetManualHost(manual_host);
        }
    });
    return true;
}

void QmlBackend::autoRegister()
{
    const auto &server = regist_dialog_server;
    lifecycle.Stop();
    StreamSessionConnectInfo info(
            settings,
            server.discovery_host.target,
            QString(),
            QString(),
            QByteArray(),
            QByteArray(),
            0,
            server.duid,
            true,
            false,
            false,
            false);

    QString expiry_s = settings->GetPsnAuthTokenExpiry();
    QString refresh = settings->GetPsnRefreshToken();
    if(expiry_s.isEmpty() || refresh.isEmpty())
    {
        emit error(tr("Not Signed In"), tr("Sign in to PlayStation to register consoles through it."));
        return;
    }
    QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetExpiryFormat());
    // give 1 minute buffer
    QDateTime now = QDateTime::currentDateTime().addSecs(60);
    if(now.secsTo(expiry) < 1)
    {
        renewed_account = info.account;
        sign_in_renewal.Once([this, info] { createSession(info); }, [this] {
            renewalFailed(tr("Registration Failed"));
        });
    }
    else
        createSession(info);
}

void QmlBackend::finishAutoRegister(const HostMAC &mac, const QString &nickname)
{
    if(!regist_dialog_server.discovery_host.ps5 && regist_dialog_server.discovery_host.host_name != nickname)
    {
        emit error(tr("PS4 Console Not Main"), tr("Can't proceed...%1 is not your main PS4 console in PSN").arg(regist_dialog_server.discovery_host.host_name));
        settings->RemovePairing(mac, settings->Accounts().InUse());
        return;
    }
    setConnectState(PsnConnectState::RegistrationFinished);
    updatePsnHosts();
}

#ifdef CHIAKI_HAVE_WEBENGINE
void QmlBackend::clearCookies(QQuickWebEngineProfile *profile)
{
    auto cookieStore = profile->cookieStore();
    cookieStore->deleteAllCookies();
}

void QmlBackend::setWebEngineHints(QQuickWebEngineProfile *profile)
{
    QDate starting_release_date(2025, 02, 18);
    QDate today = QDate::currentDate();
    auto daysSinceStart = starting_release_date.daysTo(today);
    qint64 versionsSinceStart = daysSinceStart / 28;
    qint64 release = 133 + versionsSinceStart;
    QString chrome_version = QString::number(release);
    auto userAgent = profile->httpUserAgent();
    userAgent = userAgent.replace(QRegularExpression(" \\bQtWebEngine[^ ]*\\b"), "");
    userAgent = userAgent.replace(QRegularExpression("\\bChrome[^ ]*\\b"), QString("Chrome/%1.0.0.0").arg(chrome_version));
#ifdef Q_OS_WINDOWS
    userAgent = userAgent.replace("Windows NT 6.2", "Windows NT 10.0");
    userAgent += QString(" Edg/%1.0.0.0").arg(chrome_version);
#endif
    profile->setHttpUserAgent(userAgent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    auto hints = profile->clientHints();
    hints->setFullVersion(QString("%1.0.0.0").arg(chrome_version));
    QMap<QString, QVariant> fullVersionList;
    fullVersionList.insert("Not A(Brand", "99.0.0.0");
#ifdef Q_OS_WINDOWS
    fullVersionList.insert("Microsoft Edge", QString("%1.0.0.0").arg(chrome_version));
#else
    fullVersionList.insert("Google Chrome", QString("%1.0.0.0").arg(chrome_version));
#endif
    fullVersionList.insert("Chromium", QString("%1.0.0.0").arg(chrome_version));
    hints->setFullVersionList(fullVersionList);
#endif
    request_interceptor = new SecUaRequestInterceptor(chrome_version);
    profile->setUrlRequestInterceptor(request_interceptor);
}
#endif

void QmlBackend::connectToHost(const QString &id, bool over_internet)
{
    if (!connectTo(displayServer(id), over_internet) && window)
        window->setWindowAdjustable(true);
}

// Whether a stream is starting, or will once the sign-in is renewed
bool QmlBackend::connectTo(DisplayServer server, bool over_internet, const LaunchOptions &options)
{
    // It would end at once, with the profile and the core it started on
    if (!server.valid || leaves_app)
        return false;
    // A voice chat that doesn't answer can hold that up for some seconds
    if (opens_profile) {
        emit error(tr("Couldn't start the stream"), tr("Another profile is opening. Try again in a moment."));
        return false;
    }
    window->setWindowAdjustable(false);
    wakeup_mac = {};
    const QString mac = server.registered ? server.registered_host.GetServerMAC().ToString() : QString();
    QString app = std::exchange(launched_title, QString());
    if (app.isEmpty() && server.discovered)
        app = server.discovery_host.running_app_name;
    if (mac != streaming_mac || app != streaming_app) {
        streaming_mac = mac;
        streaming_app = app;
        emit streamingMacChanged();
    }

    if (over_internet && server.registered && server.duid.isEmpty()) {
        const auto psn_host = PsnHostOf(server.registered_host.GetServerMAC(), PairConsoles(settings->GetRegisteredHosts(), psn_hosts));
        if (!psn_host) {
            emit error(tr("Couldn't start the stream"), tr("PlayStation doesn't list this console any more."));
            return false;
        }
        server.psn_host = *psn_host;
        server.duid = psn_host->GetDuid();
    }
    if (server.registered && server.duid.isEmpty() && server.GetHostAddr().isEmpty()) {
        emit error(tr("Console not found"), tr("Turn the console on, or set its address in its settings here."));
        return false;
    }

    if (!server.registered) {
        regist_dialog_server = server;
        const HostMAC mac = server.discovery_host.GetHostMAC();
        if (const quint64 other = server.discovered ? settings->OtherAccountOf(mac) : 0) {
            emit otherAccountRequested(SavedAccounts::Base64Of(other), settings->Accounts().ShownName(*settings->Accounts().Find(other)), mac.ToString(),
                server.discovery_host.host_name, server.GetHostAddr(), server.IsPS5(), server.duid);
            return false;
        }
        emit registDialogRequested(server.GetHostAddr(), server.IsPS5(), server.duid);
        return false;
    }

    // Over the internet, PlayStation wakes it
    if (server.duid.isEmpty() && server.discovered && server.discovery_host.state == DiscoveryHostState::Standby)
    {
        const QString wake_host = server.GetHostAddr();
        const QByteArray wake_regist_key = server.registered_host.GetRPRegistKey();
        if(!sendWakeup(wake_host, wake_regist_key))
        {
            qCWarning(chiakiGui) << "Couldn't wakeup server";
            return false;
        }
        wakeup_mac = server.registered_host.GetServerMAC();
        waking_consoles.Add(wakeup_mac);
    }

    const WindowType window_type = options.window_type.value_or(settings->GetWindowType());
    const QString login_pin = options.passcode.isEmpty() ? server.registered_host.GetConsolePin() : options.passcode;
    bool fullscreen = false, zoom = false, stretch = false;
    switch (window_type) {
    case WindowType::SelectedResolution:
        break;
    case WindowType::CustomResolution:
        break;
    case WindowType::AdjustableResolution:
        break;
    case WindowType::Fullscreen:
        fullscreen = true;
        break;
    case WindowType::Zoom:
        zoom = true;
        break;
    case WindowType::Stretch:
        stretch = true;
        break;
    default:
        break;
    }
    emit windowTypeUpdated(window_type);

    lifecycle.Stop();
    if (!session)
        party_voice->NewStream();
    if(server.duid.isEmpty())
    {
        QString host = server.GetHostAddr();
        StreamSessionConnectInfo info(
                settings,
                server.registered_host.GetTarget(),
                std::move(host),
                server.registered_host.GetServerNickname(),
                server.registered_host.GetRPRegistKey(),
                server.registered_host.GetRPKey(),
                login_pin,
                server.duid,
                false,
                fullscreen,
                zoom,
                stretch);
        createSession(info);
        return session;
    }
    else
    {
        // Nothing is known of a console PSN lists but that isn't registered, such as the main PS4,
        // and these keys are then all zero
        const QByteArray stored_regist_key = server.registered_host.GetRPRegistKey();
        const bool has_keys = stored_regist_key.count('\0') != stored_regist_key.size();
        const QByteArray psn_regist_key = has_keys ? stored_regist_key : QByteArray();
        StreamSessionConnectInfo info(
                settings,
                server.psn_host.GetTarget(),
                QString(),
                QString(),
                psn_regist_key,
                psn_regist_key.isEmpty() ? QByteArray() : server.registered_host.GetRPKey(),
                login_pin,
                server.duid,
                false,
                fullscreen,
                zoom,
                stretch);

        QString expiry_s = settings->GetPsnAuthTokenExpiry();
        QString refresh = settings->GetPsnRefreshToken();
        if(expiry_s.isEmpty() || refresh.isEmpty())
        {
            emit error(tr("Couldn't start the stream"), tr("Sign in to PlayStation to play over the internet."));
            return false;
        }
        QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetExpiryFormat());
        // give 1 minute buffer
        QDateTime now = QDateTime::currentDateTime().addSecs(60);
        if(now.secsTo(expiry) < 1)
        {
            renewed_account = info.account;
            sign_in_renewal.Once([this, info] {
                createSession(info);
                if (!session)
                    window->setWindowAdjustable(true);
            }, [this] {
                window->setWindowAdjustable(true);
                renewalFailed(tr("Couldn't start the stream"));
                console_wait.GiveUp();
            });
            return true;
        }
        createSession(info);
        return session;
    }
}

void QmlBackend::stopSession(bool sleep)
{
    lifecycle.Stop();
    sign_in_renewal.Cancel();
    if (!session) {
        emit streamWindowReleased();
        return;
    }

    if (!session_info.nickname.isEmpty())
    {
        for (const RegisteredHost &host : settings->GetAllPairings())
            if (host.GetRPRegistKey() == session_info.regist_key)
                waking_consoles.Add(host.GetServerMAC());
    }

    if (sleep)
        session->GoToBed();

    session->Stop();
}

QVariantMap QmlBackend::streamProfile() const
{
    // Which of the registered consoles it is
    QString mac;
    for (const auto &host : settings->GetAllPairings()) {
        if (!session_info.regist_key.isEmpty() && host.GetRPRegistKey() == session_info.regist_key)
            mac = host.GetServerMAC().ToString();
    }
    return {{"ps5", chiaki_target_is_ps5(session_info.target)}, {"remote", session_info.remote}, {"mac", mac}};
}

void QmlBackend::restartSession(const QVariantList &changes)
{
    if (!canRestart() || !lifecycle.Restart(changes))
        return;
    endForRestart();
}

void QmlBackend::restartWithSavedSettings()
{
    if (!canRestart() || !lifecycle.RestartWithSaved())
        return;
    endForRestart();
}

bool QmlBackend::canRestart() const
{
    return !session_info.host.isEmpty() || !session_info.duid.isEmpty();
}

void QmlBackend::endForRestart()
{
    quit_timer->stop();
    if (session)
        session->Stop();
    else
        QTimer::singleShot(0, this, &QmlBackend::startAgain);
}

void QmlBackend::startAgain()
{
    if (!lifecycle.StartsNow() || session)
        return;
    StreamSessionConnectInfo info;
    lifecycle.WithChosen(settings_qml, [this, &info] {
        info = StreamSessionConnectInfo(session_info.settings, session_info.target, session_info.host, session_info.nickname,
            session_info.regist_key, session_info.morning, session_info.initial_login_pin, session_info.duid, session_info.auto_regist,
            session_info.fullscreen, session_info.zoom, session_info.stretch);
    });
    info.account = session_info.account;
    info.just_left = lifecycle.LastConnected();
    createSession(info);
    if (session)
        return;
    lifecycle.Failed();
    quitAfter(StreamLifecycle::failure_ms);
    emit sessionError(tr("Couldn't start the stream"), tr("Go back and try it from the console's card."));
}

void QmlBackend::sessionGoHome()
{
    if (!session)
        return;

    session->GoHome();
}

void QmlBackend::enterPin(const QString &pin)
{
    qCInfo(chiakiGui) << "Set login pin";
    if (!session)
        return;
    // Asked again, as the console waits for one
    if (!StreamSession::IsLoginPin(pin)) {
        emit sessionPinDialogRequested(true);
        return;
    }
    session->SetLoginPIN(pin);
    typed_pin = pin;
    rememberTypedPin();
}

void QmlBackend::rememberTypedPin()
{
    if (!session || !session->IsConnected() || typed_pin.isEmpty())
        return;
    // A wrong PIN is asked for again within moments, which clears it
    QTimer::singleShot(LOGIN_PIN_HOLD_MS, session, [this, pin = typed_pin] {
        if (!session || !session->IsConnected() || typed_pin != pin)
            return;
        typed_pin.clear();
        // A reconnect may ask for it again
        session_info.initial_login_pin = pin;
        for (const RegisteredHost &host : settings->GetAllPairings()) {
            if (session_info.regist_key.isEmpty() || host.GetRPRegistKey() != session_info.regist_key)
                continue;
            settings->ChangePairing(host, [&](RegisteredHost &saved) { saved.SetConsolePin(saved, pin); });
            qCInfo(chiakiGui) << "Saved the login PIN";
            return;
        }
    });
}

void QmlBackend::savedPinRefused()
{
    const QString refused = std::exchange(session_info.initial_login_pin, QString());
    for (const RegisteredHost &host : settings->GetAllPairings()) {
        if (session_info.regist_key.isEmpty() || host.GetRPRegistKey() != session_info.regist_key
                || host.GetConsolePin() != refused)
            continue;
        qCInfo(chiakiGui) << "The console refused the saved login PIN, forgetting it";
        settings->ChangePairing(host, [](RegisteredHost &saved) { saved.SetConsolePin(saved, QString()); });
        return;
    }
}

QUrl QmlBackend::psnLoginUrl() const
{
    const auto duid = users::DeviceId::generate(core->Platform().random());
    return QUrl(PSNAuth::LOGIN_URL + "duid=" + (duid ? QString::fromUtf8(duid->view()) : QString()) + "&");
}

bool QmlBackend::handlePsnLoginRedirect(const QUrl &url)
{
    if (!url.toString().startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE)))
    {
        emit psnLoginAccountIdError(tr("Redirect URL invalid does not start with:\n") + QString::fromStdString(PSNAuth::REDIRECT_PAGE));
        return false;
    }

    const QString code = QUrlQuery(url).queryItemValue("code");
    if (code.isEmpty()) {
        qCWarning(chiakiGui) << "Invalid code from redirect url";
        emit psnLoginAccountIdError(tr("Redirect URL invalid"));
        return false;
    }
    PSNAccountID *psnId = new PSNAccountID(settings, this);
    // In use before the page hears of it
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this](const QString &accountId) { account_changes->SignedIn(SavedAccounts::IdOf(accountId), QString()); });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this](const QString &accountId) {
        emit psnLoginAccountIdDone(accountId);
    });
    connect(psnId, &PSNAccountID::AccountIDError, this, [this](const QString &error) {
        qCWarning(chiakiGui) << "Could not retrieve psn token or account Id!" << error;
        emit psnLoginAccountIdError(error);
    });
    connect(psnId, &PSNAccountID::Finished, psnId, &QObject::deleteLater);
    psnId->GetPsnAccountId(code);
    emit psnTokenChanged();
    return true;
}

void QmlBackend::stopAutoConnect()
{
    endWait();
    if (sign_in_renewal.IsPending())
        stopSession(false);
    const bool waiting = wakeup_start;
    clearWakeupWait();
    if(waiting)
        stopSession(false);
    emit autoConnectChanged();
}

QmlBackend::DisplayServer QmlBackend::displayServer(const QString &id) const
{
    const auto discovered = discovery_manager.GetHosts();
    for (const auto &console : libraryConsoles(discovered)) {
        if (console.id.compare(id, Qt::CaseInsensitive) != 0)
            continue;
        using Place = LibraryConsole::Place;
        DisplayServer server;
        server.valid = true;
        server.discovered = console.place == Place::Nearby;
        server.registered = console.registered.has_value() || console.place == Place::Internet;
        server.registered_host = console.registered.value_or(RegisteredHost());
        if (server.discovered)
            server.discovery_host = discovered.at(console.nearby);
        if (!console.manual.isEmpty())
            server.manual_host = console.manual.first();
        else if (console.place == Place::Away)
            // Not saved as added by address, only tried there
            server.manual_host = ManualHost(-1, server.registered_host.GetLastAddress(), true, server.registered_host.GetServerMAC());
        // One that is registered and at home is only played over the internet when asked to
        if (console.psn_host && (console.place == Place::Internet || !console.registered)) {
            server.psn_host = *console.psn_host;
            server.duid = server.psn_host.GetDuid();
        }
        return server;
    }
    return {};
}

bool QmlBackend::sendWakeup(const DisplayServer &server)
{
    if (!server.registered)
        return false;
    return sendWakeup(server.GetHostAddr(), server.registered_host.GetRPRegistKey());
}

bool QmlBackend::sendWakeup(const QString &host, const QByteArray &regist_key)
{
    try {
        discovery_manager.SendWakeup(host, regist_key);
        return true;
    } catch (const Exception &e) {
        emit error(tr("Wakeup failed"), tr("Failed to send Wakeup packet:\n%1").arg(e.what()));
        return false;
    }
}

void QmlBackend::setAllowJoystickBackgroundEvents()
{
    ControllerManager::GetInstance()->SetAllowJoystickBackgroundEvents(settings->GetAllowJoystickBackgroundEvents());
}

void QmlBackend::setIsAppActive()
{
    ControllerManager::GetInstance()->SetIsAppActive(window->isActive());
}

uint32_t QmlBackend::getStreamShortcut() const
{
    if(!settings->GetStreamMenuEnabled())
        return 0;
	uint32_t stream_menu_shortcut1 = settings->GetStreamMenuShortcut1();
	if(stream_menu_shortcut1 > 0)
		stream_menu_shortcut1 = 1 << (stream_menu_shortcut1 - 1);
	uint32_t stream_menu_shortcut2 = settings->GetStreamMenuShortcut2();
	if(stream_menu_shortcut2 > 0)
		stream_menu_shortcut2 = 1 << (stream_menu_shortcut2 - 1);
	uint32_t stream_menu_shortcut3 = settings->GetStreamMenuShortcut3();
	if(stream_menu_shortcut3 > 0)
		stream_menu_shortcut3 = 1 << (stream_menu_shortcut3 - 1);
	uint32_t stream_menu_shortcut4 = settings->GetStreamMenuShortcut4();
	if(stream_menu_shortcut4 > 0)
		stream_menu_shortcut4 = 1 << (stream_menu_shortcut4 - 1);
    uint32_t shortcut = stream_menu_shortcut1 | stream_menu_shortcut2 | stream_menu_shortcut3 | stream_menu_shortcut4;
    return shortcut;
}

void QmlBackend::updateStreamShortcut()
{
    uint32_t shortcut = getStreamShortcut();
    for (const auto &controller : std::as_const(controllers)) {
       controller->setEscapeShortcut(shortcut);
    }
}

void QmlBackend::updateControllers()
{
    bool changed = false;
    QMap<QString,QString> controller_mappings = settings->GetControllerMappings();
    for (auto it = controllers.begin(); it != controllers.end();) {
        if (ControllerManager::GetInstance()->GetAvailableControllers().contains(it.key())) {
            it++;
            continue;
        }
        if(it.key() == controller_mapping_id)
        {
            controller_mapping_controller = nullptr;
            controllerMappingQuit();
        }
        QString vidpid = it.value()->GetVIDPID();
        QString guid = it.value()->GetGUID();
        it.value()->deleteLater();
        it = controllers.erase(it);
        changed = true;
    }
    uint32_t stream_shortcut = getStreamShortcut();
    for (auto id : ControllerManager::GetInstance()->GetAvailableControllers()) {
        if (controllers.contains(id))
            continue;
        auto controller = ControllerManager::GetInstance()->OpenController(id);
        if (!controller)
            continue;
        controllers[id] = new QmlController(controller, stream_shortcut ,window, this);
        QString vidpid = controller->GetVIDPIDString();
        QString guid = controller->GetGUIDString();
        QStringList existing_vidpid;
        if(controller_guids_to_update.contains(vidpid))
            existing_vidpid.append(controller_guids_to_update.value(vidpid));
        existing_vidpid.append(guid);
        controller_guids_to_update.insert(vidpid, existing_vidpid);
        // replace old guid with new vid/pid
        if(controller_mappings.contains(guid))
        {
            QString old_mapping = controller_mappings.value(guid);
            qsizetype guid_string_length = old_mapping.indexOf(",") + 1;
            old_mapping.remove(0, guid_string_length);
            settings->RemoveControllerMapping(guid);
            settings->SetControllerMapping(vidpid, old_mapping);
            qCInfo(chiakiGui) << "Migrated controller mapping from platform-specific GUID: " << guid << " to platform-agnostic VID/PID: " << vidpid;
        }
        controller_guids_to_update.insert(vidpid, existing_vidpid);
        connect(controller, &Controller::UpdatingControllerMapping, this, &QmlBackend::controllerMappingUpdate);
        connect(controller, &Controller::NewButtonMapping, this, &QmlBackend::controllerMappingChangeButton);
        changed = true;
    }
    updateNavigators();
    if (changed)
        emit controllersChanged();
}

void QmlBackend::updateNavigators()
{
    const StreamPlayers *players = session ? session->GetPlayers() : nullptr;
    for (auto it = controllers.cbegin(); it != controllers.cend(); ++it)
        it.value()->setNavigates(!players || players->MayNavigate(it.key()));
}

void QmlBackend::setControllerMappingDefaultMapping(bool is_default_mapping)
{
    if(controller_mapping_default_mapping != is_default_mapping)
    {
        controller_mapping_default_mapping = is_default_mapping;
        emit controllerMappingDefaultMappingChanged();
    }
}

void QmlBackend::setControllerMappingAltered(bool altered)
{
    if(controller_mapping_altered != altered)
    {
        controller_mapping_altered = altered;
        emit controllerMappingAlteredChanged();
    }
}

void QmlBackend::setControllerMappingInProgress(bool is_in_progress)
{
    if(controller_mapping_in_progress != is_in_progress)
    {
        controller_mapping_in_progress = is_in_progress;
        emit controllerMappingInProgressChanged();
    }
}

void QmlBackend::setEnableAnalogStickMapping(bool enabled)
{
    if(enable_analog_stick_mapping != enabled)
    {
        controller_mapper.SetSticks(enabled);
        enable_analog_stick_mapping = enabled;
        emit enableAnalogStickMappingChanged();
    }
}

// For the settings of another profile, where the controllers stay connected
void QmlBackend::applyControllerMappingsAgain()
{
    const QMap<QString, QString> saved = settings->GetControllerMappings();
    for (const auto &controller : std::as_const(controllers)) {
        const QString vidpid = controller->GetVIDPID(), guid = controller->GetGUID();
        if (saved.contains(vidpid)) {
            QStringList &guids = controller_guids_to_update[vidpid];
            if (!guids.contains(guid))
                guids.append(guid);
        } else if (const QString original = controller_mapping_original_controller_mappings.value(guid); !original.isEmpty()) {
            if (SDL_AddGamepadMapping(original.toUtf8().constData()) < 0)
                qCWarning(chiakiGui) << "Error restoring the controller mapping for guid:" << guid << SDL_GetError();
        }
    }
    updateControllerMappings();
}

void QmlBackend::updateControllerMappings()
{
    if(SDL_WasInit(SDL_INIT_GAMEPAD)==0)
        return;
    QMap<QString,QString> controller_mappings = settings->GetControllerMappings();
    QStringList mapping_vidpids = controller_mappings.keys();
    for(int i=0; i<mapping_vidpids.length(); i++)
    {
        QString vidpid = mapping_vidpids.at(i);
        if(!controller_guids_to_update.contains(vidpid))
            continue;
        QStringList guids_to_update = controller_guids_to_update.value(vidpid);
        for(int j=0; j<guids_to_update.length(); j++)
        {
            QString guid = guids_to_update.at(j);
            if(!controller_mapping_original_controller_mappings.contains(guid))
            {
                const SDL_GUID real_guid = SDL_StringToGUID(guid.toUtf8().constData());
                char *mapping = SDL_GetGamepadMappingForGUID(real_guid);
                QString original_controller_mapping(mapping);
                SDL_free(mapping);
                if(original_controller_mapping.isEmpty())
                {
                    qCWarning(chiakiGui) << "Error retrieving controller mapping of GUID " << guid << "with error: " << SDL_GetError();
                    return;
                }
                controller_mapping_original_controller_mappings.insert(guid, original_controller_mapping);
            }
            QString controller_mapping_to_add = RepairControllerMapping(controller_mappings.value(vidpid), controller_mapping_original_controller_mappings.value(guid));
            controller_mapping_to_add.prepend(QString("%1,").arg(guid));
            int result = SDL_AddGamepadMapping(controller_mapping_to_add.toUtf8().constData());
            switch(result)
            {
                case -1:
                    qCWarning(chiakiGui) << "Error setting controller mapping for guid: " << guid << " with error: " << SDL_GetError();
                    break;
                case 0:
                    qCInfo(chiakiGui) << "Updated controller mapping for guid: " << guid;
                    break;
                case 1:
                    qCInfo(chiakiGui) << "Added controller mapping for guid: " << guid;
                    break;
                default:
                    qCInfo(chiakiGui) << "Unidentified problem mapping for guid: " << guid;
                    break;
            }
        }
        controller_guids_to_update.remove(vidpid);
    }
}

void QmlBackend::creatingControllerMapping(bool creating_controller_mapping)
{
    ControllerManager::GetInstance()->creatingControllerMapping(creating_controller_mapping);
}

// What the held buttons press for the player. One that presses nothing is still waited for to be let go of
QStringList QmlBackend::PlayerMappingHeld() const
{
    QStringList held = PlayerButtons::Pressing(player_mapping_saved, player_mapping_held);
    for(const QString &button : player_mapping_held)
        if(std::ranges::none_of(player_mapping_saved, [&button](const QStringList &buttons) { return buttons.contains(button); }))
            held.append(PlayerButtons::MapperInput(button));
    return held;
}

bool QmlBackend::mapPlayerButtons(int seat, const QString &vidpid)
{
    if(controller_mapping_in_progress || seat < 0 || seat >= PlayerButtons::players)
        return false;
    QmlController *chosen = session ? controllers.value(session->GetPlayers()->SeatDevice(seat)) : nullptr;
    for(auto it = controllers.cbegin(); !chosen && it != controllers.cend(); ++it)
        if(it.value()->GetVIDPID() == vidpid)
            chosen = it.value();
    if(!chosen)
        return false;
    controller_mapping_seat = seat;
    controllerMappingUpdate(chosen->GetController());
    if(!controller_mapping_in_progress)
        controller_mapping_seat = -1;
    return controller_mapping_in_progress;
}

void QmlBackend::beginPlayerMapping(int seat)
{
    controller_mapping_seat = std::clamp(seat, 0, PlayerButtons::players - 1);
    beginControllerMapping(false);
}

void QmlBackend::beginControllerMapping(bool reset_mapping)
{
    controller_mapping_reset_requested = reset_mapping;
    creatingControllerMapping(true);
}

void QmlBackend::controllerMappingChangeButton(QString button)
{
    if(!controller_mapping_in_progress || !controller_mapping_controller)
        return;
    controller_mapper.InputPressed(button);
}

void QmlBackend::controllerMappingEdited()
{
    if(!controller_mapping_in_progress)
        return;
    if(controller_mapping_seat >= 0)
    {
        setControllerMappingAltered(PlayerButtons::FromMapper(controller_mapper.Inputs()) != player_mapping_saved);
        return;
    }
    ControllerInputs next = controller_mapping_swapped ? SwapFaceButtons(controller_mapper.Inputs()) : controller_mapper.Inputs();
    // What isn't a button, such as the platform, stays as it was
    for(auto it = controller_mapping_applied_controller_mappings.cbegin(); it != controller_mapping_applied_controller_mappings.cend(); ++it)
        if(!IsControllerInput(it.key()))
            next.insert(it.key(), it.value());
    controller_mapping_controller_mappings = next;
    setControllerMappingAltered(next != controller_mapping_applied_controller_mappings);
}

// Each change is kept as soon as it is made, so that nothing is lost when the controller goes away
void QmlBackend::controllerMappingSave()
{
    if(!controller_mapping_in_progress)
        return;
    if(controller_mapping_seat >= 0)
    {
        // The same buttons as the controller's are the controller's
        player_mapping_saved = PlayerButtons::FromMapper(controller_mapper.Inputs());
        settings->SetPlayerButtons(controller_mapping_seat, controller_mapper.IsDefault() ? QString() : PlayerButtons::Saved(player_mapping_saved));
        setControllerMappingAltered(false);
        return;
    }
    if(controller_mapper.IsDefault())
        restoreOriginalControllerMapping();
    else
        controllerMappingApply();
    controller_mapping_applied_controller_mappings = controller_mapping_controller_mappings;
    setControllerMappingAltered(false);
}

void QmlBackend::controllerMappingUpdate(Controller *controller)
{
    if(SDL_WasInit(SDL_INIT_GAMEPAD)==0)
        return;
    if(controller_mapping_in_progress)
        return;
    controller_mapping_controller = controller;
    // A player's own buttons don't change what Steam made of the controller
    if(controller->IsSteamVirtual() && !controller_mapping_reset_requested && controller_mapping_seat < 0)
    {
        controllerMappingQuit();
        emit controllerMappingSteamControllerSelected();
        return;
    }
    controller_mapping_id = controller->GetDeviceID();
    char *mapping = SDL_GetGamepadMapping(controller->GetController());
    QString original_controller_mapping(mapping);
    qCInfo(chiakiGui) << "Original controller mapping: " << original_controller_mapping;
    SDL_free(mapping);
    if(original_controller_mapping.isEmpty())
    {
        qCWarning(chiakiGui) << "Error retrieving controller mapping " << SDL_GetError();
        controller_mapping_id = -1;
        controller_mapping_controller = nullptr;
        return;
    }
    const ControllerMapping read_mapping = ControllerMapping::Read(original_controller_mapping);
    if(read_mapping.guid.isEmpty() || read_mapping.name.isEmpty())
    {
        qCWarning(chiakiGui) << "Received invalid Mapping List";
        controller_mapping_id = -1;
        controller_mapping_controller = nullptr;
        return;
    }
    controller_mapping_controller_guid = read_mapping.guid;
    controller_mapping_controller_vid_pid = controller_mapping_controller->GetVIDPIDString();
    if(!controller_mapping_original_controller_mappings.contains(controller_mapping_controller_guid))
    {
        setControllerMappingDefaultMapping(true);
        controller_mapping_original_controller_mappings.insert(controller_mapping_controller_guid, original_controller_mapping);
    }
    controller_mapping_controller_type = read_mapping.name;
    if(controller_mapping_controller_type == "*")
    {
        controller_mapping_controller_type = controller_mapping_controller->GetType();
        if(controller_mapping_controller_type.isEmpty())
            controller_mapping_controller_type = QString("Unidentified Controller");
    }
    controller_mapping_controller_mappings = read_mapping.entries;
    controller_mapping_applied_controller_mappings = controller_mapping_controller_mappings;
    // The mapper shows what the buttons do, with the names they count by
    controller_mapping_swapped = controller->SwapsFaceButtons();
    const bool by_label = controller_mapping_swapped || original_controller_mapping.contains("hint:SDL_GAMECONTROLLER_USE_BUTTON_LABELS");
    ControllerInputs inputs = ParseControllerInputs(original_controller_mapping);
    ControllerInputs defaults = ParseControllerInputs(controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid));
    if(controller_mapping_swapped)
    {
        inputs = SwapFaceButtons(inputs);
        defaults = SwapFaceButtons(defaults);
    }
    // A player's buttons count by what the controller sends, where Back already is the touchpad
    controller_mapper.SetHasTouchpad(controller_mapping_seat >= 0 || controller->HasTouchpad());
    if(controller_mapping_seat >= 0)
    {
        const QString saved = settings->GetPlayerButtons(controller_mapping_seat);
        player_mapping_saved = saved.isEmpty() ? PlayerButtons::Standard() : PlayerButtons::Read(saved);
        player_mapping_held = HeldControls(controller->GetState());
        player_mapping_wanted = false;
        controller_mapper.Load(controller_mapping_controller_vid_pid, controller_mapping_controller_type + ' ' + controller->GetType(),
            PlayerButtons::ForMapper(player_mapping_saved), PlayerButtons::ForMapper(PlayerButtons::Standard()), by_label,
            PlayerButtons::Controls(), controller_mapping_seat + 1);
        controller_mapper.SetHeld(PlayerMappingHeld());
        connect(controller, &Controller::StateChanged, &controller_mapper, [this, controller] {
            const QStringList held = HeldControls(controller->GetState());
            for(const QString &control : held)
            {
                if(!player_mapping_wanted || player_mapping_held.contains(control) || !PlayerButtons::Controls().contains(control))
                    continue;
                player_mapping_wanted = false;
                player_mapping_held = held;
                controller_mapper.InputPressed(PlayerButtons::MapperInput(control));
                break;
            }
            player_mapping_held = held;
            controller_mapper.SetHeld(PlayerMappingHeld());
        });
    }
    else
    {
        controller_mapper.Load(controller_mapping_controller_vid_pid, controller_mapping_controller_type + ' ' + controller->GetType(), inputs, defaults, by_label);
        connect(controller, &Controller::StateChanged, &controller_mapper, [this, controller] {
            QStringList held = HeldControls(controller->GetState());
            // The chips are SDL's buttons: there Back gave the touchpad and Misc 1 gave Create
            if(controller->MovesTouchpad())
                for(QString &control : held)
                    control = control == QLatin1String("touchpad") ? QStringLiteral("back") : control == QLatin1String("back") ? QStringLiteral("misc1") : control;
            controller_mapper.SetHeld(held);
        });
    }
    emit currentControllerTypeChanged();
    setControllerMappingInProgress(true);
}

void QmlBackend::controllerMappingReset()
{
    restoreOriginalControllerMapping();
    controllerMappingQuit();
}

void QmlBackend::restoreOriginalControllerMapping()
{
    if(!controller_mapping_original_controller_mappings.contains(controller_mapping_controller_guid) || SDL_WasInit(SDL_INIT_GAMEPAD)==0 || !settings->GetControllerMappings().keys().contains(controller_mapping_controller_vid_pid))
        return;
    settings->RemoveControllerMapping(controller_mapping_controller_vid_pid);
    int result = SDL_AddGamepadMapping(controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid).toUtf8().constData());
    switch(result)
    {
        case -1:
            qCWarning(chiakiGui) << "Error setting controller mapping for guid: " << controller_mapping_controller_guid << " with error: " << SDL_GetError();
            break;
        case 0:
            qCInfo(chiakiGui) << "Updated controller mapping for guid: " << controller_mapping_controller_guid;
            break;
        case 1:
            qCInfo(chiakiGui) << "Added controller mapping for guid: " << controller_mapping_controller_guid;
            break;
        default:
            qCInfo(chiakiGui) << "Unidentified problem mapping for guid: " << controller_mapping_controller_guid;
            break;
    }
}

void QmlBackend::controllerMappingQuit()
{
    controller_mapper.Flush();
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(false);
    else
        creatingControllerMapping(false);
    controller_mapping_reset_requested = false;
    controller_mapping_seat = -1;
    player_mapping_saved.clear();
    player_mapping_held.clear();
    player_mapping_wanted = false;
    setEnableAnalogStickMapping(false);
    if(controller_mapping_controller)
        disconnect(controller_mapping_controller, &Controller::StateChanged, &controller_mapper, nullptr);
    controller_mapping_controller = nullptr;
    setControllerMappingDefaultMapping(false);
    setControllerMappingAltered(false);
    controller_mapping_id = -1;
    controller_mapping_controller_guid.clear();
    controller_mapping_controller_vid_pid.clear();
    controller_mapping_controller_type.clear();
    controller_mapping_controller_mappings.clear();
    controller_mapping_applied_controller_mappings.clear();
    controller_mapper.Unload();
    setControllerMappingInProgress(false);
    emit currentControllerTypeChanged();
}

void QmlBackend::controllerMappingApply()
{
    const QString new_controller_mapping = ControllerMapping{controller_mapping_controller_guid, controller_mapping_controller_type, controller_mapping_controller_mappings}.Saved();
    // if user actually reset to default manually, reset mapping, else add
    if(new_controller_mapping == controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid))
    {
        settings->RemoveControllerMapping(controller_mapping_controller_vid_pid);
        int result = SDL_AddGamepadMapping(controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid).toUtf8().constData());
        switch(result)
        {
            case -1:
                qCWarning(chiakiGui) << "Error setting controller mapping for guid: " << controller_mapping_controller_guid << " with error: " << SDL_GetError();
                break;
            case 0:
                qCInfo(chiakiGui) << "Updated controller mapping for guid: " << controller_mapping_controller_guid;
                break;
            case 1:
                qCInfo(chiakiGui) << "Added controller mapping for guid: " << controller_mapping_controller_guid;
                break;
            default:
                qCInfo(chiakiGui) << "Unidentified problem mapping for guid: " << controller_mapping_controller_guid;
                break;
        }
    }
    else
    {
        QStringList existing_vidpid;
        if(controller_guids_to_update.contains(controller_mapping_controller_vid_pid))
            existing_vidpid.append(controller_guids_to_update.value(controller_mapping_controller_vid_pid));
        if(!existing_vidpid.contains(controller_mapping_controller_guid))
            existing_vidpid.append(controller_mapping_controller_guid);
        controller_guids_to_update.insert(controller_mapping_controller_vid_pid, existing_vidpid);
        settings->SetControllerMapping(controller_mapping_controller_vid_pid, new_controller_mapping);
    }
}

void QmlBackend::updateDiscoveryHosts()
{
    // Wakeup console that we are currently connecting to
    for (const auto &host : discovery_manager.GetHosts()) {
        if (!host.IsAt(session_info.host))
            continue;
        if (host.ps5 != chiaki_target_is_ps5(session_info.target))
            continue;
        if (!settings->GetRegisteredHostRegistered(host.GetHostMAC()))
            continue;
        auto registered = settings->GetRegisteredHost(host.GetHostMAC());
        if (registered.GetRPRegistKey() == session_info.regist_key) {
            if(wakeup_start && session && host.state == DiscoveryHostState::Ready)
            {
                wakeup_mac = {};
                wakeup_start = false;
                wakeup_start_timer->stop();
                startSession(true);
            }
            else if(host.state == DiscoveryHostState::Standby && session && session->IsConnecting())
            {
                sendWakeup(host.host_addr, registered.GetRPRegistKey());
                wakeup_mac = host.GetHostMAC();
                waking_consoles.Add(wakeup_mac);
                break;
            }
        }
    }
    connectNearby();
    emit hostsChanged();
}

void QmlBackend::prepareStartupPresentation(bool present_warmup)
{
    if (!window)
        return;

    const auto &connect_info = session_info;
    if (present_warmup && connect_info.video_profile.width > 0 && connect_info.video_profile.height > 0)
        window->presentStartupWarmupFrame(connect_info.video_profile.width,
                                          connect_info.video_profile.height,
                                          connect_info.video_profile.codec == CHIAKI_CODEC_H265_HDR);
}

void QmlBackend::applyStartupWindowSizing()
{
    if (!window)
        return;

    const auto &connect_info = session_info;
    if (window->windowState() == Qt::WindowFullScreen || window->keepsStreamWindow())
        return;

    if(settings->GetWindowType() == WindowType::CustomResolution)
    {
        window->resize(settings->GetCustomResolutionWidth(), settings->GetCustomResolutionHeight());
        window->setMaximumSize(QSize(settings->GetCustomResolutionWidth(), settings->GetCustomResolutionHeight()));
    }
    else if(settings->GetWindowType() == WindowType::AdjustableResolution)
    {
        window->normalTime();
        if(!settings->GetStreamGeometry().isEmpty())
            window->setGeometry(settings->GetStreamGeometry());
    }
    else if (connect_info.video_profile.width > 0 && connect_info.video_profile.height > 0)
    {
        window->resize(connect_info.video_profile.width, connect_info.video_profile.height);
    }
}

#if CHIAKI_GUI_ENABLE_STEAM_SHORTCUT
QString QmlBackend::getExecutable() {
#if defined(Q_OS_LINUX)
    //Check for flatpak
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString flatpakId = env.value("FLATPAK_ID");
    QString appImagePath = env.value("APPIMAGE");
    if (!flatpakId.isEmpty()) {
        return QString("flatpak");
    }
    if (!appImagePath.isEmpty())
        return appImagePath;
#endif
    return QCoreApplication::applicationFilePath();
}

void QmlBackend::createSteamShortcut(QString shortcutName, QString launchOptions, const QJSValue &callback, QString steamDir)
{
    QJSValue cb = callback;
    QString controller_layout_workshop_id = "3049833406";
    QMap<QString, const QPixmap*> artwork;
    auto landscape = QPixmap(":/icons/steam_landscape.png");
    auto portrait = QPixmap(":/icons/steam_portrait.png");
    QImageReader reader;
    reader.setAllocationLimit(512);
    reader.setFileName(":/icons/steam_hero.png");
    auto hero = QPixmap::fromImageReader(&reader);
    auto icon = QPixmap(":/icons/steam_icon.png");
    auto logo = QPixmap(":/icons/steam_logo.png");
    artwork.insert("landscape", &landscape);
    artwork.insert("portrait", &portrait);
    artwork.insert("hero", &hero);
    artwork.insert("icon", &icon);
    artwork.insert("logo", &logo);
    
    auto infoLambda = [callback](const QString &infoMessage) {
        QJSValue icb = callback;
        if (icb.isCallable())
            icb.call({infoMessage, true, false});
    };

    auto errorLambda = [callback](const QString &errorMessage) {
        QJSValue icb = callback;
        if (icb.isCallable())
            icb.call({errorMessage, false, true});
    };
    SteamTools* steam_tools = new SteamTools(infoLambda, errorLambda, steamDir);
    bool steamExists = steam_tools->steamExists();
    if(!steamExists)
    {
        if (cb.isCallable())
            cb.call({QString("[E] Steam does not exist, cannot create Steam Shortcut"), false, true});
        delete steam_tools;
        return;
    }

    QString executable = getExecutable();
    if(executable == "flatpak")
    {
        const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QString flatpakId = env.value("FLATPAK_ID");
        launchOptions.prepend(QString("run %1 ").arg(flatpakId));
    }
    SteamShortcutEntry newShortcut = steam_tools->buildShortcutEntry(std::move(shortcutName), std::move(executable), std::move(launchOptions), std::move(artwork));

    QVector<SteamShortcutEntry> shortcuts = steam_tools->parseShortcuts();
    bool found = false;
    for (auto& map : shortcuts) {
        if (map.getExe() == newShortcut.getExe() && map.getLaunchOptions() == newShortcut.getLaunchOptions()) {
            // Replace the entire map with the new one
            
            if (cb.isCallable())
                cb.call({QString("[I] Updating Steam entry"), true, false});
            map = newShortcut;
            found = true;
            break;  // Stop iterating once a match is found
        }
    }

   //If we didn't find it to update, let's add it to the end
    if (!found) {
        if (cb.isCallable())
            cb.call({QString("[I] Adding Steam entry ") + QString(newShortcut.getAppName().toStdString().c_str()), false, true});
        shortcuts.append(newShortcut);
    }
    steam_tools->updateShortcuts(std::move(shortcuts));
    steam_tools->updateControllerConfig(newShortcut.getAppName(), std::move(controller_layout_workshop_id));
    if (!found)
    {
        if (cb.isCallable())
            cb.call({QString("[I] Added Steam entry: ") + QString(newShortcut.getAppName().toStdString().c_str()), true, true});
    }
    else
    {
        if (cb.isCallable())
            cb.call({QString("[I] Updated Steam entry: ") + QString(newShortcut.getAppName().toStdString().c_str()), true, true});
    }
    delete steam_tools;
}
#endif

QString QmlBackend::openPsnLink()
{
    QUrl url = psnLoginUrl();
    QDesktopServices::openUrl(url);
    url = psnLoginUrl();
    return QString(url.toEncoded());
}

QString QmlBackend::openPlaceboOptionsLink()
{
    const QUrl url("https://libplacebo.org/options/");
    QDesktopServices::openUrl(url);
    return QString(url.toEncoded());
}

bool QmlBackend::checkPsnRedirectURL(const QUrl &url) const
{
    return url.toString().startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE));
}

void QmlBackend::initPsnAuth(const QUrl &url, const QJSValue &callback)
{
    const QJSValue cb = callback;
    if (!url.toString().startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE)))
    {
        if (cb.isCallable())
            cb.call({QString("[E] Invalid URL: Please make sure you have copy and pasted the URL correctly."), false, true});
        return;
    }
    const QString code = QUrlQuery(url).queryItemValue("code");
    if (code.isEmpty())
    {
        if (cb.isCallable())
            cb.call({QString("[E] Invalid code from redirect url."), false, true});
        return;
    }
    PSNAccountID *psnId = new PSNAccountID(settings, this);
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this](const QString &accountId) { account_changes->SignedIn(SavedAccounts::IdOf(accountId), QString()); });
    connect(psnId, &PSNAccountID::AccountIDError, this, [cb](const QString &error) {
        if (cb.isCallable())
            cb.call({error, false, true});
    });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [cb](const QString &accountId) {
        if (cb.isCallable())
            cb.call({QString("[I] PSN Remote Connection Tokens Generated."), true, true, accountId});
    });
    connect(psnId, &PSNAccountID::Finished, psnId, &QObject::deleteLater);
    psnId->GetPsnAccountId(code);
    emit psnTokenChanged();
}

void QmlBackend::stopNatCheck()
{
    const bool running = nat_future.isRunning();
    nat_stop.request_stop();
    nat_future.waitForFinished();
    nat_run++;
    if (running)
        emit natTypeChecked(QString());
}

void QmlBackend::checkNatType()
{
    if (nat_future.isRunning())
        return;
    if (!core->IsOpen()) {
        emit natTypeChecked(tr("Couldn't find out. Restart chiaki-ng and try again."));
        return;
    }
    nat_stop = {};
    nat_future = QtConcurrent::run([this, library = core.get(), run = nat_run, stop = nat_stop.token()] {
        const auto checked = library->Chiaki().play().nat_type(stop);
        QString text;
        if (!checked)
            text = tr("Couldn't find out. Check the internet connection.");
        else if (checked.value() == libchiaking::play::NatType::type1)
            text = tr("Type 1: open, connected directly");
        else if (checked.value() == libchiaking::play::NatType::type2)
            text = tr("Type 2: moderate, behind a router that works for playing away from home");
        else
            text = tr("Type 3: strict, playing away from home may not connect");
        QMetaObject::invokeMethod(this, [this, run, text] {
            if (run == nat_run)
                emit natTypeChecked(text);
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::startQrSignIn(bool adding)
{
    // This computer is another device to each account
    qr_sign_in.Start(core.get(), adding ? QString() : settings->GetPsnDeviceId());
}

// A console's hardware id from the hex QML has, or all zeros when it isn't one
static HostMAC MacFromHex(const QString &hex)
{
    const QByteArray bytes = QByteArray::fromHex(hex.toUtf8());
    return bytes.size() == 6 ? HostMAC(reinterpret_cast<const uint8_t *>(bytes.constData())) : HostMAC();
}

QVariantMap QmlBackend::takionVersions(bool ps5) const
{
    const auto generation = ps5 ? consoles::Generation::ps5 : consoles::Generation::ps4;
    QVariantList versions;
    for (const auto version : libchiaking::play::DeveloperTuning::implemented_protocol_versions(generation))
        versions.append(static_cast<int>(version));
    return {
        {"versions", versions},
        {"built", static_cast<int>(libchiaking::play::DeveloperTuning::built_protocol_version(generation))},
    };
}

int QmlBackend::consoleTakionVersion(const QString &mac) const
{
    return static_cast<int>(settings->GetConsoleTakionVersion(MacFromHex(mac)));
}

void QmlBackend::setConsoleTakionVersion(const QString &mac, int version)
{
    settings->SetConsoleTakionVersion(MacFromHex(mac), static_cast<unsigned int>(std::max(version, 0)));
}

bool QmlBackend::renameConsole(const QString &mac, const QString &name)
{
    const QString trimmed = name.trimmed();
    const auto console = core->FindConsole(MacFromHex(mac));
    if (!console || trimmed.isEmpty()) {
        emit error(tr("Rename Failed"), tr("This console can't be renamed."));
        return false;
    }
    if (!console->rename(trimmed.toStdString())) {
        emit error(tr("Rename Failed"), tr("\"%1\" can't be used as a console name.").arg(trimmed));
        return false;
    }
    // The core saved the new name to Settings
    emit hostsChanged();
    return true;
}

void QmlBackend::stopTitleWork()
{
    title_stop.request_stop();
    title_future.waitForFinished();
    recent_stop.request_stop();
    recent_future.waitForFinished();
    // Answers already on their way belong to the core or account that is going
    title_run++;
}

void QmlBackend::loadRecentlyPlayed(bool force)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (recent_future.isRunning() || (!force && recently_played_at && now - recently_played_at < 60000))
        return;
    core->ReloadSignIn();
    const auto user = core->PsnAppUser();
    if (!user)
        return;
    recent_stop = {};
    recent_future = QtConcurrent::run([this, library = core.get(), user, run = title_run, stop = recent_stop.token()] {
        auto played = library->Chiaki().consoles().recently_played(*user, stop);
        if (!played || stop.stop_requested())
            return;
        QHash<QString, std::vector<consoles::InstalledTitle>> titles;
        QVariantMap shown;
        for (auto &entry : played.value()) {
            if (!entry.console)
                continue;
            const QString mac = CoreLibrary::MacOf(*entry.console).ToString();
            QVariantList list;
            for (const auto &title : entry.titles) {
                QVariantMap item;
                item.insert("name", QString::fromStdString(title.name()));
                item.insert("cover", QString::fromStdString(title.cover_url()));
                item.insert("titleId", QString::fromStdString(title.title_id()));
                if (title.last_used())
                    item.insert("lastPlayed", static_cast<qint64>(std::chrono::duration_cast<std::chrono::milliseconds>(
                        title.last_used()->at.time_since_epoch()).count()));
                list.append(item);
            }
            shown.insert(mac, list);
            titles.insert(mac, std::move(entry.titles));
        }
        QMetaObject::invokeMethod(this, [this, run, titles = std::move(titles), shown = std::move(shown)] {
            if (run != title_run)
                return;
            // Only a successful answer waits a minute before asking again
            recently_played_at = QDateTime::currentMSecsSinceEpoch();
            recent_titles = titles;
            recently_played = shown;
            emit recentlyPlayedChanged();
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::continueTitle(const QString &mac, const QString &titleId, bool over_internet)
{
    if (title_future.isRunning()) {
        emit titleStartProgress(mac, QStringLiteral("failed"), tr("Wait for the game that is starting."));
        return;
    }
    const auto console = core->FindConsole(MacFromHex(mac));
    const auto user = core->PsnAppUser();
    const auto titles = recent_titles.value(mac);
    const auto title = std::find_if(titles.begin(), titles.end(), [&titleId](const consoles::InstalledTitle &candidate) {
        return QString::fromStdString(candidate.title_id()) == titleId;
    });
    if (!console || !user || title == titles.end()) {
        emit titleStartProgress(mac, QStringLiteral("failed"), tr("This game can't be started from here."));
        return;
    }
    emit titleStartProgress(mac, QStringLiteral("starting"), QString());
    title_stop = {};
    title_future = QtConcurrent::run([this, console, user, title = *title, mac, title_id = titleId, over_internet, run = title_run, stop = title_stop.token()] {
        const auto started = console->start(title, *user, nullptr, stop);
        if (stop.stop_requested())
            return;
        QString error;
        if (!started)
            error = started.error().reason == consoles::StartFailure::Reason::timed_out
                ? tr("The console didn't start the game in time.") : tr("PlayStation couldn't start the game.");
        else if (started.value() == consoles::StartState::failed)
            error = tr("The console couldn't start the game.");
        QMetaObject::invokeMethod(this, [this, mac, title_id, over_internet, run, error] {
            if (run != title_run)
                return;
            if (!error.isEmpty()) {
                emit titleStartProgress(mac, QStringLiteral("failed"), error);
                return;
            }
            emit titleStartProgress(mac, QStringLiteral("playing"), QString());
            // A stream that started meanwhile keeps going; the game is running on the console anyway
            if (session)
                return;
            // The game is running on the console: stream it, the way the card's Play button does
            // Looked up again, as the list may have changed meanwhile
            for (const QVariant &played : recently_played.value(mac).toList())
                if (played.toMap().value("titleId").toString() == title_id)
                    launched_title = played.toMap().value("name").toString();
            connectToHost(mac, over_internet);
        }, Qt::QueuedConnection);
    });
}

namespace
{
    QVariantMap CountsOf(const libchiaking::trophies::TrophyCounts &counts)
    {
        return {{"platinum", counts.platinum}, {"gold", counts.gold}, {"silver", counts.silver}, {"bronze", counts.bronze}};
    }

    QStringList PlatformNames(const std::vector<libchiaking::trophies::TrophyPlatform> &platforms)
    {
        using libchiaking::trophies::TrophyPlatform;
        QStringList names;
        for (const auto platform : platforms) {
            switch (platform) {
            case TrophyPlatform::ps3: names.append(QStringLiteral("PS3")); break;
            case TrophyPlatform::ps4: names.append(QStringLiteral("PS4")); break;
            case TrophyPlatform::ps5: names.append(QStringLiteral("PS5")); break;
            case TrophyPlatform::ps_vita: names.append(QStringLiteral("PS Vita")); break;
            case TrophyPlatform::pc: names.append(QStringLiteral("PC")); break;
            }
        }
        return names;
    }

    QString GradeName(libchiaking::trophies::Grade grade)
    {
        switch (grade) {
        case libchiaking::trophies::Grade::platinum: return QStringLiteral("platinum");
        case libchiaking::trophies::Grade::gold: return QStringLiteral("gold");
        case libchiaking::trophies::Grade::silver: return QStringLiteral("silver");
        case libchiaking::trophies::Grade::bronze: break;
        }
        return QStringLiteral("bronze");
    }
}

void QmlBackend::stopInvitationWork()
{
    invitation_stop.request_stop();
    invitation_future.waitForFinished();
    invitation_action_stop.request_stop();
    invitation_action_future.waitForFinished();
    for (auto &dismissal : invitation_dismissals)
        dismissal.waitForFinished();
    invitation_dismissals.clear();
    invitation_run++;
}

QList<AccountWork> QmlBackend::accountWork()
{
    return {
        {&title_stop, {title_future}},
        {&recent_stop, {recent_future}},
        {&trophy_stop, {trophy_future}},
        {&account_stop, {account_future}},
        {&invitation_stop, QList<QFuture<void>>{invitation_future} + invitation_dismissals},
        {&invitation_action_stop, {invitation_action_future}},
        {&psn_hosts_stop, {psn_hosts_future}},
        {&account_consoles_stop, {account_consoles_future}}};
}

// What was loaded for the account that is leaving, by signing out or as another signs in
void QmlBackend::forgetAccount()
{
    StopAccountWork(accountWork());
    stopTitleWork();
    stopTrophyWork();
    forgetAccountDetails();
    stopInvitationWork();
    // Nobody waits for a console to join any more
    emit invitationJoinProgress(QString(), QStringLiteral("stopped"), QString());
    // Nor for a game to start
    emit titleStartProgress(QString(), QString(), QString());
    // The voice chat belongs to the account it was joined with
    party_voice->AccountLeaves(QString(), account_changes->IsAskedFor());
    stopPsnHostsUpdate();
    stopAccountConsolesListing();
    psn_hosts.clear();
    recent_titles.clear();
    recently_played.clear();
    recently_played_at = 0;
    trophy_titles.clear();
    game_invitations.clear();
    shown_invitations.clear();
    seen_invitations.clear();
    unread_invitations = 0;
    emit hostsChanged();
    emit recentlyPlayedChanged();
    emit invitationsChanged();
}

// After signing in, as its sign-in is loaded or expires, and as another profile opens. The same account keeps
// its conversations and unsent messages.
void QmlBackend::updateSocial()
{
    if (core && core->IsOpen())
        social.SetUser(core->Chiaki(), libchiaking::AccountId::from_base64(settings->GetPsnAccountId().toStdString()), core->PsnAppUser());
    followParty();
}

void QmlBackend::followParty()
{
    const bool live = party_voice->Phase() == QLatin1String("live") && !party_voice->PartyId().isEmpty();
    social.Party()->SetTarget(live ? std::optional(PsnInvite::Target{.kind = libchiaking::consoles::InvitationTarget::Kind::party,
        .session_id = party_voice->PartyId().toStdString()}) : std::nullopt);
}

void QmlBackend::connectAlerts()
{
    auto *alerts = social.Alerts();
    connect(alerts, &PsnAlerts::invitationsWanted, this, &QmlBackend::loadInvitations);
    connect(alerts, &PsnAlerts::settingsChanged, this, [this, alerts] {
        // Nothing is written for somebody who never changed them
        if (alerts->Settings().ToJson() != PsnAlertSettings::FromJson(settings->GetPsnAlerts()).ToJson())
            settings->SetPsnAlerts(alerts->Settings().ToJson());
        countUnreadInvitations();
    });
    // The taskbar or dock says so where the window isn't in front
    connect(alerts, &PsnAlerts::raised, this, [this] {
        if (qGuiApp->applicationState() != Qt::ApplicationActive || window->visibility() == QWindow::Minimized)
            window->alert(0);
    });
    connect(window, &QWindow::visibilityChanged, alerts, [alerts](QWindow::Visibility visibility) {
        alerts->SetAway(visibility == QWindow::Minimized);
    });
    // While nothing would tell of new invitations, and while their page shows how full the sessions are
    invitation_timer = new QTimer(this);
    connect(invitation_timer, &QTimer::timeout, this, [this, alerts] {
        if (!alerts->IsListening() || alerts->IsListShown())
            loadInvitations();
    });
    invitation_timer->start(120000);
}

void QmlBackend::loadAlertSettings()
{
    social.Alerts()->SetSettings(PsnAlertSettings::FromJson(settings->GetPsnAlerts()));
}

// Unread, not yet seen on the Notifications page, and something to be told of
void QmlBackend::countUnreadInvitations()
{
    const auto &wanted = social.Alerts()->Settings();
    const int unread = static_cast<int>(std::count_if(shown_invitations.begin(), shown_invitations.end(), [&](const QVariant &shown) {
        const auto invitation = shown.toMap();
        return invitation["unread"].toBool() && !seen_invitations.contains(invitation["key"].toString()) && wanted.Wants(invitation["inviter"].toString(), true);
    }));
    if (unread == unread_invitations)
        return;
    unread_invitations = unread;
    emit invitationsChanged();
}

// The game that is streamed, to find its online session
PsnGameInvite::Game QmlBackend::streamedGame() const
{
    PsnGameInvite::Game game;
    const auto console = core->FindConsoleByKey(session_info.regist_key);
    if (console)
        game.console = console->hardware_id();
    game.platform = chiaki_target_is_ps5(session_info.target) ? libchiaking::consoles::GamePlatform::ps5 : libchiaking::consoles::GamePlatform::ps4;
    // Discovery rests while a stream runs, and over the internet the console can't be asked
    game.running = [console, away = !session_info.duid.isEmpty()](const auto &stop) -> std::optional<std::vector<std::string>> {
        if (!console || away || !console->check(stop))
            return std::nullopt;
        const auto title = console->running_title();
        return title && !title->title_id.empty() ? std::vector{title->title_id} : std::vector<std::string>();
    };
    return game;
}

void QmlBackend::markInvitationsSeen()
{
    for (const auto &invitation : game_invitations)
        seen_invitations.insert(QString::fromStdString(invitation.session_id));
    if (unread_invitations == 0)
        return;
    unread_invitations = 0;
    emit invitationsChanged();
}

void QmlBackend::loadInvitations()
{
    if (invitation_future.isRunning()) {
        invitations_wanted = true;
        return;
    }
    invitations_wanted = false;
    // The sign-in may only just have landed in Settings
    core->ReloadSignIn();
    const auto user = core->PsnAppUser();
    auto *alerts = social.Alerts();
    if (!user || !alerts->BeginListing())
        return;
    invitation_stop = {};
    invitation_future = QtConcurrent::run([this, alerts, library = core.get(), user, asked = alerts->Pause().Now(), run = invitation_run, stop = invitation_stop.token()] {
        auto listed = library->Chiaki().consoles().game_invitations(*user, stop);
        if (stop.stop_requested())
            return;
        if (!listed) {
            QMetaObject::invokeMethod(this, [this, alerts, run, asked, trouble = PsnTroubleOf(listed.error())] {
                if (run == invitation_run)
                    alerts->Listed(asked, trouble);
            }, Qt::QueuedConnection);
            return;
        }
        auto invitations = std::move(listed.value());
        std::sort(invitations.begin(), invitations.end(), [](const auto &a, const auto &b) { return a.sent > b.sent; });
        QVariantList shown;
        for (const auto &invitation : invitations) {
            using Joining = consoles::GameInvitation::Joining;
            shown.append(QVariantMap{
                {"key", QString::fromStdString(invitation.session_id)},
                {"party", invitation.kind == consoles::GameInvitation::Kind::party},
                {"inviter", PsnName(invitation.inviter)},
                {"session", PsnName(invitation.session_name)},
                {"sent", static_cast<qint64>(invitation.sent.time_since_epoch().count())},
                {"unread", invitation.unread},
                {"players", invitation.players},
                {"maxPlayers", invitation.max_players},
                {"joinable", invitation.joining == Joining::joinable},
                {"state", invitation.joining == Joining::already_joined ? QStringLiteral("joined")
                        : invitation.joining == Joining::full ? QStringLiteral("full")
                        : invitation.joining == Joining::joinable ? QStringLiteral("joinable") : QStringLiteral("closed")}});
        }
        QMetaObject::invokeMethod(this, [this, alerts, run, asked, invitations = std::move(invitations), shown] {
            if (run != invitation_run)
                return;
            alerts->Listed(asked, PsnTrouble::None);
            std::vector<consoles::GameInvitation> kept;
            QVariantList kept_shown;
            // One dismissed while this was on its way stays away
            for (const auto i : KeptInvitations(invitations, dismissed_notifications)) {
                kept.push_back(invitations[i]);
                kept_shown.append(shown[static_cast<qsizetype>(i)]);
            }
            game_invitations = std::move(kept);
            shown_invitations = kept_shown;
            countUnreadInvitations();
            emit invitationsChanged();
            if (invitations_wanted)
                QTimer::singleShot(1000, this, &QmlBackend::loadInvitations);
        }, Qt::QueuedConnection);
    });
}

// Where an invitation is now, since a poll may have changed the list
static auto InvitationOf(std::vector<consoles::GameInvitation> &invitations, const QString &key)
{
    return std::find_if(invitations.begin(), invitations.end(), [&key](const consoles::GameInvitation &invitation) {
        return QString::fromStdString(invitation.session_id) == key;
    });
}

void QmlBackend::joinInvitation(const QString &key, const QString &mac)
{
    const auto found = InvitationOf(game_invitations, key);
    if (found == game_invitations.end())
        return;
    joinOnConsole(key, found->kind == consoles::GameInvitation::Kind::party, mac);
}

void QmlBackend::movePartyVoice(const QString &mac)
{
    if (party_voice->Running() && !party_voice->PartyId().isEmpty())
        joinOnConsole(party_voice->PartyId(), true, mac);
}

// The key is the id of the game session or party
void QmlBackend::joinOnConsole(const QString &key, bool party, const QString &mac)
{
    const auto console = core->FindConsole(MacFromHex(mac));
    const auto user = core->PsnAppUser();
    if (!console || !user) {
        emit invitationJoinProgress(key, QStringLiteral("failed"), tr("Sign in with a QR code and register the console to join."));
        return;
    }
    if (invitation_action_future.isRunning()) {
        emit invitationJoinProgress(key, QStringLiteral("failed"), tr("Wait for the invitation that is being joined."));
        return;
    }
    emit invitationJoinProgress(key, QStringLiteral("joining"), QString());
    if (party)
        party_voice->ConsoleJoins(key);
    invitation_action_stop = {};
    invitation_action_future = QtConcurrent::run([this, library = core.get(), console, user, party, key, mac, run = invitation_run, stop = invitation_action_stop.token()] {
        const auto session_id = key.toStdString();
        const auto joined = party
            ? library->Chiaki().consoles().join_party_on(*console, *user, session_id, nullptr, stop)
            : library->Chiaki().consoles().join_on(*console, *user, session_id, nullptr, stop);
        if (stop.stop_requested())
            return;
        QString error;
        if (!joined) {
            using Reason = consoles::InvitationJoinFailure::Reason;
            switch (joined.error().reason) {
            case Reason::already_joined: error = tr("You're already in this session."); break;
            case Reason::full: error = tr("The session is full."); break;
            case Reason::session_ended:
            case Reason::invalid_session: error = tr("The session has ended."); break;
            case Reason::console_unavailable: error = tr("The console isn't available. Make sure it's on or in rest mode and signed in."); break;
            case Reason::timed_out: error = tr("The console didn't answer in time."); break;
            default: error = tr("The console couldn't join."); break;
            }
        }
        QMetaObject::invokeMethod(this, [this, run, key, mac, party, error] {
            if (run != invitation_run)
                return;
            if (!error.isEmpty()) {
                emit invitationJoinProgress(key, QStringLiteral("failed"), error);
                return;
            }
            emit invitationJoinProgress(key, QStringLiteral("joined"), QString());
            if (party)
                party_voice->ConsoleJoined(key);
            // A game joined on the console is played by streaming it; a party only moves its voice chat there
            if (party || session)
                return;
            connectToHost(mac);
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::dismissInvitation(const QString &key)
{
    const auto user = core->PsnAppUser();
    const auto found = InvitationOf(game_invitations, key);
    if (!user || found == game_invitations.end())
        return;
    const auto index = found - game_invitations.begin();
    const auto ids = found->notification_ids;
    dismissed_notifications.insert(ids.begin(), ids.end());
    game_invitations.erase(found);
    shown_invitations.removeAt(index);
    social.Alerts()->Forget(key);
    countUnreadInvitations();
    emit invitationsChanged();
    invitation_dismissals.removeIf([](const QFuture<void> &dismissal) { return dismissal.isFinished(); });
    invitation_dismissals.append(QtConcurrent::run([library = core.get(), user, ids, stop = invitation_stop.token()] {
        static_cast<void>(library->Chiaki().consoles().dismiss_invitations(*user, ids, stop));
    }));
}

void QmlBackend::stopTrophyWork()
{
    trophy_stop.request_stop();
    trophy_future.waitForFinished();
    trophy_run++;
}

void QmlBackend::loadTrophies()
{
    stopTrophyWork();
    core->ReloadSignIn();
    const auto user = core->PsnAppUser();
    if (!user) {
        emit trophiesLoaded({}, {}, tr("Sign in with a QR code to see your trophies."));
        return;
    }
    trophy_stop = {};
    trophy_future = QtConcurrent::run([this, library = core.get(), user, run = trophy_run, stop = trophy_stop.token()] {
        auto summary = library->Chiaki().trophies().summary_of(*user, stop);
        auto titles = library->Chiaki().trophies().titles_of(*user, stop);
        if (stop.stop_requested())
            return;
        if (!summary || !titles) {
            QMetaObject::invokeMethod(this, [this, run] {
                if (run == trophy_run)
                    emit trophiesLoaded({}, {}, tr("Couldn't load trophies from PlayStation. Try again later."));
            }, Qt::QueuedConnection);
            return;
        }
        QVariantMap shown_summary{
            {"level", summary->level}, {"progress", summary->progress}, {"earned", CountsOf(summary->earned)}};
        QVariantList shown_titles;
        for (const auto &title : titles.value()) {
            QVariantMap item{
                {"name", QString::fromStdString(title.name)},
                {"icon", QString::fromStdString(title.icon_url)},
                {"progress", title.progress},
                {"earned", CountsOf(title.earned)},
                {"defined", CountsOf(title.defined)},
                {"platforms", PlatformNames(title.platforms)}};
            if (title.last_updated)
                item.insert("lastUpdated", static_cast<qint64>(title.last_updated->time_since_epoch().count()));
            shown_titles.append(item);
        }
        QMetaObject::invokeMethod(this, [this, run, list = std::move(titles.value()), shown_summary, shown_titles] {
            if (run != trophy_run)
                return;
            trophy_titles = list;
            emit trophiesLoaded(shown_summary, shown_titles, QString());
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::loadTitleTrophies(int index)
{
    const auto user = core->PsnAppUser();
    if (!user || index < 0 || static_cast<size_t>(index) >= trophy_titles.size()) {
        emit titleTrophiesLoaded(index, {}, tr("Couldn't load this game's trophies."));
        return;
    }
    stopTrophyWork();
    trophy_stop = {};
    trophy_future = QtConcurrent::run([this, library = core.get(), user, index, run = trophy_run, title = trophy_titles[static_cast<size_t>(index)], stop = trophy_stop.token()] {
        auto loaded = library->Chiaki().trophies().trophies_of(*user, title, stop);
        if (stop.stop_requested())
            return;
        QVariantList shown;
        QString error;
        if (!loaded)
            error = tr("Couldn't load this game's trophies. Try again later.");
        else {
            for (const auto &trophy : loaded->trophies) {
                QVariantMap item{
                    {"name", QString::fromStdString(trophy.name)},
                    {"detail", QString::fromStdString(trophy.detail)},
                    {"icon", QString::fromStdString(trophy.icon_url)},
                    {"grade", GradeName(trophy.grade)},
                    {"hidden", trophy.hidden},
                    {"earned", trophy.earned},
                    {"group", QString::fromStdString(trophy.group.text())}};
                for (const auto &group : loaded->groups) {
                    if (group.id == trophy.group)
                        item.insert("groupName", group.id == libchiaking::trophies::TrophyGroupId::base_game() ? tr("Base game") : QString::fromStdString(group.name));
                }
                if (trophy.earned_at)
                    item.insert("earnedAt", static_cast<qint64>(trophy.earned_at->time_since_epoch().count()));
                if (trophy.progress && trophy.progress_target) {
                    item.insert("progress", static_cast<qint64>(trophy.progress->value));
                    item.insert("target", static_cast<qint64>(*trophy.progress_target));
                }
                if (trophy.earned_rate)
                    item.insert("earnedRate", *trophy.earned_rate);
                shown.append(item);
            }
        }
        QMetaObject::invokeMethod(this, [this, index, run, shown, error] {
            if (run == trophy_run)
                emit titleTrophiesLoaded(index, shown, error);
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::listAccountConsoles(bool ps5)
{
    stopAccountConsolesListing();
    // The sign-in may only just have landed in Settings
    core->ReloadSignIn();
    account_consoles_stop = {};
    account_consoles_future = QtConcurrent::run(&QmlBackend::listAccountConsolesThread, this, core.get(), ps5, account_consoles_run, account_consoles_stop.token());
}

void QmlBackend::stopAccountConsolesListing()
{
    account_consoles_stop.request_stop();
    account_consoles_future.waitForFinished();
    account_consoles_run++;
}

void QmlBackend::listAccountConsolesThread(CoreLibrary *library, bool ps5, quint64 run, platform::StopToken stop)
{
    const auto answer = [this, ps5, run](QVariantList consoles, QString error) {
        QMetaObject::invokeMethod(this, [this, ps5, run, consoles = std::move(consoles), error = std::move(error)] {
            if (run != account_consoles_run)
                return;
            // Registered is read here, where Settings lives
            QList<PsnHost> listed;
            for (const auto &entry : consoles) {
                const auto console = entry.toMap();
                listed.append(PsnHost(console.value("duid").toString(), console.value("name").toString(), ps5));
            }
            const auto pairs = PairConsoles(settings->GetRegisteredHosts(), listed);
            QVariantList marked;
            for (const auto &entry : consoles) {
                auto console = entry.toMap();
                console.insert("registered", std::any_of(pairs.begin(), pairs.end(), [&console](const ConsolePair &pair) {
                    return pair.psn_host.GetDuid() == console.value("duid").toString();
                }));
                marked.append(console);
            }
            emit accountConsolesListed(ps5, marked, error);
        }, Qt::QueuedConnection);
    };
    const auto user = library->PsnUser();
    if (!user) {
        answer({}, tr("Sign in to PlayStation to register consoles through it."));
        return;
    }
    auto listed = library->Chiaki().consoles().consoles_on_account(*user, ps5 ? consoles::Generation::ps5 : consoles::Generation::ps4, stop);
    if (stop.stop_requested())
        return;
    if (!listed) {
        answer({}, tr("Couldn't load consoles from PlayStation. Try again or use a local PIN."));
        return;
    }
    QVariantList consoles;
    for (const auto &console : listed.value()) {
        QVariantMap entry;
        entry.insert("duid", QString::fromStdString(console.device_uid().text()));
        entry.insert("name", QString::fromStdString(console.name()));
        entry.insert("ps5", console.generation() == consoles::Generation::ps5);
        entry.insert("remotePlayEnabled", console.remote_play_enabled());
        entry.insert("mainPs4", console.is_main_ps4());
        consoles.append(entry);
    }
    answer(consoles, QString());
}

bool QmlBackend::registerAccountConsole(const QString &duid, const QString &name, bool ps5, const QJSValue &callback)
{
    if (!findChildren<QmlRegist *>(Qt::FindDirectChildrenOnly).isEmpty()) {
        emit error(tr("Registration Running"), tr("Wait for the registration that is running to finish."));
        return false;
    }
    core->ReloadSignIn();
    const auto user = core->PsnUser();
    if (!user) {
        emit error(tr("Not Signed In"), tr("Sign in to PlayStation to register consoles through it."));
        return false;
    }
    const auto device = consoles::DeviceUid::parse(duid.toStdString());
    const auto generation = ps5 ? consoles::Generation::ps5 : consoles::Generation::ps4;
    const auto listed = !device ? std::nullopt : device->is_main_ps4()
        ? std::optional<consoles::AccountConsole>(consoles::AccountConsole::main_ps4())
        : consoles::AccountConsole::create(*device, name.toStdString(), generation, true);
    if (!listed) {
        emit error(tr("Registration Failed"), tr("PlayStation sent a console that can't be registered."));
        return false;
    }
    auto *regist = new QmlRegist([library = core.get(), user, console = *listed]
        (consoles::PairingWatcher &steps, const platform::StopToken &stop, QString &failure) -> std::shared_ptr<consoles::Console> {
        auto paired = library->Chiaki().consoles().pair_over_the_internet(*user, console, &steps, stop);
        if (!paired) {
            failure = pairingFailureString(paired.error());
            return nullptr;
        }
        return paired.value();
    }, this);
    connect(regist, &QmlRegist::log, this, [callback](const QString &msg) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({msg, true, false});
    });
    connect(regist, &QmlRegist::failed, this, [callback](const QString &reason) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({reason, false, true});
    });
    // The core saved the console to Settings before saying so
    connect(regist, &QmlRegist::success, this, [this, callback](const HostMAC &) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({QString(), true, true});
        updatePsnHosts();
    });
    return true;
}

// An expired sign-in is said by the page that asks for a new one
void QmlBackend::renewalFailed(const QString &title)
{
    if (!sign_in_expired)
        emit error(title, tr("PlayStation couldn't be reached. Check the internet connection."));
}

bool QmlBackend::renewSignIn(quint64 account, const SignInRenewal::Answer &answer)
{
    sign_in_expired = false;
    PSNToken *psnToken = PSNToken::Running(settings, account, this);
    if (!psnToken) {
        psnToken = new PSNToken(settings, this);
        if (!psnToken->Renew(account)) {
            delete psnToken;
            qCWarning(chiakiGui) << "No refresh token found, can't refresh PSN token to use PSN remote connection";
            return false;
        }
        connect(psnToken, &PSNToken::UnauthorizedError, this, [this, account, psnToken] {
            // Who waits for the answer hears that it failed right after this
            sign_in_expired = sign_in_expired || account == settings->Accounts().InUse();
            account_changes->Refused(account, psnToken->AskedWith());
        });
        connect(psnToken, &PSNToken::Finished, psnToken, &QObject::deleteLater);
    }
    connect(psnToken, &PSNToken::PSNTokenError, this, [answer](const QString &error) {
        qCWarning(chiakiGui) << "Could not refresh token. Automatic PSN Connection Unavailable!" << error;
        answer(false);
    });
    connect(psnToken, &PSNToken::PSNTokenSuccess, this, [answer] {
        qCWarning(chiakiGui) << "PSN Remote Connection Tokens Refreshed.";
        answer(true);
    });
    return true;
}

void QmlBackend::refreshAuth()
{
    const quint64 account = settings->Accounts().InUse();
    renewSignIn(account, [this, account](bool renewed) {
        // Another account asks for itself when it is taken into use
        if (const quint64 now = settings->Accounts().InUse(); now && now != account)
            return;
        if (renewed) {
            updatePsnHosts();
            return;
        }
        emit psnHostsRefreshed(false, 0);
        // Only PlayStation could have found it
        if (!console_wait.WantsNearby())
            console_wait.GiveUp();
    });
}

void QmlBackend::updatePsnHosts()
{
    if(updating_psn_hosts)
    {
        qCInfo(chiakiGui) << "Already updating psn hosts, skipping...";
        return;
    }
    // The list is read with the sign-in, which may only just have landed in Settings
    core->ReloadSignIn();
    psn_hosts_stop = {};
    psn_hosts_future = QtConcurrent::run(&QmlBackend::updatePsnHostsThread, this, core.get(), psn_hosts_run, psn_hosts_stop.token());
    psn_hosts_watcher.setFuture(psn_hosts_future);
    updating_psn_hosts = true;
}

void QmlBackend::stopPsnHostsUpdate()
{
    psn_hosts_stop.request_stop();
    psn_hosts_future.waitForFinished();
    psn_hosts_run++;
    updating_psn_hosts = false;
}

void QmlBackend::updatePsnHostsThread(CoreLibrary *library, quint64 run, platform::StopToken stop)
{
    const auto user = library->PsnUser();
    if(!user)
    {
        QMetaObject::invokeMethod(this, [this, run] {
            if(run == psn_hosts_run)
                emit psnHostsRefreshed(false, 0);
        }, Qt::QueuedConnection);
        return;
    }

    std::vector<consoles::AccountConsole> listed;
    bool complete = false;
    for(int i = 0; i < PSN_DEVICES_TRIES; i++)
    {
        auto answered = library->Chiaki().consoles().consoles_on_account(*user, consoles::Generation::ps5, stop);
        if(answered)
        {
            listed = std::move(answered.value());
            complete = true;
            break;
        }
        if(stop.stop_requested())
            return;
        if(PSN_DEVICES_TRIES - i > 1)
            qCWarning(chiakiGui) << "Failed to get PS5 devices trying again";
        else
            qCWarning(chiakiGui) << "Failed to get PS5 devices after max tries: " << PSN_DEVICES_TRIES;
    }
    QList<PsnHost> found;
    for (const auto &console : listed)
    {
        // One without remote play can't be played, but may have the name of another that can
        found.append(PsnHost(QString::fromStdString(console.device_uid().text()), QString::fromStdString(console.name()), true, console.remote_play_enabled()));
    }
    const auto main_ps4 = consoles::AccountConsole::main_ps4();
    found.append(PsnHost(QString::fromStdString(main_ps4.device_uid().text()), QString::fromStdString(main_ps4.name()), false));

    // The lists and Settings belong to the main thread
    QMetaObject::invokeMethod(this, [this, run, found, complete, count = static_cast<int>(listed.size())] {
        if(run != psn_hosts_run)
            return;
        // Without an answer, what was listed before still stands
        if(complete || psn_hosts.isEmpty())
            psn_hosts = found;
        emit hostsChanged();
        emit psnHostsRefreshed(complete, count);
        qCInfo(chiakiGui) << "Updated PSN hosts";
    }, Qt::QueuedConnection);
}

void QmlBackend::refreshPsnToken()
{
    QString expiry_s = settings->GetPsnAuthTokenExpiry();
    QString refresh = settings->GetPsnRefreshToken();
    if(expiry_s.isEmpty() || refresh.isEmpty())
    {
        emit psnHostsRefreshed(false, 0);
        return;
    }
    QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetExpiryFormat());
    // give 1 minute buffer
    QDateTime now = QDateTime::currentDateTime().addSecs(60);
    if (now >= expiry)
        refreshAuth();
    else
        updatePsnHosts();
}

