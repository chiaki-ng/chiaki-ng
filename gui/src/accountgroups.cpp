#include "accountgroups.h"
#include "host.h"

#include <QCoreApplication>
#include <QSettings>

static QStringList RegisteredMacs(const QString &profile)
{
    const QString app = QCoreApplication::applicationName();
    QSettings store(QCoreApplication::organizationName(), profile.isEmpty() ? app : QStringLiteral("%1-%2").arg(app, profile));
    QStringList macs;
    const int count = store.beginReadArray("registered_hosts");
    for (int i = 0; i < count; i++) {
        store.setArrayIndex(i);
        macs.append(RegisteredHost::LoadFromSettings(&store).GetServerMAC().ToString());
    }
    store.endArray();
    return macs;
}

void AddConsoleAccounts(QVariantList &rows, const QStringList &profiles, const QString &current_profile, const QString &default_name)
{
    QStringList all_profiles = profiles;
    all_profiles.prepend(QString());
    QMap<QString, QVariantList> accounts;
    for (const QString &profile : all_profiles) {
        const QVariantMap account = {
            {"profile", profile},
            {"label", !profile.isEmpty() ? profile : !default_name.isEmpty() ? default_name : QStringLiteral("default")},
            {"current", profile == current_profile},
        };
        for (const QString &mac : RegisteredMacs(profile))
            accounts[mac].append(account);
    }
    for (QVariant &row : rows) {
        QVariantMap m = row.toMap();
        if (m.value("discovered").toBool() && accounts.contains(m.value("mac").toString())) {
            m["accounts"] = accounts.value(m.value("mac").toString());
            row = m;
        }
    }
}

int ConsoleRowIndex(const QVariantList &rows, const QString &mac)
{
    for (int i = 0; i < rows.size(); i++) {
        const QVariantMap m = rows.at(i).toMap();
        if (m.value("display").toBool() && m.value("mac").toString() == mac)
            return i;
    }
    return -1;
}
