// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "mockbackend.h"
#include "playerbuttons.h"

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
		if(mapper.ForPlayer())
			this->stored->SetPlayerButtons(mapper.Player() - 1, mapper.IsDefault() ? QString() : PlayerButtons::Saved(PlayerButtons::FromMapper(mapper.Inputs())));
		else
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
	stored->SignedIn({.id = SavedAccounts::IdOf("c2FtcGxlISE="), .name = "sample_player", .token = "sample", .token_expiry = "2030-01-01", .refresh_token = "sample"});
	TellOfAccounts();
	// The PS5s an invitation can be joined on
	const uint8_t macs[][6] = {{0xaa, 0xbb, 0xcc, 0xdd, 0xee, 1}, {0xaa, 0xbb, 0xcc, 0xdd, 0xee, 2}};
	const char *names[] = {"Living Room PS5", "Bedroom PS5"};
	for(int i = 0; i < 2; i++)
		stored->AddRegisteredHost(RegisteredHost(CHIAKI_TARGET_PS5_1, HostMAC(macs[i]), names[i], {}, {}, 0, 0, {}, {}));
	account_details = {{"plus", true}, {"tier", "premium"}};
	emit accountDetailsChanged();
	emit psnTokenChanged();
}

void MockBackend::Socialise()
{
	using Conversation = libchiaking::messages::Conversation;
	using ChatThread = libchiaking::messages::ChatThread;
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto at = [now](int minutes) { return libchiaking::messages::MessageTime(std::chrono::milliseconds(now - minutes * 60000LL)); };
	const auto refuses = [this] { return psn_refuses.load(); };
	psn->noted = [this](const QString &call) { QMetaObject::invokeMethod(this, [this, call] { calls << call << call.section(' ', 0, 0); }, Qt::QueuedConnection); };
	psn->conversations = [at, refuses]() -> PsnService::Answer<std::vector<Conversation>> {
		if(refuses() >= 0)
			return FakePsnService::Refuse(FakePsnService::Reason(refuses()));
		return std::vector{
			Conversation{.group_id = "g1", .thread_id = "t1", .members = {{"2", "friend_one"}}, .latest = FakePsnService::Message("m4", "", 0), .updated = at(3), .unread = true},
			Conversation{.group_id = "g2", .thread_id = "t2", .group = true, .name = "Weekend Squad", .latest = FakePsnService::Message("n", "", 0, true), .updated = at(200)},
			Conversation{.group_id = "g3", .thread_id = "t3", .group = true, .members = {{"3", "friend_two"}, {"4", "friend_three"}, {"5", "someone_with_a_long_name"}},
				.latest = FakePsnService::Message("o", "", 0, false, "friend_two"), .updated = at(4000)}};
	};
	psn->thread = [now, refuses](const std::string &before) -> PsnService::Answer<ChatThread> {
		if(refuses() >= 0)
			return FakePsnService::Refuse(FakePsnService::Reason(refuses()));
		if(!before.empty())
			return ChatThread{{FakePsnService::Message("m0", "The very first message", now - 90000000)}, true};
		auto picture = FakePsnService::Message("m3", "", now - 240000);
		picture.kind = libchiaking::messages::ChatMessage::Kind::other;
		return ChatThread{{FakePsnService::Message("m1", "Are you online tonight?", now - 3600000),
			FakePsnService::Message("m2", "Yes, around eight.", now - 3000000, true), picture,
			FakePsnService::Message("m4", "Look at https://example.com/clip before we start", now - 180000)}, false};
	};
	psn->send = [refuses](const std::string &text) -> PsnService::Answer<libchiaking::messages::ChatMessage> {
		if(refuses() >= 0)
			return FakePsnService::Refuse(FakePsnService::Reason(refuses()));
		static std::atomic_int count = 0;
		return FakePsnService::Message("sent" + std::to_string(++count), text, QDateTime::currentMSecsSinceEpoch(), true);
	};
	psn->friends = [refuses]() -> PsnService::Answer<std::vector<libchiaking::consoles::PsnFriend>> {
		if(refuses() >= 0)
			return FakePsnService::Refuse(FakePsnService::Reason(refuses()));
		return std::vector{FakePsnService::Friend("2", "friend_one", true, "Sample Game", "https://example.invalid/friend.png#face"), FakePsnService::Friend("3", "friend_two", true),
			FakePsnService::Friend("4", "friend_three"), FakePsnService::Friend("5", "")};
	};
	psn->session = [refuses](const std::string &) -> PsnService::Answer<std::optional<libchiaking::consoles::OwnGameSession>> {
		if(refuses() >= 0)
			return FakePsnService::Refuse(FakePsnService::Reason(refuses()));
		return std::optional(libchiaking::consoles::OwnGameSession{.session_id = "s1", .name = "Squad", .players = 2, .max_players = 4, .open_to_anyone = true});
	};
	psn->invite = [refuses]() -> PsnService::Answer<void> {
		if(refuses() >= 0)
			return FakePsnService::Refuse(FakePsnService::Reason(refuses()));
		return {};
	};
	connect(&voice.voice, &PartyVoiceChat::Changed, this, [this] {
		const auto &party = voice.voice;
		social.Party()->SetTarget(party.Phase() == QLatin1String("live") ? std::optional(PsnInvite::Target{
			.kind = libchiaking::consoles::InvitationTarget::Kind::party, .session_id = party.PartyId().toStdString()}) : std::nullopt);
	});
	social.Use(libchiaking::AccountId::parse("1"), psn);
}

void MockBackend::breakPsn(const QString &reason)
{
	const QMap<QString, FakePsnService::Reason> reasons{{"expired", FakePsnService::Reason::sign_in_expired}, {"offline", FakePsnService::Reason::unavailable},
		{"refused", FakePsnService::Reason::rejected}, {"busy", FakePsnService::Reason::rate_limited}};
	psn_refuses = reason.isEmpty() ? -1 : static_cast<int>(reasons.value(reason, FakePsnService::Reason::unavailable));
}

// Forty messages, read ten at a time
void MockBackend::longConversation()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	psn->thread = [now](const std::string &before) -> PsnService::Answer<libchiaking::messages::ChatThread> {
		const int end = before.empty() ? 40 : std::stoi(before.substr(1)) - 100;
		libchiaking::messages::ChatThread thread;
		for(int i = std::max(0, end - 10); i < end; i++)
			thread.messages.push_back(FakePsnService::Message("x" + std::to_string(100 + i), "Message number " + std::to_string(i), now - (40 - i) * 60000, i % 3 == 0));
		thread.complete = end <= 10;
		return thread;
	};
}

// Forty messages of very different heights, read ten at a time
void MockBackend::unevenConversation()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	psn->thread = [now](const std::string &before) -> PsnService::Answer<libchiaking::messages::ChatThread> {
		const int end = before.empty() ? 40 : std::stoi(before.substr(1)) - 100;
		libchiaking::messages::ChatThread thread;
		for(int i = std::max(0, end - 10); i < end; i++)
			thread.messages.push_back(FakePsnService::Message("x" + std::to_string(100 + i), "Number " + std::to_string(i) + std::string(static_cast<size_t>(i * 37 % 11) * 90, 'w'), now - (40 - i) * 60000));
		thread.complete = end <= 10;
		return thread;
	};
}

// Somebody writes in the open conversation
void MockBackend::conversationGrows()
{
	psn->thread = [last = psn->thread, number = ++grown](const std::string &before) {
		auto thread = last(before);
		if(thread && before.empty())
			thread->messages.push_back(FakePsnService::Message("y" + std::to_string(number), "New message " + std::to_string(number), QDateTime::currentMSecsSinceEpoch()));
		return thread;
	};
	psn->ArriveMessage("friend_one", "g1", "t1");
}

// Text that could break a layout or be taken for a page
void MockBackend::oddConversation()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	psn->thread = [now](const std::string &) -> PsnService::Answer<libchiaking::messages::ChatThread> {
		const auto text = [](const char8_t *value) { return std::string(reinterpret_cast<const char *>(value)); };
		return libchiaking::messages::ChatThread{{
			FakePsnService::Message("a", "<b>bold</b> <img src=\"https://example.invalid/x.png\"> & <a href='x'>here</a>", now - 900000),
			FakePsnService::Message("b", text(u8"\u05e9\u05dc\u05d5\u05dd, \u05de\u05d4 \u05e0\u05e9\u05de\u05e2? \u0645\u0631\u062d\u0628\u0627"), now - 800000),
			FakePsnService::Message("c", text(u8"\U0001F3AE\U0001F468\u200D\U0001F469\u200D\U0001F467 \U0001F44D\U0001F3FD"), now - 700000, true),
			FakePsnService::Message("d", std::string(400, 'w'), now - 600000),
			FakePsnService::Message("e", "one\ntwo\n\nthree https://example.com/" + std::string(200, 'p') + " http://example.org", now - 500000, false, std::string(80, 'n')),
			FakePsnService::Message("f", "https://www.playstation.com.account.signin.and.some.more.that.goes.on.and.on.until.evil.example/login?next=" + std::string(420, 'q'), now - 400000)}, true};
	};
}

// One message that is taller than a small window
void MockBackend::tallConversation()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	psn->thread = [now](const std::string &) -> PsnService::Answer<libchiaking::messages::ChatThread> {
		return libchiaking::messages::ChatThread{{FakePsnService::Message("a", "before", now - 900000),
			FakePsnService::Message("b", "first " + std::string(1500, 'w') + " last", now - 800000), FakePsnService::Message("c", "after", now - 700000)}, true};
	};
}

void MockBackend::lostReply()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const auto sent = std::make_shared<std::atomic_bool>(false);
	const auto send = psn->send;
	psn->send = [sent, send](const std::string &text) -> PsnService::Answer<libchiaking::messages::ChatMessage> {
		if(!sent->exchange(true))
			return FakePsnService::Refuse(FakePsnService::Reason::unavailable);
		return send(text);
	};
	psn->thread = [sent, now](const std::string &before) -> PsnService::Answer<libchiaking::messages::ChatThread> {
		if(!*sent)
			return libchiaking::messages::ChatThread{{FakePsnService::Message("a", "Before", now - 900000)}, false};
		const int end = before.empty() ? 1000 : std::stoi(before.substr(1));
		return libchiaking::messages::ChatThread{{FakePsnService::Message("n" + std::to_string(end - 1), "Later", now - (1000 - end) * 1000)}, false};
	};
}

// What PlayStation Network pushes: a game, party or message, where name@t2 writes in another conversation than t1
void MockBackend::alertArrives(const QString &kind, const QString &sender)
{
	if(kind == "message")
		psn->ArriveMessage(sender.section('@', 0, 0).toStdString(), "g1", sender.contains('@') ? sender.section('@', 1).toStdString() : "t1");
	else if(kind == "party")
		psn->ArriveParty(sender.toStdString(), "p1");
	else
		psn->ArriveInvitation(sender.toStdString(), "s1");
}

// Their names as long as they get, and more than are shown at once
void MockBackend::manyFriends()
{
	psn->friends = [] {
		std::vector<libchiaking::consoles::PsnFriend> all;
		for(int i = 1; i <= 100; i++)
			all.push_back(FakePsnService::Friend(std::to_string(i), "friend_with_a_long_name_" + std::to_string(i), i < 10, i < 5 ? "A Game Whose Name Goes On And On Until There Is No Room Left For It: The Definitive Edition" : ""));
		return all;
	};
}

// No online game yet, until it is found
void MockBackend::leaveSession()
{
	psn->session = [](const std::string &) { return std::optional<libchiaking::consoles::OwnGameSession>(); };
}

void MockBackend::enterSession(const QString &id)
{
	psn->session = [id = id.toStdString()](const std::string &) {
		return std::optional(libchiaking::consoles::OwnGameSession{.session_id = id, .name = "Squad", .players = 2, .max_players = 4, .open_to_anyone = true});
	};
}

void MockBackend::orderFriends(const QString &numbers)
{
	psn->friends = [numbers] {
		std::vector<libchiaking::consoles::PsnFriend> all;
		for(const QString &number : numbers.split(' '))
			all.push_back(FakePsnService::Friend(number.toStdString(), "friend_number_" + number.toStdString(), true));
		return all;
	};
	social.Friends()->load();
}

void MockBackend::manyConversations()
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	psn->conversations = [this, now]() -> PsnService::Answer<std::vector<libchiaking::messages::Conversation>> {
		std::vector<libchiaking::messages::Conversation> all;
		for(int i = 1; i <= 40; i++)
		{
			const std::string number = std::to_string(i);
			all.push_back({.group_id = "g" + number, .thread_id = "t" + number, .group = true, .name = "Conversation " + number,
				.updated = libchiaking::messages::MessageTime(std::chrono::milliseconds(now - i * 600000))});
		}
		if(message_arrived)
		{
			std::ranges::rotate(all, all.end() - 1);
			all.front().unread = true;
		}
		return all;
	};
}

void MockBackend::messageArrives()
{
	message_arrived = true;
	social.Messages()->refresh();
}

void MockBackend::TellOfAccounts()
{
	emit settings->psnRefreshTokenChanged();
	emit settings->psnAuthTokenChanged();
	emit settings->psnAuthTokenExpiryChanged();
	emit settings->psnAccountIdChanged();
	emit accountsChanged();
	emit accountInUseChanged();
	emit psnTokenChanged();
}

void MockBackend::addAccountsForTest()
{
	const SavedAccount second{.id = 22, .name = "second_player", .token = "second", .token_expiry = "2030-01-01", .refresh_token = "second"};
	const SavedAccount third{.id = 33, .name = "a_third_player_with_a_long_name", .token = "third", .token_expiry = "2030-01-01", .refresh_token = "third"};
	stored->AddAccount(second);
	stored->AddAccount(third);
	stored->ExpireAccount(third.id, third.refresh_token);
	TellOfAccounts();
}

void MockBackend::askForOtherAccount()
{
	hosts[3] = With(hosts[3], {{"otherAccount", true}});
	emit hostsChanged();
	emit otherAccountRequested(SavedAccounts::Base64Of(22), "second_player", "aabbccddee04", "PS5-448", "192.168.1.23", true, "");
}

QVariantList MockBackend::accounts() const
{
	QVariantList list;
	for(const SavedAccount &account : stored->Accounts().All())
	{
		const AccountKind kind = stored->Accounts().KindOf(account.id);
		list.append(QVariantMap{{"id", SavedAccounts::Base64Of(account.id)}, {"name", stored->Accounts().ShownName(account)}, {"hasOnlineId", !account.name.isEmpty()}, {"picture", stored->Accounts().Picture(account.id)},
			{"inUse", account.id == stored->Accounts().InUse()},
			{"state", kind == AccountKind::IdOnly ? "idOnly" : kind == AccountKind::Expired ? "expired" : "signedIn"}});
	}
	return list;
}

bool MockBackend::useAccount(const QString &id)
{
	const quint64 account = SavedAccounts::IdOf(id);
	calls << QStringLiteral("useAccount(%1)").arg(account) << "useAccount";
	if(!stored->UseAccount(account))
		return false;
	account_details.clear();
	emit accountDetailsChanged();
	TellOfAccounts();
	if(stored->Accounts().KindOf(account) == AccountKind::Expired)
		emit psnCredsExpired();
	return true;
}

bool MockBackend::addAccountById(const QString &id, const QString &name)
{
	calls << QStringLiteral("addAccountById(%1,%2)").arg(id, name) << "addAccountById";
	stored->AddAccountById(SavedAccounts::IdOf(id), name);
	TellOfAccounts();
	return true;
}

void MockBackend::nameAccount(const QString &id, const QString &name)
{
	calls << QStringLiteral("nameAccount(%1,%2)").arg(id, name) << "nameAccount";
	stored->NameAccount(SavedAccounts::IdOf(id), name);
	emit accountsChanged();
}

void MockBackend::expireForTest()
{
	stored->ExpireAccount(stored->Accounts().InUse(), stored->Accounts().Current().refresh_token);
	TellOfAccounts();
	emit psnCredsExpired();
}

// Somebody else signs in, or the one given, by the code or the browser, whichever is open
void MockBackend::signInAsForTest(int account, const QString &online_id)
{
	const quint64 id = account ? account : SavedAccounts::IdOf("c2FtcGxlISE=");
	SavedAccount signed_in = stored->Accounts().Find(id).value_or(SavedAccount{.id = id});
	signed_in.token = signed_in.refresh_token = "new";
	signed_in.token_expiry = "2030-01-01";
	if(!online_id.isEmpty())
		signed_in.name = online_id;
	stored->SignedIn(signed_in);
	TellOfAccounts();
	if(browser_sign_in.isCallable())
		browser_sign_in.call({"[I] Signed in", true, true, SavedAccounts::Base64Of(id)});
	else
		emit qr.signedIn(online_id, SavedAccounts::Base64Of(id));
}

void MockBackend::signOut(const QString &id)
{
	calls << "signOut" << QStringLiteral("signOut(%1)").arg(SavedAccounts::IdOf(id));
	// The screens for one account are looked at as they were
	if(!stored->Accounts().HasOthers())
		return;
	stored->RemoveAccount(id.isEmpty() ? stored->Accounts().InUse() : SavedAccounts::IdOf(id));
	TellOfAccounts();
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
	emit qr.signedIn("sample_player", "c2FtcGxlISE=");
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
	Socialise();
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
	// Only a PlayStation controller has a touchpad here
	const bool touchpad = vidpid.section(QLatin1Char(':'), 0, 0).toLower() == QLatin1String("0x054c");
	const ControllerInputs inputs = ParseControllerInputs(QStringLiteral("0,*,a:b0,b:b1,x:b2,y:b3,back:b4,guide:b5,start:b6,leftstick:b7,rightstick:b8,"
		"leftshoulder:b9,rightshoulder:b10,dpup:b11,dpdown:b12,dpleft:b13,dpright:b14,%1misc1:b16,paddle1:b17,"
		"leftx:a0,lefty:a1,rightx:a2,righty:a3,lefttrigger:a4,righttrigger:a5").arg(touchpad ? QStringLiteral("touchpad:b15,") : QString()));
	mapper.SetHasTouchpad(mapping_seat >= 0 || touchpad);
	controller_type = name;
	mapping_running = true;
	mapped_controller = vidpid;
	if(mapping_seat >= 0)
	{
		const QString saved = stored->GetPlayerButtons(mapping_seat);
		mapper.Load(vidpid, name, PlayerButtons::ForMapper(saved.isEmpty() ? PlayerButtons::Standard() : PlayerButtons::Read(saved)),
			PlayerButtons::ForMapper(PlayerButtons::Standard()), true, PlayerButtons::Controls(), mapping_seat + 1);
	}
	else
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
	social.Game()->SetGame(PsnGameInvite::Game{[](const PsnService::StopToken &) { return std::optional(std::vector<std::string>{"PPSA00001"}); }, {}});
	session->connected = connected;
	session->players = new MockPlayers(&calls, stream_profile["ps5"].toBool(), session);
	connect(session, &MockSession::PartyMutePressed, &voice.voice, &PartyVoiceChat::toggleMute);
	session->details = {QVariantMap{{"name", "round trip"}, {"value", "4.2 ms"}}, QVariantMap{{"name", "jitter"}, {"value", "0.8 ms"}}};
	if(!lifecycle.StreamsAgain())
		voice.voice.NewStream();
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
	social.Game()->SetGame({});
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
	mapping_seat = -1;
	mapping_running = false;
	emit controllerMappingInProgressChanged();
}
