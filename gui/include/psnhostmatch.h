// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QString>

namespace PsnHostMatch
{
inline QByteArray fingerprint(const QString &duid, const QString &mac)
{
    return QCryptographicHash::hash(duid.toLower().toLatin1() + ':' + mac.toLower().toLatin1(),
                                    QCryptographicHash::Sha256);
}

// A nickname is mutable. Only a previously verified pair or an explicit
// one-time check may substitute the saved nickname for a different PSN name.
enum class Decision { Skip, Ask, Match };

inline Decision checkRename(const QString &duid, const QString &mac, const QString &remoteName,
                          const QString &registeredName, int deviceCount, int registeredCount,
                          const QByteArray &verifiedPair)
{
    static const QRegularExpression deviceId(QStringLiteral("\\A[0-9a-fA-F]{64}\\z"));
    static const QRegularExpression serverMac(QStringLiteral("\\A[0-9a-fA-F]{12}\\z"));
    if (deviceCount != 1 || registeredCount != 1 || remoteName.trimmed().isEmpty()
        || registeredName.trimmed().isEmpty() || remoteName == registeredName
        || !deviceId.match(duid).hasMatch() || duid == QString(64, QLatin1Char('0'))
        || !serverMac.match(mac).hasMatch() || mac == QStringLiteral("000000000000"))
        return Decision::Skip;

    if (verifiedPair.isEmpty())
        return Decision::Ask;
    return verifiedPair == fingerprint(duid, mac) ? Decision::Match : Decision::Skip;
}
}
