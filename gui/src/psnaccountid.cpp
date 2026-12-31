#include "psnaccountid.h"
#include "jsonrequester.h"

#include <qjsonobject.h>
#include <QObject>
#include <QDebug>
#include <QUrl>

PSNAccountID::PSNAccountID(Settings *settings, QObject *parent)
    : QObject(parent)
    , settings(settings)
{
    basicAuthHeader = JsonRequester::generateBasicAuthHeader(PSNAuth::CLIENT_ID, PSNAuth::CLIENT_SECRET);
}

void PSNAccountID::GetPsnAccountId(QString redirectCode) {
    QString body = QString("grant_type=authorization_code&code=%1&scope=psn:clientapp referenceDataService:countryConfig.read pushNotification:webSocket.desktop.connect sessionManager:remotePlaySession.system.update&redirect_uri=https://remoteplay.dl.playstation.net/remoteplay/redirect&").arg(redirectCode);
    JsonRequester* requester = new JsonRequester(this);
    connect(requester, &JsonRequester::requestFinished, this, &PSNAccountID::handleAccessTokenResponse);
    connect(requester, &JsonRequester::requestError, this, &PSNAccountID::handleErrorResponse);
    requester->makePostRequest(PSNAuth::TOKEN_URL, basicAuthHeader, "application/x-www-form-urlencoded", std::move(body));
}

void PSNAccountID::handleAccessTokenResponse(const QString& url, const QJsonDocument& jsonDocument) {
    QJsonObject object = jsonDocument.object();
    access_token = object.value("access_token").toString();
    refresh_token = object.value("refresh_token").toString();
    if(access_token.isEmpty() || refresh_token.isEmpty())
    {
        emit AccountIDError(tr("PlayStation answered without a sign-in"));
        emit Finished();
        return;
    }
    QDateTime currentTime = QDateTime::currentDateTime();
    auto secondsLeft = object.value("expires_in").toInt();
    QDateTime expiry = currentTime.addSecs(secondsLeft);
    access_token_expiry = expiry.toString(settings->GetExpiryFormat());

    QString accountInfoUrl = QString("%1/%2").arg(PSNAuth::TOKEN_URL).arg(access_token);
    JsonRequester* requester = new JsonRequester(this);
    connect(requester, &JsonRequester::requestFinished, this, &PSNAccountID::handUserIDResponse);
    connect(requester, &JsonRequester::requestError, this, &PSNAccountID::handleErrorResponse);
    requester->makeGetRequest(accountInfoUrl, basicAuthHeader, "application/json");
}

void PSNAccountID::handUserIDResponse(const QString& url, const QJsonDocument& jsonDocument) {
    QJsonObject object = jsonDocument.object();
    QString user_id = object.value("user_id").toString();
    bool ok = false;
    const qint64 account = user_id.toLongLong(&ok);
    if(!ok || account <= 0)
    {
        emit AccountIDError(tr("PlayStation answered without an account ID"));
        emit Finished();
        return;
    }
    QByteArray byte_representation = to_bytes_little_endian(account, 8);
    // Only now, so that a failure in between leaves no sign-in of one account with the ID of another
    // This sign-in brings no online ID, and neither access to PSN's pages, so what is held of it stays
    SavedAccount signed_in = settings->Accounts().Find(account).value_or(SavedAccount{.id = static_cast<quint64>(account)});
    signed_in.token = access_token;
    signed_in.refresh_token = refresh_token;
    signed_in.token_expiry = access_token_expiry;
    // Beside another that is in use, which the app changes when nothing is in the way
    settings->AddAccount(signed_in);
    emit AccountIDResponse(byte_representation.toBase64());
    emit Finished();
}

void PSNAccountID::handleErrorResponse(const QString& url, const QString& error, const QNetworkReply::NetworkError& err) {
    // The address of the second request ends with the access token, and the error repeats the address
    QString text = error;
    for(const QString &address : {url, QUrl(url).toString(QUrl::FullyEncoded), QUrl(url).toDisplayString()})
        text.replace(address, PSNAuth::TOKEN_URL);
    const QString token = url.mid(PSNAuth::TOKEN_URL.size() + 1);
    if(!token.isEmpty())
        text.replace(token, "...");
    emit AccountIDError(text);
    emit Finished();
}
