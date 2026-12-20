#include "qmlbackend.h"
#include "qmlsettings.h"
#include "qmlmainwindow.h"
#include "streamsession.h"
#include "controllermanager.h"
#include "psnaccountid.h"
#include "psntoken.h"
#include "systemdinhibit.h"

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
#define MAX_PSN_RECONNECT_TRIES 6
#define PSN_INTERNET_WAIT_SECONDS 5
#define WAKEUP_PSN_IGNORE_SECONDS 10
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
        return QStringLiteral("Starting registration");
    case consoles::PairingStep::opening_account_session:
        return QStringLiteral("Opening a PSN session");
    case consoles::PairingStep::waking_console:
        return QStringLiteral("Waking the console");
    case consoles::PairingStep::reaching_console:
        return QStringLiteral("Reaching the console");
    case consoles::PairingStep::sending_request:
        return QStringLiteral("Sending the registration request");
    case consoles::PairingStep::waiting_for_answer:
        return QStringLiteral("Waiting for the console's answer");
    case consoles::PairingStep::saving:
        return QStringLiteral("Saving the registration");
    }
    return {};
}

QString pairingFailureString(const consoles::PairingFailure &failure)
{
    using Reason = consoles::PairingFailure::Reason;
    switch (failure.reason) {
    case Reason::address_not_for_generation:
        return QStringLiteral("This address can't reach that kind of console");
    case Reason::unreachable:
        return QStringLiteral("The console could not be reached");
    case Reason::refused:
        return QStringLiteral("The console refused the registration. Check the PIN and the PSN account");
    case Reason::unreadable_reply:
    case Reason::malformed:
        return QStringLiteral("The console's answer could not be read");
    case Reason::timed_out:
        return QStringLiteral("The console did not answer in time");
    case Reason::cancelled:
        return QStringLiteral("Registration cancelled");
    case Reason::busy:
        return QStringLiteral("Another registration is running");
    case Reason::not_saved:
        return QStringLiteral("The registration could not be saved");
    case Reason::remote_play_disabled:
        return QStringLiteral("Remote Play is turned off on the console");
    case Reason::internet_pairing_missing:
    case Reason::not_available:
        return QStringLiteral("Registration is not available");
    case Reason::unanswered:
        return QStringLiteral("PSN did not answer");
    case Reason::needs_online_id:
        return QStringLiteral("A PS4 below system software 7.0 can only be registered while signed in to PSN");
    case Reason::session_playing:
        return QStringLiteral("A session is running");
    }
    return QStringLiteral("Registration failed");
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
    emit failed(QStringLiteral("Registration cancelled"));
    delete this;
}

QmlBackend::QmlBackend(Settings *settings, QmlMainWindow *window)
    : QObject(window)
    , settings(settings)
    , settings_qml(new QmlSettings(settings, this))
    , window(window)
{
    qt_msg_handler = qInstallMessageHandler(msg_handler);

    const char *uri = "org.streetpea.chiaking";
    qmlRegisterSingletonInstance(uri, 1, 0, "Chiaki", this);
    qmlRegisterUncreatableType<QmlMainWindow>(uri, 1, 0, "ChiakiWindow", {});
    qmlRegisterUncreatableType<QmlSettings>(uri, 1, 0, "ChiakiSettings", {});
    qmlRegisterUncreatableType<StreamSession>(uri, 1, 0, "ChiakiSession", {});
    qmlRegisterUncreatableType<PsnQrSignIn>(uri, 1, 0, "ChiakiQrSignIn", {});
    qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/Theme.qml")), uri, 1, 0, "Theme");
    // Invitations arrive without a push channel here, so they are asked for every two minutes
    invitation_timer = new QTimer(this);
    connect(invitation_timer, &QTimer::timeout, this, &QmlBackend::loadInvitations);
    invitation_timer->start(120000);
    // The core saved the account to Settings before saying so: tell the screens and list its consoles
    connect(&qr_sign_in, &PsnQrSignIn::signedIn, this, [this](const QString &online_id, const QString &account_id) {
        // Only this sign-in brings its account; the core's saves carry tokens alone
        this->settings->SetPsnAccountId(account_id);
        this->settings->SetPsnOnlineId(online_id);
        emit settings_qml->psnAuthTokenChanged();
        emit settings_qml->psnRefreshTokenChanged();
        emit settings_qml->psnAuthTokenExpiryChanged();
        emit settings_qml->psnAccountIdChanged();
        updatePsnHosts();
        emit psnTokenChanged();
    });

    QObject *frame_obj = new QObject();
    frame_thread = new QThread(frame_obj);
    frame_thread->setObjectName("frame");
    frame_thread->start();
    frame_obj->moveToThread(frame_thread);

    connect(&psn_hosts_watcher, &QFutureWatcher<void>::finished, [this]{ this->updating_psn_hosts = false; });

    setConnectState(PsnConnectState::NotStarted);
    connect(settings_qml, &QmlSettings::audioVolumeChanged, this, &QmlBackend::updateAudioVolume);
    connect(settings_qml, &QmlSettings::placeboChanged, window, &QmlMainWindow::updatePlacebo);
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
    discovery_manager.SetCore(core.get());
    discovery_manager.SetSettings(settings);
    setDiscoveryEnabled(true);
    connect(ControllerManager::GetInstance(), &ControllerManager::AvailableControllersUpdated, this, &QmlBackend::updateControllers);
    connect(settings_qml, &QmlSettings::allowJoystickBackgroundEventsChanged, this, &QmlBackend::setAllowJoystickBackgroundEvents);
    connect(window, &QmlMainWindow::activeChanged, this, &QmlBackend::setIsAppActive);
    connect(this, &QmlBackend::sessionChanged, this, &QmlBackend::setIsAppActive);
    setAllowJoystickBackgroundEvents();
    setIsAppActive();
    ControllerManager::GetInstance()->SetIsAppActive(window->isActive());
    updateControllers();
    updateControllerMappings();
    connect(settings, &Settings::ControllerMappingsUpdated, this, &QmlBackend::updateControllerMappings);
    connect(this, &QmlBackend::controllersChanged, this, &QmlBackend::updateControllerMappings);
    auto_connect_mac = settings->GetAutoConnectHost().GetServerMAC();
    auto_connect_nickname = settings->GetAutoConnectHost().GetServerNickname();
    psn_auto_connect_timer = new QTimer(this);
    psn_auto_connect_timer->setSingleShot(true);
    psn_reconnect_tries = 0;
    psn_reconnect_timer = new QTimer(this);
    wakeup_start_timer = new QTimer(this);
    wakeup_start_timer->setSingleShot(true);
    wakeup_resend_timer = new QTimer(this);
    wakeup_resend_timer->setInterval(WAKEUP_RESEND_MS);
    if(autoConnect() && !auto_connect_nickname.isEmpty())
    {
        connect(psn_auto_connect_timer, &QTimer::timeout, this, [this]
        {
            const auto shown = visiblePsnHosts();
            for (int i = 0; i < shown.size(); i++)
            {
                const auto registered = registeredHostOf(shown.at(i));
                if(shown.at(i).GetName() == auto_connect_nickname || (registered && registered->GetServerNickname() == auto_connect_nickname))
                {
                    connectToHost(discovery_manager.GetHosts().size() + this->settings->GetManualHosts().size() + i);
                    return;
                }
            }
            qCWarning(chiakiGui) << "Couldn't find PSN host with the requested nickname: " << auto_connect_nickname;
        });
        psn_auto_connect_timer->start(PSN_INTERNET_WAIT_SECONDS * 1000);
    }
    connect(psn_reconnect_timer, &QTimer::timeout, this, [this]{
        QString refresh = this->settings->GetPsnRefreshToken();
        if(refresh.isEmpty())
        {
            qCWarning(chiakiGui) << "No refresh token found, can't refresh PSN token to use PSN remote connection";
            psn_reconnect_tries = 0;
            resume_session = false;
            psn_reconnect_timer->stop();
            setConnectState(PsnConnectState::ConnectFailed);
            return;
        }
        PSNToken *psnToken = new PSNToken(this->settings, this);
        connect(psnToken, &PSNToken::PSNTokenError, this, [this](const QString &error) {
            qCWarning(chiakiGui) << "Internet is currently down...waiting 5 seconds" << error;
            psn_reconnect_tries++;
            if(psn_reconnect_tries < MAX_PSN_RECONNECT_TRIES)
                return;
            else
            {
                resume_session = false;
                psn_reconnect_tries = 0;
                psn_reconnect_timer->stop();
                setConnectState(PsnConnectState::ConnectFailed);
            }
        });
        connect(psnToken, &PSNToken::UnauthorizedError, this, &QmlBackend::psnCredsExpired);
        connect(psnToken, &PSNToken::PSNTokenSuccess, this, [this]() {
            qCWarning(chiakiGui) << "PSN Remote Connection Tokens Refreshed. Internet is back up";
            resume_session = false;
            psn_reconnect_tries = 0;
            psn_reconnect_timer->stop();
            createSession(session_info);
        });
        connect(psnToken, &PSNToken::Finished, psnToken, &QObject::deleteLater);
        QString refresh_token = this->settings->GetPsnRefreshToken();
        psnToken->RefreshPsnToken(std::move(refresh_token));
    });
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
    psn_auto_connect_timer->start(PSN_INTERNET_WAIT_SECONDS * 1000);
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
    stopPsnHostsUpdate();
    qr_sign_in.Stop();
    stopAccountConsolesListing();
    stopNatCheck();
    stopTitleWork();
    stopTrophyWork();
    stopInvitationWork();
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
    if (session) {
        if (this->settings->GetSuspendAction() == SuspendAction::Sleep)
            session->GoToBed();
        session->Stop();
        if(!session_info.duid.isEmpty())
            psnCancel(true);
        resume_session = true;
    }
}
void QmlBackend::resumeFromSleep()
{
#ifdef Q_OS_WINDOWS
    if(windows_wake_sleep->getWakeState() == WindowsWakeState::AboutToSleep)
    {
        windows_wake_sleep->setWakeState(WindowsWakeState::Awake);
        return;
    }
    windows_wake_sleep->setWakeState(WindowsWakeState::Awake);
#endif
    if (resume_session) {
        qCInfo(chiakiGui) << "Resuming session...";
        resume_session = false;
        if(session_info.duid.isEmpty())
        {
            createSession({
                session_info.settings,
                session_info.target,
                session_info.host,
                session_info.nickname,
                session_info.regist_key,
                session_info.morning,
                session_info.initial_login_pin,
                session_info.duid,
                session_info.auto_regist,
                session_info.fullscreen,
                session_info.zoom,
                session_info.stretch,
            });
        }
        else
        {
            emit showPsnView();
            setConnectState(PsnConnectState::WaitingForInternet);
            psn_reconnect_timer->start(PSN_INTERNET_WAIT_SECONDS * 1000);
        }
    }
}

QList<QmlController*> QmlBackend::qmlControllers() const
{
    return controllers.values();
}

void QmlBackend::profileChanged()
{
    QString profile = settings->GetCurrentProfile();
    Settings *settings_copy = new Settings(profile);
    if(settings_allocd)
        settings->deleteLater();
    settings_allocd = true;
    settings = settings_copy;
    emit hostsChanged();
    updateControllerMappings();
    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hiddenHostsChanged);
    connect(settings, &Settings::ManualHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::CurrentProfileChanged, this, &QmlBackend::profileChanged);
    connect(settings, &Settings::ControllerMappingsUpdated, this, &QmlBackend::updateControllerMappings);
    settings_qml->setSettings(settings);
    discovery_manager.SetSettings(settings);
    // Only one core can be open, and what runs on this one has to end before it closes
    discovery_manager.SetCore(nullptr);
    stopPsnHostsUpdate();
    qr_sign_in.Stop();
    stopAccountConsolesListing();
    stopNatCheck();
    stopTitleWork();
    stopTrophyWork();
    stopInvitationWork();
    cancelRegistrations();
    teardownSession();
    qDeleteAll(findChildren<StreamSession *>(Qt::FindDirectChildrenOnly));
    core.reset();
    core = std::make_unique<CoreLibrary>(settings);
    // Another profile may be another account, with other games and consoles
    psn_hosts.clear();
    psn_nickname_hosts.clear();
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
    window->setSettings(settings);
    setDiscoveryEnabled(true);

    auto_connect_mac = settings->GetAutoConnectHost().GetServerMAC();
    auto_connect_nickname = settings->GetAutoConnectHost().GetServerNickname();
    psn_reconnect_timer->deleteLater();
    psn_auto_connect_timer->deleteLater();
    psn_auto_connect_timer = new QTimer(this);
    psn_auto_connect_timer->setSingleShot(true);
    psn_reconnect_tries = 0;
    psn_reconnect_timer = new QTimer(this);
    if(autoConnect() && !auto_connect_nickname.isEmpty())
    {
        connect(psn_auto_connect_timer, &QTimer::timeout, this, [this]
        {
            const auto shown = visiblePsnHosts();
            for (int i = 0; i < shown.size(); i++)
            {
                const auto registered = registeredHostOf(shown.at(i));
                if(shown.at(i).GetName() == auto_connect_nickname || (registered && registered->GetServerNickname() == auto_connect_nickname))
                {
                    connectToHost(discovery_manager.GetHosts().size() + this->settings->GetManualHosts().size() + i);
                    return;
                }
            }
            qCWarning(chiakiGui) << "Couldn't find PSN host with the requested nickname: " << auto_connect_nickname;
        });
        psn_auto_connect_timer->start(PSN_INTERNET_WAIT_SECONDS * 1000);
    }
    connect(psn_reconnect_timer, &QTimer::timeout, this, [this]{
        QString refresh = this->settings->GetPsnRefreshToken();
        if(refresh.isEmpty())
        {
            qCWarning(chiakiGui) << "No refresh token found, can't refresh PSN token to use PSN remote connection";
            psn_reconnect_tries = 0;
            resume_session = false;
            psn_reconnect_timer->stop();
            setConnectState(PsnConnectState::ConnectFailed);
            return;
        }
        PSNToken *psnToken = new PSNToken(this->settings, this);
        connect(psnToken, &PSNToken::PSNTokenError, this, [this](const QString &error) {
            qCWarning(chiakiGui) << "Internet is currently down...waiting 5 seconds" << error;
            psn_reconnect_tries++;
            if(psn_reconnect_tries < MAX_PSN_RECONNECT_TRIES)
                return;
            else
            {
                resume_session = false;
                psn_reconnect_tries = 0;
                psn_reconnect_timer->stop();
                setConnectState(PsnConnectState::ConnectFailed);
            }
        });
        connect(psnToken, &PSNToken::UnauthorizedError, this, &QmlBackend::psnCredsExpired);
        connect(psnToken, &PSNToken::PSNTokenSuccess, this, []() {
            qCWarning(chiakiGui) << "PSN Remote Connection Tokens Refreshed. Internet is back up";
        });
        connect(psnToken, &PSNToken::PSNTokenSuccess, this, [this]() {
            resume_session = false;
            psn_reconnect_tries = 0;
            psn_reconnect_timer->stop();
            createSession(session_info);
        });
        connect(psnToken, &PSNToken::Finished, psnToken, &QObject::deleteLater);
        QString refresh_token = this->settings->GetPsnRefreshToken();
        psnToken->RefreshPsnToken(std::move(refresh_token));
    });
    sleep_inhibit->deleteLater();
    sleep_inhibit = new SystemdInhibit(QGuiApplication::applicationName(), tr("Remote Play session"), "sleep", "delay", this);
    connect(sleep_inhibit, &SystemdInhibit::sleep, this, &QmlBackend::goToSleep);
    connect(sleep_inhibit, &SystemdInhibit::resume, this, &QmlBackend::resumeFromSleep);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, sleep_inhibit, &SystemdInhibit::simulateUserActivity);
#ifdef Q_OS_MACOS
    mac_wake_sleep->deleteLater();
    mac_wake_sleep = new MacWakeSleep(this);
    connect(mac_wake_sleep, &MacWakeSleep::wokeUp, this, &QmlBackend::resumeFromSleep);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, mac_wake_sleep, &MacWakeSleep::simulateUserActivity);
#elif defined(Q_OS_WINDOWS)
    windows_wake_sleep->deleteLater();
    windows_wake_sleep = new WindowsWakeSleep(this);
    connect(windows_wake_sleep, &WindowsWakeSleep::wokeUp, this, &QmlBackend::resumeFromSleep);
    connect(windows_wake_sleep, &WindowsWakeSleep::sleeping, this, &QmlBackend::goToSleep);
#endif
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
    if(connect_state == PsnConnectState::ConnectFailed)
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

QVariantList QmlBackend::hosts() const
{
    QVariantList out;
    QList<ManualHost> discovered_manual_hosts;
    auto manual_hosts = settings->GetManualHosts();
    for (const auto &host : discovery_manager.GetHosts()) {
        QVariantMap m;
        HostMAC host_mac = host.GetHostMAC();
        bool registered = settings->GetRegisteredHostRegistered(host_mac);
        bool hidden = settings->GetHiddenHostHidden(host_mac);
        if(registered && hidden)
        {
            settings->RemoveHiddenHost(host_mac);
            bool hidden = false;
        }
        // Update hidden host nickname if it's changed
        if(hidden)
        {
            auto hidden_host = settings->GetHiddenHost(host_mac);
            if(hidden_host.GetNickname() != host.host_name)
            {
                hidden_host.SetNickname(host.host_name);
                settings->RemoveHiddenHost(host_mac);
                settings->AddHiddenHost(hidden_host);
            }
        }
        m["discovered"] = true;
        bool manual = false;
        for(int i = 0; i < manual_hosts.length(); i++)
        {
            const auto &manual_host = manual_hosts.at(i);
            if(manual_host.GetRegistered() && manual_host.GetMAC() == host_mac && manual_host.GetHost() == host.host_addr)
            {
                manual = true;
                discovered_manual_hosts.append(manual_host);
            }
        }
        m["manual"] = manual;
        // A name the user chose outranks the one the console gives itself
        m["name"] = registered && settings->GetConsoleRenamed(host_mac)
            ? settings->GetRegisteredHost(host_mac).GetServerNickname() : host.host_name;
        QString duid = "";
        if(!registered)
        {
            if(psn_nickname_hosts.contains(host.host_name))
                duid = psn_nickname_hosts.value(host.host_name).GetDuid();
            else if(!host.ps5)
                duid =  psn_nickname_hosts.value(QString("Main PS4 Console")).GetDuid();
        }
        m["duid"] = duid;
        m["address"] = host.host_addr;
        m["ps5"] = host.ps5;
        m["mac"] = host_mac.ToString();
        m["state"] = DiscoveryHostStateString(host.state);
        m["app"] = host.running_app_name;
        m["titleId"] = host.running_app_titleid;
        m["registered"] = registered;
        m["display"] = hidden ? false : true;
        out.append(m);
    }
    for (const auto &host : settings->GetManualHosts()) {
        QVariantMap m;
        m["discovered"] = false;
        m["manual"] = true;
        m["name"] = host.GetHost();
        m["duid"] = "";
        m["address"] = host.GetHost();
        m["state"] = "unknown";
        m["registered"] = false;
        m["display"] = discovered_manual_hosts.contains(host) ? false : true;
        if (host.GetRegistered() && settings->GetRegisteredHostRegistered(host.GetMAC())) {
            auto registered = settings->GetRegisteredHost(host.GetMAC());
            m["registered"] = true;
            m["name"] = registered.GetServerNickname();
            m["ps5"] = chiaki_target_is_ps5(registered.GetTarget());
            m["mac"] = registered.GetServerMAC().ToString();
        }
        out.append(m);
    }
    for (const auto &host : visiblePsnHosts()) {
        QVariantMap m;
        const auto registered = registeredHostOf(host);
        m["discovered"] = false;
        m["manual"] = false;
        m["display"] = true;
        m["name"] = registered && settings->GetConsoleRenamed(registered->GetServerMAC()) ? registered->GetServerNickname() : host.GetName();
        if(registered)
            m["mac"] = registered->GetServerMAC().ToString();
        m["duid"] = host.GetDuid();
        m["address"] = "";
        m["registered"] = true;
        m["ps5"] = host.IsPS5();
        out.append(m);
    }
    return out;
}

// PSN names a console as the console does, so a renamed one is only found by its device id
std::optional<RegisteredHost> QmlBackend::registeredHostOf(const PsnHost &psn_host) const
{
    for (const auto &host : settings->GetRegisteredHosts()) {
        if (!host.GetDeviceUid().isEmpty() && host.GetDeviceUid() == psn_host.GetDuid())
            return host;
    }
    if (settings->GetNicknameRegisteredHostRegistered(psn_host.GetName())) {
        // One whose device id is known and differs is another console of the same name
        const RegisteredHost named = settings->GetNicknameRegisteredHost(psn_host.GetName());
        if (named.GetDeviceUid().isEmpty())
            return named;
    }
    return std::nullopt;
}

// The consoles to offer over the internet, in the order hosts() lists them after the others: those that
// are neither on this network nor just told to wake or sleep
QList<PsnHost> QmlBackend::visiblePsnHosts() const
{
    QSet<QString> names(waking_sleeping_nicknames.cbegin(), waking_sleeping_nicknames.cend());
    QList<HostMAC> macs;
    size_t registered_ps4s = 0;
    for (const auto &host : discovery_manager.GetHosts()) {
        names.insert(host.host_name);
        macs.append(host.GetHostMAC());
        if (!host.ps5 && settings->GetRegisteredHostRegistered(host.GetHostMAC()))
            registered_ps4s++;
    }
    // PSN doesn't say which PS4 this is
    if (registered_ps4s >= settings->GetPS4RegisteredHostsRegistered())
        names.insert(QStringLiteral("Main PS4 Console"));
    QList<PsnHost> visible;
    for (const auto &host : psn_hosts) {
        const auto registered = registeredHostOf(host);
        if (names.contains(host.GetName())
                || (registered && (names.contains(registered->GetServerNickname()) || macs.contains(registered->GetServerMAC()))))
            continue;
        visible.append(host);
    }
    return visible;
}

bool QmlBackend::psnPagesAvailable()
{
    return core && core->PsnAppUser() != nullptr;
}

bool QmlBackend::autoConnect() const
{
    return auto_connect_mac.GetValue();
}

void QmlBackend::psnCancel(bool stop_thread)
{
    Q_UNUSED(stop_thread);
    if (session)
        session->Stop();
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
        auto_connect_mac = {};
        emit autoConnectChanged();
    }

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
    // The core matches a console registered at home to the PSN list by name until it knows the
    // console's PSN id, so keep the one the user picked for the next start
    if (!session_info.duid.isEmpty() && !session_info.regist_key.isEmpty()) {
        for (RegisteredHost registered : settings->GetRegisteredHosts()) {
            if (registered.GetRPRegistKey() == session_info.regist_key && registered.GetDeviceUid().isEmpty()) {
                registered.SetDeviceUid(session_info.duid);
                settings->AddRegisteredHost(registered);
            }
        }
    }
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

        if (chiaki_quit_reason_is_error(reason)) {
            QString m = tr("Chiaki Session has quit") + ":\n" + chiaki_quit_reason_string(reason);
            if (!reason_str.isEmpty())
                m += "\n" + tr("Reason") + ": \"" + reason_str + "\"";
            emit sessionError(tr("Session has quit"), m);
        }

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

        sleep_inhibit->release();
        setDiscoveryEnabled(true);
#ifdef Q_OS_WINDOWS
        qCInfo(chiakiGui) << "Checking sleep state: ";
        if(windows_wake_sleep->getWakeState() == WindowsWakeState::Awake)
            QTimer::singleShot(2000, this, &QmlBackend::resumeFromSleep);
        else
            windows_wake_sleep->setWakeState(WindowsWakeState::Sleeping);
#endif
    });

    connect(session, &StreamSession::LoginPINRequested, this, [this](bool incorrect) {
        const bool saved_pin_sent = incorrect && typed_pin.isEmpty() && !session_info.initial_login_pin.isEmpty();
        typed_pin.clear();
        if (!session_info.initial_login_pin.isEmpty() && incorrect == false) {
            session->SetLoginPIN(session_info.initial_login_pin);
            return;
        }
        if (saved_pin_sent)
            savedPinRefused();
        emit sessionPinDialogRequested();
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

        if (session_for_connections->IsConnected())
            setDiscoveryEnabled(false);
    });
    chiaki_log_mutex.lock();
    chiaki_log_ctx = session->GetChiakiLog();
    chiaki_log_mutex.unlock();
    core->SetSessionLog(session->GetChiakiLog());

    if(connect_info.duid.isEmpty())
    {
        if(!wakeup_nickname.isEmpty())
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
}

bool QmlBackend::closeRequested()
{
    if (!session)
        return true;

    bool stop = true;
    if (session->IsConnected()) {
        switch (settings->GetDisconnectAction()) {
        case DisconnectAction::Ask:
            stop = false;
            emit sessionStopDialogRequested();
            break;
        case DisconnectAction::AlwaysSleep:
            session->GoToBed();
            break;
        default:
            break;
        }
    }

    if (stop)
        session->Stop();

    return false;
}

void QmlBackend::deleteHost(int index)
{
    auto server = displayServerAt(index);
    auto id = server.manual_host.GetID();
    if (!server.valid || (id < 0))
        return;
    settings->RemoveManualHost(id);
}

void QmlBackend::wakeUpHost(int index, QString nickname)
{
    auto server = displayServerAt(index);
    if (!server.valid)
        return;
    if (!server.registered)
        return;
    if (!nickname.isEmpty())
    {
        waking_sleeping_nicknames.append(nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, [this, nickname]{
            waking_sleeping_nicknames.removeOne(nickname);
            emit hostsChanged();
        });
    }
    const QString wake_host = server.GetHostAddr();
    const QByteArray wake_regist_key = server.registered_host.GetRPRegistKey();
    QTimer::singleShot(0, this, [this, wake_host, wake_regist_key]() {
        if(!sendWakeup(wake_host, wake_regist_key))
            qCWarning(chiakiGui) << "Couldn't wakeup server";
    });
}

void QmlBackend::setConsolePin(int index, QString console_pin)
{
    auto server = displayServerAt(index);
    if (!server.valid)
        return;
    server.registered_host.SetConsolePin(server.registered_host, std::move(console_pin));
    settings->AddRegisteredHost(server.registered_host);
}

void QmlBackend::addManualHost(int index, const QString &address)
{
    HostMAC hmac;
    QList<RegisteredHost> registered_hosts = settings->GetRegisteredHosts();
    bool registered = (index >= 0 && (index < registered_hosts.length()));
    if (registered)
        hmac = registered_hosts.at(index).GetServerMAC();
    ManualHost host(-1, address, registered, hmac);
    settings->SetManualHost(host);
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
        settings->SetPsnOnlineId(psn_id);
        core->ReloadSignIn();
        user = core->PsnUser();
        if (!user) {
            emit error(tr("Sign in to PSN"), tr("A PS4 below system software 7.0 can only be registered while signed in to PSN."));
            return false;
        }
    } else {
        const auto account = AccountId::from_base64(psn_id.toStdString());
        if (!account || !account->value()) {
            emit error(tr("Invalid Account-ID"), tr("The PSN Account-ID must be exactly %1 bytes encoded as base64.").arg(CHIAKI_PSN_ACCOUNT_ID_SIZE));
            return false;
        }
        auto added = core->Chiaki().users().add_home_user(*account, "chiaki-ng");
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
            cb.call({QString("[I] %1").arg(msg), true, false});
    });
    connect(regist, &QmlRegist::failed, this, [this, callback](const QString &reason) {
        QJSValue cb = callback;
        if (cb.isCallable()) {
            cb.call({QString("[E] %1").arg(reason), true, false});
            cb.call({QString(), false, true});
        }

        regist_dialog_server = {};
    });
    connect(regist, &QmlRegist::success, this, [this, host, cpin, callback](const HostMAC &mac) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({QString(), true, true});

        // The core's save reached Settings before this, since it was queued first
        if (!settings->GetRegisteredHostRegistered(mac))
            return;
        RegisteredHost rhost = settings->GetRegisteredHost(mac);
        rhost.SetConsolePin(rhost, cpin);
        settings->AddRegisteredHost(rhost);
        if(regist_dialog_server.discovered == false)
        {
            ManualHost manual_host = regist_dialog_server.manual_host;
            if(manual_host.GetHost().isEmpty())
                manual_host.SetHost(host);
            manual_host.Register(rhost);
            settings->SetManualHost(manual_host);
        }
    });
    return true;
}

void QmlBackend::autoRegister()
{
    const auto &server = regist_dialog_server;
    resume_session = false;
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
        return;
    QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetTimeFormat());
    // give 1 minute buffer
    QDateTime now = QDateTime::currentDateTime().addSecs(60);
    if(now.secsTo(expiry) < 1)
    {
        PSNToken *psnToken = new PSNToken(settings, this);
        connect(psnToken, &PSNToken::PSNTokenError, this, [this](const QString &error) {
            qCWarning(chiakiGui) << "Could not refresh token. Automatic PSN Connection Unavailable!" << error;
        });
        connect(psnToken, &PSNToken::UnauthorizedError, this, &QmlBackend::psnCredsExpired);
        connect(psnToken, &PSNToken::PSNTokenSuccess, this, []() {
            qCWarning(chiakiGui) << "PSN Remote Connection Tokens Refreshed.";
        });
        connect(psnToken, &PSNToken::PSNTokenSuccess, this, [this, info]() {
            createSession(info);
        });
        connect(psnToken, &PSNToken::Finished, psnToken, &QObject::deleteLater);
        QString refresh_token = settings->GetPsnRefreshToken();
        psnToken->RefreshPsnToken(std::move(refresh_token));
    }
    else
        createSession(info);
}

void QmlBackend::finishAutoRegister(const HostMAC &mac, const QString &nickname)
{
    if(!regist_dialog_server.discovery_host.ps5 && regist_dialog_server.discovery_host.host_name != nickname)
    {
        emit error(tr("PS4 Console Not Main"), tr("Can't proceed...%1 is not your main PS4 console in PSN").arg(regist_dialog_server.discovery_host.host_name));
        settings->RemoveRegisteredHost(mac);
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

void QmlBackend::connectToHost(int index, QString nickname)
{
    window->setWindowAdjustable(false);
    auto server = displayServerAt(index);
    if (!server.valid)
        return;

    if (!server.registered) {
        regist_dialog_server = server;
        emit registDialogRequested(server.GetHostAddr(), server.IsPS5(), server.duid);
        return;
    }

    if (server.discovered && server.discovery_host.state == DiscoveryHostState::Standby)
    {
        const QString wake_host = server.GetHostAddr();
        const QByteArray wake_regist_key = server.registered_host.GetRPRegistKey();
        if(!sendWakeup(wake_host, wake_regist_key))
        {
            qCWarning(chiakiGui) << "Couldn't wakeup server";
            window->setWindowAdjustable(true);
            return;
        }
        if(nickname.isEmpty())
        {
            qCWarning(chiakiGui) << "No nickname given for registered connection, not connecting...";
            return;
        }
        waking_sleeping_nicknames.append(nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, [this, nickname]{
            waking_sleeping_nicknames.removeOne(nickname);
            emit hostsChanged();
        });
        wakeup_nickname = nickname;
    }

    bool fullscreen = false, zoom = false, stretch = false;
    switch (settings->GetWindowType()) {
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
    emit windowTypeUpdated(settings->GetWindowType());

    resume_session = false;
    if(server.duid.isEmpty())
    {
        QString host = server.GetHostAddr();
        StreamSessionConnectInfo info(
                settings,
                server.registered_host.GetTarget(),
                std::move(host),
                std::move(nickname),
                server.registered_host.GetRPRegistKey(),
                server.registered_host.GetRPKey(),
                server.registered_host.GetConsolePin(),
                server.duid,
                false,
                fullscreen,
                zoom,
                stretch);
        createSession(info);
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
                server.registered_host.GetConsolePin(),
                server.duid,
                false,
                fullscreen,
                zoom,
                stretch);

        QString expiry_s = settings->GetPsnAuthTokenExpiry();
        QString refresh = settings->GetPsnRefreshToken();
        if(expiry_s.isEmpty() || refresh.isEmpty())
            return;
        QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetTimeFormat());
        // give 1 minute buffer
        QDateTime now = QDateTime::currentDateTime().addSecs(60);
        if(now.secsTo(expiry) < 1)
        {
            PSNToken *psnToken = new PSNToken(settings, this);
            connect(psnToken, &PSNToken::PSNTokenError, this, [this](const QString &error) {
                qCWarning(chiakiGui) << "Could not refresh token. Automatic PSN Connection Unavailable!" << error;
            });
            connect(psnToken, &PSNToken::UnauthorizedError, this, &QmlBackend::psnCredsExpired);
            connect(psnToken, &PSNToken::PSNTokenSuccess, this, []() {
                qCWarning(chiakiGui) << "PSN Remote Connection Tokens Refreshed.";
            });
            connect(psnToken, &PSNToken::PSNTokenSuccess, this, [this, info]() {
                createSession(info);
            });
                connect(psnToken, &PSNToken::Finished, psnToken, &QObject::deleteLater);
            QString refresh_token = settings->GetPsnRefreshToken();
            psnToken->RefreshPsnToken(std::move(refresh_token));
        }
        else
            createSession(info);
    }
}

void QmlBackend::stopSession(bool sleep)
{
    if (!session)
        return;

    if (!session_info.nickname.isEmpty())
    {
        waking_sleeping_nicknames.append(session_info.nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, [this, nickname = session_info.nickname]{
            waking_sleeping_nicknames.removeOne(nickname);
            emit hostsChanged();
        });
    }

    if (sleep)
        session->GoToBed();

    session->Stop();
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
        for (RegisteredHost host : settings->GetRegisteredHosts()) {
            if (session_info.regist_key.isEmpty() || host.GetRPRegistKey() != session_info.regist_key)
                continue;
            host.SetConsolePin(host, pin);
            settings->AddRegisteredHost(host);
            qCInfo(chiakiGui) << "Saved the login PIN";
            return;
        }
    });
}

void QmlBackend::savedPinRefused()
{
    const QString refused = std::exchange(session_info.initial_login_pin, QString());
    for (RegisteredHost host : settings->GetRegisteredHosts()) {
        if (session_info.regist_key.isEmpty() || host.GetRPRegistKey() != session_info.regist_key
                || host.GetConsolePin() != refused)
            continue;
        qCInfo(chiakiGui) << "The console refused the saved login PIN, forgetting it";
        host.SetConsolePin(host, QString());
        settings->AddRegisteredHost(host);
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
        emit psnLoginAccountIdError(QString("Redirect URL invalid does not start with:\n") + QString::fromStdString(PSNAuth::REDIRECT_PAGE));
        return false;
    }

    const QString code = QUrlQuery(url).queryItemValue("code");
    if (code.isEmpty()) {
        qCWarning(chiakiGui) << "Invalid code from redirect url";
        emit psnLoginAccountIdError("Redirect URL invalid");
        return false;
    }
    PSNAccountID *psnId = new PSNAccountID(settings, this);
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this, psnId](const QString &accountId) {
        emit psnLoginAccountIdDone(accountId);
    });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, &QmlBackend::updatePsnHosts);
    connect(psnId, &PSNAccountID::AccountIDError, [this](const QString &error) {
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
    auto_connect_mac = {};
    if(!wakeup_nickname.isEmpty())
    {
        wakeup_start_timer->stop();
        wakeup_nickname.clear();
        if(wakeup_start)
        {
            wakeup_start = false;
            teardownSession();
        }
    }
    emit autoConnectChanged();
}

QmlBackend::DisplayServer QmlBackend::displayServerAt(int index) const
{
    if (index < 0)
        return {};
    auto discovered = discovery_manager.GetHosts();
    auto manual = settings->GetManualHosts();
    if (index < discovered.size()) {
        DisplayServer server;
        server.valid = true;
        server.discovered = true;
        server.discovery_host = discovered.at(index);
        auto host_mac = server.discovery_host.GetHostMAC();
        server.registered = settings->GetRegisteredHostRegistered(host_mac);
        QString duid = "";
        if(!server.registered)
        {
            if(psn_nickname_hosts.contains(server.discovery_host.host_name))
                duid = psn_nickname_hosts.value(server.discovery_host.host_name).GetDuid();
            else if(!server.discovery_host.ps5)
                duid =  psn_nickname_hosts.value(QString("Main PS4 Console")).GetDuid();
        }
        server.duid = std::move(duid);
        if (server.registered)
            server.registered_host = settings->GetRegisteredHost(host_mac);
        for (int i = 0; i < manual.size(); i++)
        {
            const auto &manual_host = manual.at(i);
            if(manual_host.GetRegistered() && manual_host.GetMAC() == host_mac && manual_host.GetHost() == server.discovery_host.host_addr)
            {
                server.manual_host = std::move(manual_host);
                break;
            }
        }
        return server;
    }
    index -= discovered.size();
    if (index < manual.size()) {
        DisplayServer server;
        server.valid = true;
        server.discovered = false;
        server.manual_host = manual.at(index);
        server.registered = false;
        server.duid = QString();
        if (server.manual_host.GetRegistered() && settings->GetRegisteredHostRegistered(server.manual_host.GetMAC())) {
            server.registered = true;
            server.registered_host = settings->GetRegisteredHost(server.manual_host.GetMAC());
        }
        return server;
    }
    index -= manual.size();
    const auto over_internet = visiblePsnHosts();
    if (index < over_internet.size()) {
        DisplayServer server;
        server.valid = true;
        server.discovered = false;
        server.psn_host = over_internet.at(index);
        server.duid = server.psn_host.GetDuid();
        server.registered = true;
        server.registered_host = registeredHostOf(server.psn_host).value_or(RegisteredHost());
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
    if (changed)
        emit controllersChanged();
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
        if(controller_mapping_in_progress && controller_mapping_controller)
            controller_mapping_controller->EnableAnalogStickMapping(enabled);
        enable_analog_stick_mapping = enabled;
        emit enableAnalogStickMappingChanged();
    }
}

QVariantList QmlBackend::currentControllerMapping() const
{
    QVariantList out;
    if(!controller_mapping_in_progress)
        return out;
	QMap<int, QStringList> result =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , controller_mapping_controller_mappings.contains("a") ? controller_mapping_controller_mappings.value("a") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , controller_mapping_controller_mappings.contains("b") ? controller_mapping_controller_mappings.value("b") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , controller_mapping_controller_mappings.contains("x") ? controller_mapping_controller_mappings.value("x") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , controller_mapping_controller_mappings.contains("y") ? controller_mapping_controller_mappings.value("y") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , controller_mapping_controller_mappings.contains("dpleft") ? controller_mapping_controller_mappings.value("dpleft") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, controller_mapping_controller_mappings.contains("dpright") ? controller_mapping_controller_mappings.value("dpright") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , controller_mapping_controller_mappings.contains("dpup") ? controller_mapping_controller_mappings.value("dpup") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , controller_mapping_controller_mappings.contains("dpdown") ? controller_mapping_controller_mappings.value("dpdown") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_L1        , controller_mapping_controller_mappings.contains("leftshoulder") ? controller_mapping_controller_mappings.value("leftshoulder") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_R1        , controller_mapping_controller_mappings.contains("rightshoulder") ? controller_mapping_controller_mappings.value("rightshoulder") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_L3        , controller_mapping_controller_mappings.contains("leftstick") ? controller_mapping_controller_mappings.value("leftstick") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_R3        , controller_mapping_controller_mappings.contains("rightstick") ? controller_mapping_controller_mappings.value("rightstick") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , controller_mapping_controller_mappings.contains("start") ? controller_mapping_controller_mappings.value("start") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , controller_mapping_controller_mappings.contains("back") ? controller_mapping_controller_mappings.value("back") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , controller_mapping_controller_mappings.contains("touchpad") ? controller_mapping_controller_mappings.value("touchpad") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_PS        , controller_mapping_controller_mappings.contains("guide") ? controller_mapping_controller_mappings.value("guide") : QStringList()},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , controller_mapping_controller_mappings.contains("lefttrigger") ? controller_mapping_controller_mappings.value("lefttrigger") : QStringList()},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , controller_mapping_controller_mappings.contains("righttrigger") ? controller_mapping_controller_mappings.value("righttrigger") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X)   , controller_mapping_controller_mappings.contains("leftx") ? controller_mapping_controller_mappings.value("leftx") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y)   , controller_mapping_controller_mappings.contains("lefty") ? controller_mapping_controller_mappings.value("lefty") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X)  , controller_mapping_controller_mappings.contains("rightx") ? controller_mapping_controller_mappings.value("rightx") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y)  , controller_mapping_controller_mappings.contains("righty") ? controller_mapping_controller_mappings.value("righty") : QStringList()},
        {static_cast<int>(ControllerButtonExt::MISC1)   ,      controller_mapping_controller_mappings.contains("misc1") ? controller_mapping_controller_mappings.value("misc1") : QStringList()},
	};

    for (auto it = result.cbegin(); it != result.cend(); ++it) {
        QVariantMap m;
        m["buttonName"] = Settings::GetChiakiControllerButtonName(it.key());
        m["buttonValue"] = it.key();
        m["physicalButton"] = it.value();
        out.append(m);
    }
    return out;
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
            QString controller_mapping_to_add = controller_mappings.value(vidpid);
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

void QmlBackend::beginControllerMapping(bool reset_mapping)
{
    controller_mapping_reset_requested = reset_mapping;
    creatingControllerMapping(true);
}

void QmlBackend::controllerMappingChangeButton(QString button)
{
    if(!controller_mapping_in_progress || !controller_mapping_controller)
        return;
    emit controllerMappingButtonSelected(std::move(button));
}

void QmlBackend::updateButton(int chiaki_button, QString physical_button, int new_index)
{
	QMap<int, QString> button_map =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , "a"},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , "b"},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , "x"},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , "y"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , "dpleft"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, "dpright"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , "dpup"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , "dpdown"},
		{CHIAKI_CONTROLLER_BUTTON_L1        , "leftshoulder"},
		{CHIAKI_CONTROLLER_BUTTON_R1        , "rightshoulder"},
		{CHIAKI_CONTROLLER_BUTTON_L3        , "leftstick"},
		{CHIAKI_CONTROLLER_BUTTON_R3        , "rightstick"},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , "start"},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , "back"},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , "touchpad"},
		{CHIAKI_CONTROLLER_BUTTON_PS        , "guide"},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , "lefttrigger"},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , "righttrigger"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X)   , "leftx"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y)   , "lefty"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X)  , "rightx"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y)  , "righty"},
        {static_cast<int>(ControllerButtonExt::MISC1)   , "misc1"},
	};
    QString button = button_map.value(chiaki_button);
    QString old_mapping = controller_mapping_physical_button_mappings.contains(physical_button) ? controller_mapping_physical_button_mappings.value(physical_button) : QString();
    if(button == old_mapping)
        return;
    if(!old_mapping.isEmpty())
    {
        QStringList old_mapping_buttons = controller_mapping_controller_mappings.value(old_mapping);
        if(old_mapping_buttons.length() > 1)
        {
            old_mapping_buttons.removeOne(physical_button);
            controller_mapping_controller_mappings.insert(old_mapping, old_mapping_buttons);
        }
        else
            controller_mapping_controller_mappings.remove(old_mapping);
    }
    QStringList new_mapping_buttons = controller_mapping_controller_mappings.value(button);
    if(new_mapping_buttons.length() > new_index)
    {
        controller_mapping_physical_button_mappings.insert(new_mapping_buttons.at(new_index), QString());
        new_mapping_buttons.remove(new_index);
    }
    if(new_index == 0)
        new_mapping_buttons.prepend(physical_button);
    else
        new_mapping_buttons.append(physical_button);
    controller_mapping_controller_mappings.insert(button, new_mapping_buttons);
    controller_mapping_physical_button_mappings.insert(physical_button, button);
    if(controller_mapping_controller_mappings == controller_mapping_applied_controller_mappings)
        setControllerMappingAltered(false);
    else
        setControllerMappingAltered(true);
    emit currentControllerMappingChanged();
}

void QmlBackend::controllerMappingUpdate(Controller *controller)
{
    if(SDL_WasInit(SDL_INIT_GAMEPAD)==0)
        return;
    if(controller_mapping_in_progress)
        return;
    controller_mapping_controller = controller;
    if(controller->IsSteamVirtual() && !controller_mapping_reset_requested)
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
	QStringList mapping_results = original_controller_mapping.split(u',');
    if(mapping_results.length() < 2)
    {
        qCWarning(chiakiGui) << "Received invalid Mapping List";
        controller_mapping_id = -1;
        controller_mapping_controller = nullptr;
        return;
    }
	controller_mapping_controller_guid = mapping_results.takeFirst();
    controller_mapping_controller_vid_pid = controller_mapping_controller->GetVIDPIDString();
    if(!controller_mapping_original_controller_mappings.contains(controller_mapping_controller_guid))
    {
        setControllerMappingDefaultMapping(true);
        controller_mapping_original_controller_mappings.insert(controller_mapping_controller_guid, original_controller_mapping);
    }
    controller_mapping_controller->EnableAnalogStickMapping(enable_analog_stick_mapping);
	controller_mapping_controller_type = mapping_results.takeFirst();
    if(controller_mapping_controller_type == "*")
    {
        controller_mapping_controller_type = controller_mapping_controller->GetType();
        if(controller_mapping_controller_type.isEmpty())
            controller_mapping_controller_type = QString("Unidentified Controller");
    }
    for(int i=0; i<mapping_results.length(); i++)
    {
        QString individual_mapping = mapping_results.at(i);
        QStringList individual_mapping_list = individual_mapping.split(u':');
        if(individual_mapping_list.length() < 2)
            continue;
        QString key = individual_mapping_list.takeFirst();
        if(controller_mapping_controller_mappings.contains(key))
        {
            auto update_list = controller_mapping_controller_mappings.value(key);
            individual_mapping_list = update_list + individual_mapping_list;
        }
        controller_mapping_controller_mappings.insert(key, individual_mapping_list);
        // only add buttons to physical mapping list
        if(key != "crc" && key != "platform" && key != "type" && key != "hint" && !key.startsWith("sdk"))
        {
            for(int j = 0; j < individual_mapping_list.length(); j++)
                controller_mapping_physical_button_mappings.insert(individual_mapping_list[j], key);
        }
    }

    controller_mapping_applied_controller_mappings = controller_mapping_controller_mappings;
    emit currentControllerTypeChanged();
    emit currentControllerMappingChanged();
    setControllerMappingInProgress(true);
}

void QmlBackend::controllerMappingSelectButton()
{
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(true);
}

void QmlBackend::controllerMappingReset()
{
    if(!controller_mapping_original_controller_mappings.contains(controller_mapping_controller_guid) || SDL_WasInit(SDL_INIT_GAMEPAD)==0 || !settings->GetControllerMappings().keys().contains(controller_mapping_controller_vid_pid))
    {
        controllerMappingQuit();
        return;
    }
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
    controllerMappingQuit();
}

void QmlBackend::controllerMappingQuit()
{
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(false);
    else
        creatingControllerMapping(false);
    controller_mapping_reset_requested = false;
    setEnableAnalogStickMapping(false);
    controller_mapping_controller = nullptr;
    setControllerMappingDefaultMapping(false);
    setControllerMappingAltered(false);
    controller_mapping_id = -1;
    controller_mapping_controller_guid.clear();
    controller_mapping_controller_vid_pid.clear();
    controller_mapping_controller_type.clear();
    controller_mapping_controller_mappings.clear();
    controller_mapping_applied_controller_mappings.clear();
    controller_mapping_physical_button_mappings.clear();
    setControllerMappingInProgress(false);
    emit currentControllerTypeChanged();
    emit currentControllerMappingChanged();
}

void QmlBackend::controllerMappingButtonQuit()
{
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(false);
}

void QmlBackend::controllerMappingApply()
{
    QString new_controller_mapping = controller_mapping_controller_type;
    QMapIterator<QString, QStringList> i(controller_mapping_controller_mappings);
    while (i.hasNext()) {
        i.next();
        const auto &physical_buttons = i.value();
        for(int j = 0; j < physical_buttons.length(); j++)
            new_controller_mapping += "," + (i.key() + ":" + physical_buttons.at(j));
    }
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
        existing_vidpid.append(controller_mapping_controller_guid);
        controller_guids_to_update.insert(controller_mapping_controller_vid_pid, existing_vidpid);
        settings->SetControllerMapping(controller_mapping_controller_vid_pid, new_controller_mapping);
    }
}

void QmlBackend::updateDiscoveryHosts()
{
    // Wakeup console that we are currently connecting to
    for (const auto &host : discovery_manager.GetHosts()) {
        if (host.host_addr != session_info.host)
            continue;
        if (host.ps5 != chiaki_target_is_ps5(session_info.target))
            continue;
        if (!settings->GetRegisteredHostRegistered(host.GetHostMAC()))
            continue;
        auto registered = settings->GetRegisteredHost(host.GetHostMAC());
        if (registered.GetRPRegistKey() == session_info.regist_key) {
            if(wakeup_start && session && host.host_name == wakeup_nickname && host.state == DiscoveryHostState::Ready)
            {
                wakeup_nickname.clear();
                wakeup_start = false;
                wakeup_start_timer->stop();
                startSession(true);
            }
            else if(host.state == DiscoveryHostState::Standby && session && session->IsConnecting())
            {
                sendWakeup(host.host_addr, registered.GetRPRegistKey());
                QString nickname = host.host_name;
                wakeup_nickname = nickname;
                waking_sleeping_nicknames.append(nickname);
                QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, [this, nickname]{
                    waking_sleeping_nicknames.removeOne(nickname);
                    emit hostsChanged();
                });
                break;
            }
        }
    }
    if (autoConnect()) {
        const int hosts_count = discovery_manager.GetHosts().count();
        for (int i = 0; i < hosts_count; ++i) {
            if (discovery_manager.GetHosts().at(i).GetHostMAC() != auto_connect_mac)
                continue;
            psn_auto_connect_timer->stop();
            connectToHost(i, discovery_manager.GetHosts().at(i).host_name);
            break;
        }
    }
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
    if (window->windowState() == Qt::WindowFullScreen)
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
    QUrl url = QUrl("https://libplacebo.org/options/");
    QDesktopServices::openUrl(url);
    url = psnLoginUrl();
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
    connect(psnId, &PSNAccountID::AccountIDResponse, this, &QmlBackend::updatePsnHosts);
    connect(psnId, &PSNAccountID::AccountIDError, this, [cb](const QString &error) {
        if (cb.isCallable())
            cb.call({error, false, true});
    });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [cb]() {
        if (cb.isCallable())
            cb.call({QString("[I] PSN Remote Connection Tokens Generated."), true, true});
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

void QmlBackend::startQrSignIn()
{
    qr_sign_in.Start(core.get(), settings->GetPsnDeviceId());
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

void QmlBackend::continueTitle(int hostIndex, const QString &mac, const QString &titleId)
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
    title_future = QtConcurrent::run([this, console, user, title = *title, mac, hostIndex, run = title_run, stop = title_stop.token()] {
        const auto started = console->start(title, *user, nullptr, stop);
        if (stop.stop_requested())
            return;
        QString error;
        if (!started)
            error = started.error().reason == consoles::StartFailure::Reason::timed_out
                ? tr("The console didn't start the game in time.") : tr("PlayStation couldn't start the game.");
        else if (started.value() == consoles::StartState::failed)
            error = tr("The console couldn't start the game.");
        QMetaObject::invokeMethod(this, [this, mac, hostIndex, run, error] {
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
            const QVariantList hosts = this->hosts();
            if (hostIndex >= 0 && hostIndex < hosts.size()) {
                const QVariantMap host = hosts.at(hostIndex).toMap();
                if (host.value("mac").toString() == mac) {
                    if (host.value("discovered").toBool())
                        connectToHost(hostIndex, host.value("name").toString());
                    else
                        connectToHost(hostIndex);
                }
            }
        }, Qt::QueuedConnection);
    });
}

namespace
{
    QVariantMap CountsOf(const libchiaking::trophies::TrophyCounts &counts)
    {
        return {{"platinum", counts.platinum}, {"gold", counts.gold}, {"silver", counts.silver}, {"bronze", counts.bronze}};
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

void QmlBackend::signOut()
{
    stopTitleWork();
    stopTrophyWork();
    stopInvitationWork();
    settings->SetPsnRefreshToken(QString());
    settings->SetPsnAuthToken(QString());
    settings->SetPsnAuthTokenExpiry(QString());
    settings->SetPsnAccountId(QString());
    settings->SetPsnOnlineId(QString());
    settings->ClearPsnAppAccess();
    stopPsnHostsUpdate();
    psn_hosts.clear();
    psn_nickname_hosts.clear();
    emit hostsChanged();
    core->ReloadSignIn();
    recent_titles.clear();
    recently_played.clear();
    recently_played_at = 0;
    trophy_titles.clear();
    game_invitations.clear();
    shown_invitations.clear();
    seen_invitations.clear();
    unread_invitations = 0;
    emit recentlyPlayedChanged();
    emit invitationsChanged();
    emit settings_qml->psnRefreshTokenChanged();
    emit settings_qml->psnAuthTokenChanged();
    emit settings_qml->psnAuthTokenExpiryChanged();
    emit settings_qml->psnAccountIdChanged();
    emit psnTokenChanged();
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
    if (invitation_future.isRunning())
        return;
    // The sign-in may only just have landed in Settings
    core->ReloadSignIn();
    const auto user = core->PsnAppUser();
    if (!user)
        return;
    invitation_stop = {};
    invitation_future = QtConcurrent::run([this, library = core.get(), user, run = invitation_run, stop = invitation_stop.token()] {
        auto listed = library->Chiaki().consoles().game_invitations(*user, stop);
        if (!listed || stop.stop_requested())
            return;
        auto invitations = std::move(listed.value());
        std::sort(invitations.begin(), invitations.end(), [](const auto &a, const auto &b) { return a.sent > b.sent; });
        QVariantList shown;
        for (const auto &invitation : invitations) {
            using Joining = consoles::GameInvitation::Joining;
            shown.append(QVariantMap{
                {"key", QString::fromStdString(invitation.session_id)},
                {"party", invitation.kind == consoles::GameInvitation::Kind::party},
                {"inviter", QString::fromStdString(invitation.inviter)},
                {"session", QString::fromStdString(invitation.session_name)},
                {"sent", static_cast<qint64>(invitation.sent.time_since_epoch().count())},
                {"unread", invitation.unread},
                {"players", invitation.players},
                {"maxPlayers", invitation.max_players},
                {"joinable", invitation.joining == Joining::joinable},
                {"state", invitation.joining == Joining::already_joined ? QStringLiteral("joined")
                        : invitation.joining == Joining::full ? QStringLiteral("full")
                        : invitation.joining == Joining::joinable ? QStringLiteral("joinable") : QStringLiteral("closed")}});
        }
        QMetaObject::invokeMethod(this, [this, run, invitations = std::move(invitations), shown] {
            if (run != invitation_run)
                return;
            game_invitations = invitations;
            shown_invitations = shown;
            // Unread and not yet seen on the Notifications page
            unread_invitations = 0;
            for (const auto &invitation : game_invitations) {
                if (invitation.unread && !seen_invitations.contains(QString::fromStdString(invitation.session_id)))
                    unread_invitations++;
            }
            emit invitationsChanged();
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::joinInvitation(int index, const QString &mac)
{
    if (index < 0 || static_cast<size_t>(index) >= game_invitations.size())
        return;
    const auto invitation = game_invitations[static_cast<size_t>(index)];
    const QString key = QString::fromStdString(invitation.session_id);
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
    invitation_action_stop = {};
    invitation_action_future = QtConcurrent::run([this, library = core.get(), console, user, invitation, key, mac, run = invitation_run, stop = invitation_action_stop.token()] {
        const bool party = invitation.kind == consoles::GameInvitation::Kind::party;
        const auto joined = party
            ? library->Chiaki().consoles().join_party_on(*console, *user, invitation.session_id, nullptr, stop)
            : library->Chiaki().consoles().join_on(*console, *user, invitation.session_id, nullptr, stop);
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
            // A game joined on the console is played by streaming it; a party only moves its voice chat there
            if (party || session)
                return;
            const QVariantList hosts = this->hosts();
            for (int i = 0; i < hosts.size(); i++) {
                const QVariantMap host = hosts.at(i).toMap();
                if (host.value("mac").toString() != mac || !host.value("registered").toBool())
                    continue;
                if (host.value("discovered").toBool())
                    connectToHost(i, host.value("name").toString());
                else
                    connectToHost(i);
                return;
            }
        }, Qt::QueuedConnection);
    });
}

void QmlBackend::dismissInvitation(int index)
{
    const auto user = core->PsnAppUser();
    if (!user || index < 0 || static_cast<size_t>(index) >= game_invitations.size())
        return;
    const auto ids = game_invitations[static_cast<size_t>(index)].notification_ids;
    game_invitations.erase(game_invitations.begin() + index);
    if (shown_invitations.value(index).toMap().value("unread").toBool())
        unread_invitations--;
    shown_invitations.removeAt(index);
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
            shown_titles.append(QVariantMap{
                {"name", QString::fromStdString(title.name)},
                {"icon", QString::fromStdString(title.icon_url)},
                {"progress", title.progress},
                {"earned", CountsOf(title.earned)},
                {"defined", CountsOf(title.defined)}});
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
                    {"earned", trophy.earned}};
                if (trophy.earned_at)
                    item.insert("earnedAt", static_cast<qint64>(trophy.earned_at->time_since_epoch().count()));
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
            // Registered is read here, where Settings lives. PSN names the primary PS4 with a placeholder,
            // and pairing saves it under its own name, so any registered PS4 counts, as in the host list.
            QVariantList marked;
            for (auto entry : consoles) {
                auto console = entry.toMap();
                const bool registered = console.value("mainPs4").toBool()
                    ? settings->GetPS4RegisteredHostsRegistered() > 0
                    : registeredHostOf(PsnHost(console.value("duid").toString(), console.value("name").toString(), ps5)).has_value();
                console.insert("registered", registered);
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
            cb.call({QString("[I] %1").arg(msg), true, false});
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

void QmlBackend::refreshAuth()
{
    PSNToken *psnToken = new PSNToken(settings, this);
    connect(psnToken, &PSNToken::PSNTokenError, this, [this](const QString &error) {
        qCWarning(chiakiGui) << "Could not refresh token. Automatic PSN Connection Unavailable!" << error;
    });
    connect(psnToken, &PSNToken::UnauthorizedError, this, &QmlBackend::psnCredsExpired);
    connect(psnToken, &PSNToken::PSNTokenSuccess, this, []() {
        qCWarning(chiakiGui) << "PSN Remote Connection Tokens Refreshed.";
    });
    connect(psnToken, &PSNToken::PSNTokenSuccess, this, &QmlBackend::updatePsnHosts);
    connect(psnToken, &PSNToken::Finished, psnToken, &QObject::deleteLater);
    QString refresh_token = settings->GetPsnRefreshToken();
    psnToken->RefreshPsnToken(std::move(refresh_token));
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
        return;

    std::vector<consoles::AccountConsole> listed;
    for(int i = 0; i < PSN_DEVICES_TRIES; i++)
    {
        auto answered = library->Chiaki().consoles().consoles_on_account(*user, consoles::Generation::ps5, stop);
        if(answered)
        {
            listed = std::move(answered.value());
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
        // skip devices that don't have remote play enabled
        if(console.remote_play_enabled())
            found.append(PsnHost(QString::fromStdString(console.device_uid().text()), QString::fromStdString(console.name()), true));
    }
    const auto main_ps4 = consoles::AccountConsole::main_ps4();
    found.append(PsnHost(QString::fromStdString(main_ps4.device_uid().text()), QString::fromStdString(main_ps4.name()), false));

    // The lists and Settings belong to the main thread
    QMetaObject::invokeMethod(this, [this, run, found] {
        if(run != psn_hosts_run)
            return;
        for (const auto &host : found)
        {
            if(!psn_nickname_hosts.contains(host.GetName()))
                psn_nickname_hosts.insert(host.GetName(), host);
            const bool registered = host.IsPS5() ? registeredHostOf(host).has_value() : settings->GetPS4RegisteredHostsRegistered() > 0;
            if(registered && !psn_hosts.contains(host.GetDuid()))
                psn_hosts.insert(host.GetDuid(), host);
        }
        emit hostsChanged();
        qCInfo(chiakiGui) << "Updated PSN hosts";
    }, Qt::QueuedConnection);
}

void QmlBackend::refreshPsnToken()
{
    QString expiry_s = settings->GetPsnAuthTokenExpiry();
    QString refresh = settings->GetPsnRefreshToken();
    if(expiry_s.isEmpty() || refresh.isEmpty())
        return;
    QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetTimeFormat());
    // give 1 minute buffer
    QDateTime now = QDateTime::currentDateTime().addSecs(60);
    if (now >= expiry)
        refreshAuth();
    else
        updatePsnHosts();
}

