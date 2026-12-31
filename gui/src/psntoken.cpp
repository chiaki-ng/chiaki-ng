#include "psntoken.h"
#include "psnaccountid.h"
#include <qjsonobject.h>
#include "jsonrequester.h"

#include <QObject>
#include <QDateTime>
#include <QDebug>

PSNToken::PSNToken(Settings *settings, QObject *parent)
    : QObject(parent)
    , settings(settings)
{
    send = [this](const QString &body) {
        JsonRequester* requester = new JsonRequester(this);
        connect(requester, &JsonRequester::requestFinished, this, &PSNToken::handleAccessTokenResponse);
        connect(requester, &JsonRequester::requestError, this, &PSNToken::handleErrorResponse);
        requester->makePostRequest(PSNAuth::TOKEN_URL, basicAuthHeader, "application/x-www-form-urlencoded", body);
    };
    basicAuthHeader = JsonRequester::generateBasicAuthHeader(PSNAuth::CLIENT_ID, PSNAuth::CLIENT_SECRET);
}

PSNToken *PSNToken::Running(const Settings *settings, quint64 account, const QObject *parent) {
    const auto held = settings->Accounts().Find(account);
    for (auto *request : parent->findChildren<PSNToken *>(Qt::FindDirectChildrenOnly))
        if (held && !request->answered && request->settings == settings && request->account == account && request->asked_with == held->refresh_token)
            return request;
    return nullptr;
}

bool PSNToken::Renew(quint64 account) {
    const auto held = settings->Accounts().Find(account);
    if (!held || !held->HasSignIn())
        return false;
    this->account = account;
    asked_with = held->refresh_token;
    QString body = QString("grant_type=refresh_token&refresh_token=%1&scope=psn:clientapp referenceDataService:countryConfig.read pushNotification:webSocket.desktop.connect sessionManager:remotePlaySession.system.update&redirect_uri=https://remoteplay.dl.playstation.net/remoteplay/redirect&").arg(asked_with);
    send(body);
    return true;
}

void PSNToken::handleAccessTokenResponse(const QString& url, const QJsonDocument& jsonDocument) {
    answered = true;
    QJsonObject object = jsonDocument.object();
    const QString access_token = object.value("access_token").toString();
    const QString refresh_token = object.value("refresh_token").toString();
    const bool whole = !access_token.isEmpty() && !refresh_token.isEmpty();
    const QDateTime expiry = QDateTime::currentDateTime().addSecs(object.value("expires_in").toInt());
    // By its ID, as another account may be in use by now
    QString current;
    const bool saved = settings->ChangeAccount(account, [&](SavedAccount &held) {
        current = held.refresh_token;
        if (current != asked_with || !whole)
            return false;
        held.token = access_token;
        held.refresh_token = refresh_token;
        held.token_expiry = expiry.toString(settings->GetExpiryFormat());
        return true;
    });
    if (!saved && (current.isEmpty() || current == asked_with)) {
        // Somebody else's answer that was saved first is the one that counts
        emit PSNTokenError(current.isEmpty() ? "Signed out while the sign-in was being renewed" : "PlayStation answered without a sign-in");
        emit Finished();
        return;
    }
    emit PSNTokenSuccess();
    emit Finished();
}

void PSNToken::handleErrorResponse(const QString& url, const QString& error, const QNetworkReply::NetworkError& err) {
    answered = true;
    // Only the sign-in that is still held can have expired. Said first, so that who waits knows why it failed
    if (err == QNetworkReply::ProtocolInvalidOperationError) {
        if (settings->HasSignIn(account, asked_with))
            emit UnauthorizedError();
        else if (Renew(account)) {
            // Another copy of the app renewed it, so the old one was refused
            answered = false;
            return;
        }
    }
    emit PSNTokenError(QString("[E] : Url (%1) returned error (%2) with error code (%3)").arg(url).arg(error).arg(err));
    emit Finished();
}
