#include "psnqrsignin.h"

#include "corelibrary.h"

#include <libchiaking/chiaki_ng.hpp>

#include <QLoggingCategory>
#include <QUuid>
#include <QtConcurrent>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

using namespace libchiaking;

namespace
{
    QString StepName(users::QrSignInStep step)
    {
        switch(step)
        {
            case users::QrSignInStep::preparing: return QStringLiteral("preparing");
            case users::QrSignInStep::awaiting_approval: return QStringLiteral("awaitingApproval");
            case users::QrSignInStep::signing_in: return QStringLiteral("signingIn");
            case users::QrSignInStep::signed_in: return QStringLiteral("signedIn");
            case users::QrSignInStep::failed: return QStringLiteral("failed");
        }
        return QStringLiteral("failed");
    }

    QString FailureText(users::SignInErrorKind kind)
    {
        using Kind = users::SignInErrorKind;
        switch(kind)
        {
            case Kind::cancelled:
            case Kind::declined:
                return PsnQrSignIn::tr("Sign-in cancelled.");
            case Kind::invalid_request:
            case Kind::rejected:
            case Kind::verification_required:
                return PsnQrSignIn::tr("The sign-in was refused. Try again.");
            case Kind::expired:
                return PsnQrSignIn::tr("The sign-in codes expired before one was approved. Show a new code to try again.");
            case Kind::rate_limited:
                return PsnQrSignIn::tr("PlayStation is limiting requests. Try again later.");
            case Kind::unavailable:
                return PsnQrSignIn::tr("The PlayStation service is temporarily unavailable.");
            case Kind::layout_changed:
                return PsnQrSignIn::tr("The sign-in couldn’t finish. Try again.");
            case Kind::transport:
            case Kind::malformed:
                break;
        }
        return PsnQrSignIn::tr("Couldn’t reach or verify your PlayStation account. Try again.");
    }
}

PsnQrSignIn::PsnQrSignIn(QObject *parent)
    : QObject(parent)
{
}

PsnQrSignIn::~PsnQrSignIn()
{
    Stop();
}

template<typename Function> void PsnQrSignIn::Post(quint64 run, Function function)
{
    QMetaObject::invokeMethod(this, [this, run, function = std::move(function)] {
        if(run == current_run)
            function();
    }, Qt::QueuedConnection);
}

void PsnQrSignIn::Start(CoreLibrary *core, const QString &device_id)
{
    Stop();
    current_run++;
    Update(QStringLiteral("preparing"), {}, {}, {}, {});
    if(!core || !core->IsOpen())
    {
        Update(QStringLiteral("failed"), {}, {}, {}, tr("The PlayStation service is temporarily unavailable."));
        return;
    }
    library = core;
    stop_source = {};
    running = QtConcurrent::run(&PsnQrSignIn::Run, this, core, device_id, current_run, stop_source.token());
}

void PsnQrSignIn::Stop()
{
    stop_source.request_stop();
    running.waitForFinished();
}

void PsnQrSignIn::cancel()
{
    // Whatever the stopped run still reports is dropped, so the next one starts clean
    stop_source.request_stop();
    current_run++;
    if(library)
        library->CancelSignIn();
    Update(QStringLiteral("idle"), {}, {}, {}, {});
}

void PsnQrSignIn::Run(CoreLibrary *core, QString device_id, quint64 run, platform::StopToken stop)
{
    // A returning account signs in again as the device it was
    auto device = users::DeviceId::parse(device_id.toStdString());
    if(!device)
        device = users::DeviceId::generate(core->Platform().random());
    if(!device)
    {
        Post(run, [this] {
            Update(QStringLiteral("failed"), {}, {}, {}, FailureText(users::SignInErrorKind::invalid_request));
        });
        return;
    }
    const std::string correlation_id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    auto observer = [this, run](const users::QrSignInState &state) {
        QString step = StepName(state.step());
        QString url = QString::fromUtf8(state.approval_url().data(), static_cast<qsizetype>(state.approval_url().size()));
        QString code = QString::fromUtf8(state.user_code().data(), static_cast<qsizetype>(state.user_code().size()));
        QDateTime expires;
        if(const auto at = state.expires_at())
            expires = QDateTime::fromMSecsSinceEpoch(std::chrono::duration_cast<std::chrono::milliseconds>(at->time_since_epoch()).count());
        QString failure = state.failure() ? FailureText(*state.failure()) : QString();
        Post(run, [this, step, url, code, expires, failure] {
            Update(step, url, code, expires, failure);
        });
    };
    Expected<std::shared_ptr<users::PsUser>, users::SignInError> signed_in = unexpected(users::SignInError{users::SignInErrorKind::cancelled});
    core->SignIn([&] {
        signed_in = core->Chiaki().users().sign_in_with_qr(*device, correlation_id, stop, observer, users::QrSignInOptions{}.device_name("chiaki-ng"));
    });
    if(!signed_in)
    {
        const auto kind = signed_in.error().kind();
        qCWarning(chiakiGui) << "QR sign-in ended without an account:" << static_cast<int>(kind);
        Post(run, [this, kind] {
            // Stopping on purpose returns to the start, so nothing to show
            if(kind == users::SignInErrorKind::cancelled)
                Update(QStringLiteral("idle"), {}, {}, {}, {});
            else
                Update(QStringLiteral("failed"), {}, {}, {}, FailureText(kind));
        });
        return;
    }
    const auto &user = *signed_in.value();
    const QString online_id = QString::fromStdString(std::string(user.online_id()));
    const auto bytes = user.account_id().bytes();
    const QString account_id = QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(bytes.data()), static_cast<qsizetype>(bytes.size())).toBase64());
    qCInfo(chiakiGui) << "Signed in to PSN with a QR code";
    Post(run, [this, online_id, account_id] {
        Update(QStringLiteral("signedIn"), {}, {}, {}, {});
        emit signedIn(online_id, account_id);
    });
}

void PsnQrSignIn::Update(const QString &step, const QString &url, const QString &code, const QDateTime &expires, const QString &failure)
{
    current_step = step;
    approval_url = url;
    user_code = code;
    expires_at = expires;
    failure_text = failure;
    emit changed();
}
