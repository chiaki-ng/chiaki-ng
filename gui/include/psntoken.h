#ifndef PSNTOKEN_H
#define PSNTOKEN_H

#include "settings.h"

#include <functional>
#include <ostream>
#include <QNetworkReply>
#include <qobject.h>
#include <sstream>

class PSNToken : public QObject {
    Q_OBJECT

public:
    PSNToken(Settings *settings, QObject* parent = nullptr);
    // Renews the Remote Play access of one account, which the answer is saved for wherever that is by then;
    // false when it isn't signed in
    bool Renew(quint64 account);
    // One that is waiting for this account's answer already, as a second would make the first one's useless
    static PSNToken *Running(const Settings *settings, quint64 account, const QObject *parent);
    quint64 Account() const { return account; }
    // The refresh token that the last answer is about
    const QString &AskedWith() const { return asked_with; }

signals:
    void PSNTokenSuccess();
    void PSNTokenError(const QString error);
    void UnauthorizedError();
    void Finished();

private:
    friend class SettingsTest;

    // Asks PlayStation, which a test must not
    std::function<void(const QString &body)> send;
    QString basicAuthHeader;
    quint64 account = 0;
    QString asked_with;
    bool answered = false;
    Settings *settings = {};

private slots:
    void handleAccessTokenResponse(const QString& url, const QJsonDocument& jsonDocument);
    void handleErrorResponse(const QString& url, const QString& error, const QNetworkReply::NetworkError& err);
};

#endif //PSNTOKEN_H