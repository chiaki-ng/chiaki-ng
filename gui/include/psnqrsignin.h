#pragma once

#include <libchiaking/platform/runtime/stop_token.hpp>

#include <QDateTime>
#include <QFuture>
#include <QObject>
#include <QString>

class CoreLibrary;

// Signs in to PSN with a QR code: the core asks PSN for a code, the app shows it, and the person approves it
// on another device signed in to PlayStation. The core waits for the approval, issues new codes as old ones
// expire and keeps the signed-in account, which it saves through the app's credential store.
class PsnQrSignIn : public QObject
{
    Q_OBJECT
    // idle, preparing, awaitingApproval, signingIn, signedIn or failed
    Q_PROPERTY(QString step READ step NOTIFY changed)
    // The address to show as the QR code
    Q_PROPERTY(QString approvalUrl READ approvalUrl NOTIFY changed)
    // The six digits shown beside the code
    Q_PROPERTY(QString userCode READ userCode NOTIFY changed)
    Q_PROPERTY(QDateTime expiresAt READ expiresAt NOTIFY changed)
    // Why the sign-in ended without an account, ready to show
    Q_PROPERTY(QString failure READ failure NOTIFY changed)

public:
    explicit PsnQrSignIn(QObject *parent = nullptr);
    ~PsnQrSignIn();

    QString step() const { return current_step; }
    QString approvalUrl() const { return approval_url; }
    QString userCode() const { return user_code; }
    QDateTime expiresAt() const { return expires_at; }
    QString failure() const { return failure_text; }

    // Starts a sign-in as device_id, or as a new device when it is empty; a running one is stopped first
    void Start(CoreLibrary *core, const QString &device_id);
    // Stops a running sign-in and waits for it to end, as the core it runs on may close next
    void Stop();

    Q_INVOKABLE void cancel();

signals:
    void changed();
    // The core holds the account and has saved it
    void signedIn(const QString &online_id);

private:
    void Run(CoreLibrary *core, QString device_id, libchiaking::platform::StopToken stop);
    void Update(const QString &step, const QString &url, const QString &code, const QDateTime &expires, const QString &failure);

    QString current_step = QStringLiteral("idle");
    QString approval_url;
    QString user_code;
    QDateTime expires_at;
    QString failure_text;
    libchiaking::platform::StopSource stop_source;
    QFuture<void> running;
};
