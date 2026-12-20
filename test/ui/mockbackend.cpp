// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "mockbackend.h"

#include <QLoggingCategory>
#include <QTimer>

// The app has its own in qmlmainwindow.cpp
Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

MockBackend::MockBackend(QmlSettings *settings, Settings *stored, QObject *parent)
	: QObject(parent), settings(settings), stored(stored)
{
	connect(&mapper, &ControllerMapper::mappingChanged, this, [this] {
		mapping_altered = mapper.CanUndo() || !mapper.IsDefault();
		emit controllerMappingAlteredChanged();
	});
	connect(&mapper, &ControllerMapper::saveWanted, this, [this] {
		calls << "saveMapping";
		saved_mappings[mapped_controller] = mapper.Inputs();
	});
	connect(this, &MockBackend::enableAnalogStickMappingChanged, this, [this] { mapper.SetSticks(stick_mapping); });
}

static QVariantMap Console(const QString &name, const QString &address, const QString &mac, bool ps5, const QString &state, bool registered)
{
	return {{"id", mac}, {"name", name}, {"address", address}, {"mac", mac}, {"duid", ""}, {"ps5", ps5}, {"state", state}, {"registered", registered},
		{"discovered", true}, {"manual", false}, {"display", true}, {"app", state == "ready" ? "Sample Game" : ""}, {"titleId", ""}};
}

static QVariant With(const QVariant &base, const QVariantMap &changes)
{
	QVariantMap map = base.toMap();
	map.insert(changes);
	return map;
}

void MockBackend::loseFirstConsole()
{
	hosts.removeFirst();
	emit hostsChanged();
}

void MockBackend::firstConsoleRests()
{
	hosts[0] = With(hosts[0], {{"state", "standby"}, {"app", ""}});
	emit hostsChanged();
}

// Nothing is signed in: the screens only look at whether these settings hold something
void MockBackend::signInForTest()
{
	stored->SetPsnOnlineId("sample_player");
	settings->setPsnRefreshToken("sample");
	settings->setPsnAuthToken("sample");
	settings->setPsnAccountId("c2FtcGxlIQ==");
	// The PS5s an invitation can be joined on
	const uint8_t macs[][6] = {{0xaa, 0xbb, 0xcc, 0xdd, 0xee, 1}, {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 2}};
	const char *names[] = {"Living Room PS5", "Bedroom PS5"};
	for(int i = 0; i < 2; i++)
		stored->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC(macs[i]), names[i], {}, {}, 0, 0, {}, {}));
	account_details = {{"plus", true}, {"tier", "premium"}};
	emit accountDetailsChanged();
	emit psnTokenChanged();
}

void MockBackend::failRegistration()
{
	registration.call({"The console didn't accept the PIN.", false, true});
}

void MockBackend::finishRegistration()
{
	registration.call({"Saving the registration", true, false});
	registration.call({QString(), true, true});
}

void MockBackend::registerNewConsole()
{
	const uint8_t mac[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0x20};
	stored->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC(mac), "Attic PS5", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, {}, {}));
	finishRegistration();
	QTimer::singleShot(900, this, [this] {
		hosts.insert(1, Console("Attic PS5", "192.168.1.60", "aabbccddee20", true, "ready", true));
		emit hostsChanged();
	});
}

void MockBackend::addManualHost(const QString &mac, const QString &address)
{
	calls << QStringLiteral("addManualHost(%1,%2)").arg(mac, address) << "addManualHost";
	if(mac.isEmpty())
		hosts.append(With(Console(address, address, "", false, "unknown", false), {{"id", "address:" + address}, {"discovered", false}, {"manual", true}, {"app", ""}}));
	else
		for(auto &host : hosts)
			if(host.toMap().value("mac") == mac)
				host = With(host, {{"manual", true}, {"address", address}});
	emit hostsChanged();
}

void MockBackend::failQrSignIn()
{
	qr.step = "failed";
	qr.failure = "PlayStation didn't answer.";
	emit qr.changed();
}

void MockBackend::namePrivately()
{
	for(auto &host : hosts)
		host = With(host, {{"name", "Secret"}, {"app", ""}});
	for(auto &host : hidden_hosts)
		host = With(host, {{"name", "Secret"}});
	for(const auto &known : stored->GetRegisteredHosts())
		stored->AddRegisteredHost(RegisteredHost(known.GetTarget(), known.GetServerMAC(), "Secret", QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, {}, {}));
	emit hostsChanged();
	emit hiddenHostsChanged();
}

void MockBackend::showQrCode()
{
	qr.step = "awaitingApproval";
	qr.url = "https://example.com/sample";
	qr.code = "123456";
	emit qr.changed();
}

// The page this came from is gone by the time its answer shows
void MockBackend::finishQrSignIn()
{
	emit qr.signedIn("sample_player", "c2FtcGxlIQ==");
}

void MockBackend::sendUglyError()
{
	emit error("Couldn't start the stream", "<img src='http://127.0.0.1:1/seen.png'> " + QString("A reason that goes on for longer than one line can hold. ").repeated(5));
}

void MockBackend::shareName()
{
	hosts[0] = With(hosts[0], {{"name", "<b>Den</b>"}});
	emit hostsChanged();
}

void MockBackend::forgetConsolePin(const QString &mac)
{
	calls << "forgetConsolePin";
	for(auto &host : hosts)
		if(host.toMap().value("mac") == mac)
			host = With(host, {{"pinSaved", false}});
	emit hostsChanged();
}

bool MockBackend::setConsoleAddress(const QString &mac, const QString &value)
{
	calls << "setConsoleAddress";
	if(value.contains(' '))
		return false;
	addresses[mac] = value.trimmed();
	for(auto &host : hosts)
		if(host.toMap().value("mac") == mac)
			host = With(host, {{"manual", !value.trimmed().isEmpty()}});
	emit hostsChanged();
	return true;
}

bool MockBackend::renameConsole(const QString &mac, const QString &name)
{
	calls << QStringLiteral("renameConsole(%1,%2)").arg(mac, name) << "renameConsole";
	for(auto &host : hosts)
		if(host.toMap().value("mac") == mac)
			host = With(host, {{"name", name.trimmed()}});
	emit hostsChanged();
	return true;
}

void MockBackend::deleteHost(const QString &id)
{
	calls << QStringLiteral("deleteHost(%1)").arg(id) << "deleteHost";
	for(qsizetype i = 0; i < hosts.size(); i++)
	{
		const auto host = hosts[i].toMap();
		if(host.value("id") != id)
			continue;
		addresses.remove(id);
		if(host.value("discovered").toBool())
			hosts[i] = With(host, {{"manual", false}});
		else
			hosts.removeAt(i);
		break;
	}
	emit hostsChanged();
}

void MockBackend::makeAwkward()
{
	hosts[1] = With(hosts[1], {{"name", "Living Room PS5"}, {"manual", true}});
	addresses["aabbccddee02"] = "ps5.vpn";
	stored->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC((const uint8_t *)"\xaa\xbb\xcc\xdd\xee\x02"), "Living Room PS5", {}, {}, 0, 0, {}, {}));
	auto main_ps4 = Console("Main PS4 Console", "", "", false, "unknown", true);
	main_ps4.remove("mac");
	hosts.insert(5, With(main_ps4, {{"id", "psn:main"}, {"duid", "main"}, {"discovered", false}, {"app", ""}}));
	hosts.append(With(Console("10.0.0.9", "10.0.0.9", "", false, "unknown", false), {{"id", "address:10.0.0.9"}, {"discovered", false}, {"manual", true}, {"app", ""}}));
	emit hostsChanged();
}

void MockBackend::shuffleConsoles()
{
	std::reverse(hosts.begin(), hosts.end());
	std::reverse(invitations.begin(), invitations.end());
	emit hostsChanged();
	emit invitationsChanged();
}

void MockBackend::dismissInvitation(const QString &key)
{
	calls << QStringLiteral("dismissInvitation(%1)").arg(key) << "dismissInvitation";
	invitations.removeIf([&key](const QVariant &invitation) { return invitation.toMap().value("key") == key; });
	emit invitationsChanged();
}

void MockBackend::dismissAllInvitations()
{
	calls << "dismissAllInvitations";
	invitations.clear();
	emit invitationsChanged();
}

void MockBackend::listAccountConsoles(bool ps5)
{
	calls << "listAccountConsoles";
	const auto console = [ps5](const QString &name, bool enabled, bool registered) {
		return QVariantMap{{"duid", name}, {"name", name}, {"ps5", ps5}, {"remotePlayEnabled", enabled}, {"registered", registered}};
	};
	QTimer::singleShot(50, this, [this, ps5, console] {
		emit accountConsolesListed(ps5, ps5 ? QVariantList{console("Living Room PS5", true, true), console("Guest PS5", true, false), console("Attic PS5", false, false)} : QVariantList{}, QString());
	});
}

void MockBackend::loadTrophies()
{
	calls << "loadTrophies";
	if(trophies_fail)
	{
		emit trophiesLoaded({}, {}, "Couldn't load trophies from PlayStation. Try again later.");
		return;
	}
	const auto counts = [](int platinum, int gold, int silver, int bronze) {
		return QVariantMap{{"platinum", platinum}, {"gold", gold}, {"silver", silver}, {"bronze", bronze}};
	};
	const auto title = [&](const QString &name, int progress, const QVariantMap &earned, const QStringList &platforms) {
		return QVariantMap{{"name", name}, {"icon", ""}, {"progress", progress}, {"earned", earned}, {"defined", counts(1, 3, 8, 30)},
			{"platforms", platforms}, {"lastUpdated", QDateTime::currentMSecsSinceEpoch() - 86400000ll * progress}};
	};
	QVariantList titles{title("Sample Game", 42, counts(0, 1, 4, 13), {"PS5"}), title("Another Game With A Much Longer Name Than Most", 100, counts(1, 3, 8, 30), {"PS4", "PS5"}),
		title("Untouched", 0, counts(0, 0, 0, 0), {"PS4"})};
	for(int i = 0; i < 20; i++)
		titles.append(title(QStringLiteral("Game %1").arg(i + 4), i * 4 + 1, counts(0, 0, i % 3, i + 1), {"PS4"}));
	emit trophiesLoaded({{"level", 312}, {"progress", 64}, {"earned", counts(4, 38, 171, 902)}}, titles, QString());
}

void MockBackend::loadTitleTrophies(int index)
{
	calls << QStringLiteral("loadTitleTrophies(%1)").arg(index);
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QVariantList trophies;
	const QStringList grades = {"platinum", "gold", "silver", "bronze", "bronze", "bronze"};
	for(int i = 0; i < 24; i++)
	{
		QVariantMap trophy{{"name", QStringLiteral("Trophy %1").arg(i + 1)}, {"detail", QStringLiteral("Do the thing the trophy asks for %1 times.").arg(i + 1)}, {"icon", ""},
			{"grade", grades[i % 6]}, {"hidden", i % 5 == 3}, {"earned", i % 3 == 1}, {"earnedRate", 2.5 + i * 3.7},
			{"group", i < 18 ? "default" : "001"}, {"groupName", i < 18 ? "Base game" : "The Sample Expansion"}};
		if(i % 3 == 1)
			trophy.insert("earnedAt", now - 86400000ll * i);
		if(i % 6 == 2)
			trophy.insert({{"progress", i}, {"target", 50}});
		trophies.append(trophy);
	}
	QTimer::singleShot(50, this, [this, index, trophies] { emit titleTrophiesLoaded(index, trophies, QString()); });
}

void MockBackend::Populate()
{
	hosts = {
		Console("Living Room PS5", "192.168.1.20", "aabbccddee01", true, "ready", true),
		Console("Bedroom PS5", "192.168.1.21", "aabbccddee02", true, "standby", true),
		Console("Office PS4", "192.168.1.22", "aabbccddee03", false, "standby", true),
		Console("PS5-448", "192.168.1.23", "aabbccddee04", true, "ready", false)};
	hidden_hosts = {QVariantMap{{"name", "Old PS4"}, {"mac", "aabbccddee09"}}, QVariantMap{{"name", "Old PS5"}, {"mac", "aabbccddee0a"}}};
	controllers = {QVariantMap{{"dualSense", true}, {"handheld", false}, {"steamVirtual", false}, {"dualSenseEdge", false}, {"playStation", true},
		{"vidpid", "0x054c:0x0ce6"}, {"name", "DualSense Wireless Controller"}}};
	hosts[0] = With(hosts[0], {{"internet", true}, {"pinSaved", true}});
	auto over_internet = Console("Beach House PS5", "", "aabbccddee05", true, "", true);
	hosts.append(With(over_internet, {{"discovered", false}, {"duid", "0000"}, {"app", ""}}));
	hosts.append(With(Console("Cabin PS5", "192.168.1.40", "aabbccddee06", true, "unknown", true), {{"discovered", false}, {"away", true}, {"waking", false}, {"app", ""}}));
	hosts.append(With(Console("Old PS4", "", "aabbccddee07", false, "unknown", true), {{"discovered", false}, {"away", true}, {"waking", false}, {"app", ""}}));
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
	ChooseController("0x054c:0x0ce6", "DualSense Wireless Controller");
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
	emit window.changed();
}

void MockBackend::showCovers()
{
	QVariantList titles = recently_played.value("aabbccddee01").toList();
	for(auto &title : titles)
		title = With(title.toMap(), {{"cover", qEnvironmentVariable("CHIAKI_UI_COVER", "qrc:/icons/chiaking.svg")}});
	recently_played["aabbccddee01"] = titles;
	emit recentlyPlayedChanged();
}

void MockBackend::ChooseController(const QString &vidpid, const QString &name)
{
	const ControllerInputs inputs = ParseControllerInputs("0,*,a:b0,b:b1,x:b2,y:b3,back:b4,guide:b5,start:b6,leftstick:b7,rightstick:b8,"
		"leftshoulder:b9,rightshoulder:b10,dpup:b11,dpdown:b12,dpleft:b13,dpright:b14,touchpad:b15,misc1:b16,paddle1:b17,"
		"leftx:a0,lefty:a1,rightx:a2,righty:a3,lefttrigger:a4,righttrigger:a5");
	controller_type = name;
	mapping_running = true;
	mapped_controller = vidpid;
	mapper.Load(vidpid, name, saved_mappings.value(vidpid, inputs), inputs, true);
	emit currentControllerTypeChanged();
	emit controllerMappingInProgressChanged();
}

void MockBackend::StartSession(bool connected)
{
	// As the window does for each session
	window.input_grabs = 0;
	session = new MockSession(this);
	session->calls = &calls;
	session->connected = connected;
	session->players = new MockPlayers(&calls, stream_profile["ps5"].toBool(), session);
	session->details = {QVariantMap{{"name", "round trip"}, {"value", "4.2 ms"}}, QVariantMap{{"name", "jitter"}, {"value", "0.8 ms"}}};
	voice.voice.SetInStream(true);
	emit sessionChanged(session);
}

void MockBackend::EndSession(const QString &title, const QString &text)
{
	if(!session)
		return;
	if(!title.isEmpty() && !lifecycle.StreamsAgain())
		emit sessionError(title, text);
	const auto next = lifecycle.Ended(session->connected, !title.isEmpty(), false);
	// As the window does for each session
	window.loading_done = false;
	emit window.loadingTransitionCompleteChanged();
	session->deleteLater();
	session = nullptr;
	voice.voice.SetInStream(false);
	window.input_grabs = 0;
	emit sessionChanged(nullptr);
	if(next == StreamLifecycle::Next::Again || next == StreamLifecycle::Next::Resume)
		QTimer::singleShot(50, this, &MockBackend::StartAgain);
}

void MockBackend::StartAgain()
{
	lifecycle.WithChosen(settings, [this] { started_with = {{"resolutionLocalPS5", settings->property("resolutionLocalPS5")}}; });
	window.loading_done = false;
	emit window.loadingTransitionCompleteChanged();
	StartSession(false);
	lifecycle.Started();
}

void MockBackend::stopSession(bool sleep)
{
	calls << "stopSession";
	lifecycle.Stop();
	QTimer::singleShot(0, this, [this] { EndSession(); });
}

void MockBackend::restartSession(const QVariantList &changes)
{
	calls << "restartSession";
	if(!lifecycle.Restart(changes))
		return;
	if(session)
		EndSession();
	else
		QTimer::singleShot(50, this, &MockBackend::StartAgain);
}

void MockBackend::restartWithSavedSettings()
{
	calls << "restartWithSavedSettings";
	if(!lifecycle.RestartWithSaved())
		return;
	if(session)
		EndSession();
	else
		QTimer::singleShot(50, this, &MockBackend::StartAgain);
}

void MockBackend::dismissStreamMessage()
{
	calls << "dismissStreamMessage";
	if(lifecycle.Dismiss())
		calls << "quit";
}

void MockBackend::AddConsoles(Settings &settings)
{
	int last = 1;
	for(const char *name : {"Living Room PS5", "Bedroom PS5"})
	{
		const uint8_t mac[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, static_cast<uint8_t>(last++)};
		settings.AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC(mac), name, QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, {}, {}));
	}
}

void MockBackend::unhideHost(const QString &mac_string)
{
	calls << "unhideHost";
	hidden_hosts.removeIf([&mac_string](const QVariant &host) { return host.toMap().value("mac") == mac_string; });
	emit hiddenHostsChanged();
}

void MockBackend::controllerMappingReset()
{
	calls << "controllerMappingReset";
	saved_mappings.remove(mapped_controller);
	controllerMappingQuit();
}

void MockBackend::controllerMappingQuit()
{
	calls << "controllerMappingQuit";
	mapper.Flush();
	mapper.Unload();
	mapping_running = false;
	emit controllerMappingInProgressChanged();
}
