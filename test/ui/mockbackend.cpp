// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "mockbackend.h"

#include <QLoggingCategory>

// The app has its own in qmlmainwindow.cpp
Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

MockBackend::MockBackend(QmlSettings *settings, QObject *parent)
	: QObject(parent), settings(settings)
{
}

static QVariantMap Console(const QString &name, const QString &address, const QString &mac, bool ps5, const QString &state, bool registered)
{
	return {{"name", name}, {"address", address}, {"mac", mac}, {"duid", ""}, {"ps5", ps5}, {"state", state}, {"registered", registered},
		{"discovered", true}, {"manual", false}, {"display", true}, {"app", state == "ready" ? "Sample Game" : ""}, {"titleId", ""}};
}

void MockBackend::Populate()
{
	hosts = {
		Console("Living Room PS5", "192.168.1.20", "aabbccddee01", true, "ready", true),
		Console("Bedroom PS5", "192.168.1.21", "aabbccddee02", true, "standby", true),
		Console("Office PS4", "192.168.1.22", "aabbccddee03", false, "standby", true),
		Console("PS5-448", "192.168.1.23", "aabbccddee04", true, "ready", false)};
	hidden_hosts = {QVariantMap{{"name", "Old PS4"}, {"mac", "aabbccddee09"}}};
	controllers = {QVariantMap{{"dualSense", true}, {"handheld", false}, {"steamVirtual", false}, {"dualSenseEdge", false}, {"playStation", true}}};
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	recently_played = {{"aabbccddee01", QVariantList{
		QVariantMap{{"name", "Sample Game"}, {"cover", ""}, {"titleId", "PPSA00001_00"}, {"lastPlayed", now - 3600000}},
		QVariantMap{{"name", "Another Game"}, {"cover", ""}, {"titleId", "PPSA00002_00"}, {"lastPlayed", now - 90000000}}}}};
	const auto invitation = [now](const QString &key, const QString &inviter, bool party, bool unread) {
		return QVariantMap{{"key", key}, {"inviter", inviter}, {"party", party}, {"session", "Sample Game"}, {"unread", unread},
			{"joinable", true}, {"players", 2}, {"maxPlayers", 4}, {"sent", now - 600000}, {"state", "open"}};
	};
	invitations = {invitation("a", "friend_one", false, true), invitation("b", "friend_two", true, false)};
	unread = 1;
	psn_pages = true;
	controller_type = "DualSense Wireless Controller";
	const QStringList names = {"Cross", "Moon", "Box", "Pyramid", "D-Pad Left", "D-Pad Right", "D-Pad Up", "D-Pad Down", "L1", "R1", "L3", "R3", "Options", "Share", "Touchpad", "PS"};
	for(int i = 0; i < names.size(); i++)
		mapping.append(QVariantMap{{"buttonName", names[i]}, {"buttonValue", 1 << i}, {"physicalButton", QStringList{QStringLiteral("b%1").arg(i)}}});
	// The same keys as the real measurement and connection rows
	session = nullptr;
	for(const auto &row : {std::pair{"picture", "HDR"}, {"peak", "812 nits"}, {"average", "96 nits"}})
		window.levels.append(QVariantMap{{"name", row.first}, {"value", row.second}});
	emit hostsChanged();
	emit hiddenHostsChanged();
	emit controllersChanged();
	emit recentlyPlayedChanged();
	emit invitationsChanged();
	emit psnTokenChanged();
	emit currentControllerMappingChanged();
	emit currentControllerTypeChanged();
	emit window.changed();
}

void MockBackend::StartSession()
{
	session = new MockSession(this);
	session->details = {QVariantMap{{"name", "round trip"}, {"value", "4.2 ms"}}, QVariantMap{{"name", "jitter"}, {"value", "0.8 ms"}}};
	emit sessionChanged(session);
}
