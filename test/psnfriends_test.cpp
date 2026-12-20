// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "fakepsnservice.h"
#include "psninvite.h"

#include <QSignalSpy>
#include <QTest>

#include <atomic>

using Reason = FakePsnService::Reason;
using Session = libchiaking::consoles::OwnGameSession;
using Platform = libchiaking::consoles::GamePlatform;
using Target = libchiaking::consoles::InvitationTarget;
using Titles = std::vector<std::string>;

class PsnFriendsTest : public QObject
{
	Q_OBJECT

	private:
		QThreadPool pool;
		std::shared_ptr<PsnPause> pause;
		std::shared_ptr<FakePsnService> service;
		std::unique_ptr<PsnFriends> friends;
		std::unique_ptr<PsnGameInvite> game;

		void Use(std::shared_ptr<PsnService> next)
		{
			friends->SetService(next);
			game->SetService(next);
		}

		void Play(std::optional<Titles> titles = Titles{"PPSA00001"}, Platform platform = Platform::ps5)
		{
			game->SetGame(PsnGameInvite::Game{[titles](const PsnService::StopToken &) { return titles; }, libchiaking::consoles::HardwareId::parse("aabbccddee01"), platform});
		}

		void InSession(const std::string &id = "s1", bool open = false)
		{
			service->session = [id, open](const std::string &) {
				return std::optional(Session{.session_id = id, .name = "Squad", .players = 2, .max_players = 4, .open_to_anyone = open});
			};
		}

		void Open()
		{
			friends->loadFresh();
			game->start();
			QTRY_VERIFY(friends->IsLoaded() && game->Session() == "found");
		}

		void Invite()
		{
			game->invite();
			QTRY_VERIFY(!game->IsInviting());
		}

		QVariantMap First() const { return friends->Friends()[0].toMap(); }
		QStringList Sent() { return service->Calls().filter("invite"); }

	private slots:
		void init()
		{
			service = std::make_shared<FakePsnService>();
			service->friends = [] {
				return std::vector{FakePsnService::Friend("2", "friend_one", true, "Sample Game", "http://example.invalid/a.png"),
					FakePsnService::Friend("3", "friend_two", true), FakePsnService::Friend("4", "", false, "", "file:///etc/passwd")};
			};
			pause = std::make_shared<PsnPause>();
			friends = std::make_unique<PsnFriends>(&pool, pause);
			game = std::make_unique<PsnGameInvite>(friends.get(), &pool, pause, nullptr, PsnGameInvite::Pace{.look_ms = 30, .later_look_ms = 60000, .early_looks = 5});
			Use(service);
		}

		void cleanup()
		{
			game.reset();
			friends.reset();
			pool.waitForDone();
			service.reset();
		}

		void TitlesAreReadHoweverTheyAreSpelled()
		{
			QVERIFY(TitleIdOf("PPSA00001") == TitleIdOf("PPSA00001_00"));
			QVERIFY(TitleIdOf("CUSA12345_01"));
			QVERIFY(!TitleIdOf(""));
			QVERIFY(!TitleIdOf("NPXS4000x"));
		}

		void ListsFriendsWithWhatTheyPlay()
		{
			friends->loadPictures();
			QVERIFY(friends->IsLoading());
			friends->load();
			QTRY_VERIFY(friends->IsLoaded());
			QCOMPARE(friends->Friends().size(), 3);
			QCOMPARE(First()["name"].toString(), "friend_one");
			QCOMPARE(First()["playing"].toString(), "Sample Game");
			QVERIFY(First()["online"].toBool());
			QCOMPARE(friends->Pictures()["2"].toString(), "https://example.invalid/a.png");
			// Only pictures from the internet
			QVERIFY(!friends->Pictures().contains("4"));
			friends->loadPictures();
			friends->loadFresh();
			QCOMPARE(service->Count("friends"), 1);
		}

		void NamesCantTurnTheTextAroundThem()
		{
			service->friends = [] { return std::vector{FakePsnService::Friend("2", "a\u202Eb\nc", true, "Game\u2066 One")}; };
			friends->load();
			QTRY_VERIFY(friends->IsLoaded());
			QCOMPARE(First()["name"].toString(), "a b c");
			QCOMPARE(First()["playing"].toString(), "Game One");
		}

		// The list came, but not who they are
		void KeepsNamesAndPicturesThatWereKnown()
		{
			friends->load();
			QTRY_VERIFY(friends->IsLoaded());
			service->friends = [] { return std::vector{FakePsnService::Friend("2", ""), FakePsnService::Friend("5", "")}; };
			friends->load();
			QTRY_COMPARE(friends->Friends().size(), 2);
			QCOMPARE(First()["name"].toString(), "friend_one");
			QCOMPARE(First()["picture"].toString(), "https://example.invalid/a.png");
			QVERIFY(friends->Friends()[1].toMap()["name"].toString().isEmpty());
			// But not for another account
			const auto other = std::make_shared<FakePsnService>();
			other->friends = service->friends;
			Use(other);
			friends->load();
			QTRY_COMPARE(friends->Friends().size(), 2);
			QVERIFY(First()["name"].toString().isEmpty());
		}

		void InvitesTheChosenOnce()
		{
			InSession();
			Play();
			Open();
			QCOMPARE(service->Count("session PPSA00001_00 ps5"), 1);
			QCOMPARE(game->Players(), 2);
			QVERIFY(!game->CanInvite());
			game->invite();
			for(const char *key : {"2", "3", "4", "3", "99"})
				game->choose(key);
			QVERIFY(game->CanInvite());
			service->Hold("invite");
			game->invite();
			game->invite();
			QVERIFY(game->IsInviting());
			// Closing the menu doesn't take back what was sent, and who is chosen now is for the next time
			game->choose("3");
			game->stop();
			service->LetGo();
			QTRY_COMPARE(game->Invited(), 2);
			QCOMPARE(Sent(), QStringList("invite s1 2 4"));
			QCOMPARE(game->Chosen(), QStringList("3"));
		}

		void AFailedInvitationKeepsTheChoice()
		{
			InSession();
			service->invite = []() -> PsnService::Answer<void> { return FakePsnService::Refuse(Reason::rejected); };
			Play();
			Open();
			game->choose("2");
			Invite();
			QCOMPARE(game->Failure(), "refused");
			QCOMPARE(game->Chosen(), QStringList("2"));
			QVERIFY(game->CanInvite());
		}

		void AnInvitationWithoutAnAnswerIsntSentAgainByItself()
		{
			InSession();
			service->invite = []() -> PsnService::Answer<void> { return FakePsnService::Refuse(Reason::unavailable); };
			Play();
			Open();
			game->choose("2");
			Invite();
			QCOMPARE(game->Failure(), "maybe");
			QCOMPARE(game->MaybeInvited(), 1);
			QVERIFY(!game->CanInvite());
			Invite();
			QCOMPARE(Sent().size(), 1);
			// Choosing them again is the way to do that
			game->choose("2");
			QVERIFY(game->Failure().isEmpty() && game->CanInvite());
		}

		void ManyGoInGroupsAndOnlyTheRestAgain()
		{
			service->friends = [] {
				std::vector<libchiaking::consoles::PsnFriend> all;
				for(int i = 1; i <= 40; i++)
					all.push_back(FakePsnService::Friend(std::to_string(i), "f" + std::to_string(i)));
				return all;
			};
			std::atomic_int group = 0;
			service->invite = [&group]() -> PsnService::Answer<void> {
				if(++group == 2)
					return FakePsnService::Refuse(Reason::rate_limited);
				return {};
			};
			InSession();
			Play();
			Open();
			for(int i = 1; i <= 40; i++)
				game->choose(QString::number(i));
			Invite();
			QCOMPARE(game->Invited(), 16);
			QCOMPARE(game->Failure(), "slowDown");
			QCOMPARE(game->Chosen().size(), 24);
			QVERIFY(pause->IsOn());
			Invite();
			QCOMPARE(game->Invited(), 24);
			QVERIFY(game->Chosen().isEmpty() && game->Failure().isEmpty());
			QVERIFY(!pause->IsOn());
			QStringList everyone;
			for(const QString &call : Sent())
				everyone += call.split(' ').mid(2);
			// The second group twice, as it was refused the first time
			QCOMPARE(everyone.size(), 40 + 16);
			QCOMPARE(QSet<QString>(everyone.begin(), everyone.end()).size(), 40);
			QCOMPARE(everyone.count("1"), 1);
		}

		void NobodyIsInvitedToTheSessionBefore()
		{
			InSession();
			Play();
			Open();
			game->choose("2");
			InSession("s9", true);
			Invite();
			QCOMPARE(game->Failure(), "moved");
			QVERIFY(Sent().isEmpty());
			QCOMPARE(game->Chosen(), QStringList("2"));
			QVERIFY(game->CanShare());
			Invite();
			QCOMPARE(Sent(), QStringList("invite s9 2"));
			// And when it ended, the next one is looked for
			game->choose("2");
			service->session = [](const std::string &) { return std::optional<Session>(); };
			Invite();
			QCOMPARE(game->Failure(), "gone");
			QCOMPARE(game->Session(), "none");
			QVERIFY(!game->CanInvite());
			InSession("s10");
			QTRY_COMPARE(game->Session(), "found");
			QCOMPARE(game->Chosen(), QStringList("2"));
			QCOMPARE(Sent().size(), 1);
		}

		void WhoIsNoFriendAnyMoreIsntInvited()
		{
			InSession();
			Play();
			Open();
			game->choose("2");
			game->choose("3");
			service->friends = [] { return std::vector{FakePsnService::Friend("3", "friend_two")}; };
			friends->load();
			QTRY_COMPARE(game->Chosen(), QStringList("3"));
		}

		// Without a stream, and apart from the game
		void InvitesToAParty()
		{
			PsnInvite party(friends.get(), &pool, pause);
			party.SetService(service);
			friends->load();
			QTRY_VERIFY(friends->IsLoaded());
			party.choose("2");
			QVERIFY(!party.CanInvite());
			party.SetTarget(Target{.kind = Target::Kind::party, .session_id = "p1"});
			party.choose("2");
			party.SetTarget(Target{.kind = Target::Kind::party, .session_id = "p1"});
			QVERIFY(party.CanInvite());
			QVERIFY(game->Chosen().isEmpty());
			party.invite();
			QTRY_COMPARE(party.Invited(), 1);
			QCOMPARE(game->Invited(), 0);
			QCOMPARE(Sent(), QStringList("invite party p1 2"));
			QCOMPARE(service->Count("session"), 0);
			party.choose("3");
			party.SetTarget(Target{.kind = Target::Kind::party, .session_id = "p2"});
			QVERIFY(party.Chosen().isEmpty());
			party.SetTarget({});
			QVERIFY(!party.IsReady());
		}

		void LooksAgainUntilTheGameIsOnline()
		{
			std::atomic_int asked = 0;
			service->session = [&asked](const std::string &title) {
				return ++asked < 4 || title != "PPSA00002_00" ? std::optional<Session>() : std::optional(Session{.session_id = "s2"});
			};
			// What runs may be either of two games, which are asked for in turn
			Play(Titles{"PPSA00001", "PPSA00002_00", "PPSA00002", "nonsense"});
			game->start();
			QCOMPARE(game->Session(), "finding");
			QTRY_COMPARE(game->Session(), "none");
			QTRY_COMPARE(game->Session(), "found");
			const QStringList turns{"session PPSA00001_00 ps5", "session PPSA00002_00 ps5"};
			QCOMPARE(service->Calls().filter("session"), turns + turns);
			QCOMPARE(service->Count("played"), 0);
			QTest::qWait(80);
			QCOMPARE(service->Count("session"), 4);
		}

		// Over the internet a console doesn't say what it runs
		void LooksForWhatWasPlayedLast()
		{
			service->played = [] { return Titles{"PPSA00001_00", "PPSA00002_00", "PPSA00003_00", "PPSA00004_00"}; };
			Play(std::nullopt);
			game->start();
			QTRY_VERIFY(service->Count("session") >= 4);
			game->stop();
			QCOMPARE(service->Count("played"), 1);
			QCOMPARE(service->Calls().filter("session").first(4), QStringList({"session PPSA00001_00 ps5", "session PPSA00002_00 ps5",
				"session PPSA00003_00 ps5", "session PPSA00001_00 ps5"}));
			QCOMPARE(service->Count("session PPSA00004_00"), 0);
			// Nothing runs, as the console says
			pool.waitForDone();
			Play(Titles());
			game->start();
			const int looks = service->Count("session");
			QTRY_COMPARE(game->Session(), "none");
			QTest::qWait(60);
			QCOMPARE(service->Count("session"), looks);
		}

		void LooksLessOftenAfterAWhileAndNotWhenClosed()
		{
			Play();
			game->start();
			QTRY_COMPARE(service->Count("session"), 6);
			QTest::qWait(150);
			QCOMPARE(service->Count("session"), 6);
			game->stop();
			game->start();
			QTRY_VERIFY(service->Count("session") > 6);
			game->stop();
			pool.waitForDone();
			const int looks = service->Count("session");
			QTest::qWait(100);
			QCOMPARE(service->Count("session"), looks);
		}

		void ClosingDropsALook()
		{
			InSession();
			Play();
			service->IgnoreStops();
			service->Hold("session");
			game->start();
			QTRY_COMPARE(service->Count("session"), 1);
			game->stop();
			service->LetGo();
			pool.waitForDone();
			QCoreApplication::processEvents();
			QVERIFY(game->Session() != "found");
		}

		void ALostConnectionIsToldUntilItIsBack()
		{
			service->session = [](const std::string &) -> PsnService::Answer<std::optional<Session>> { return FakePsnService::Refuse(Reason::unavailable); };
			Play();
			QStringList seen;
			connect(game.get(), &PsnInvite::inviteChanged, this, [&] {
				if(seen.isEmpty() || seen.last() != game->Session())
					seen << game->Session();
			});
			game->start();
			QTRY_VERIFY(service->Count("session") >= 3);
			QCOMPARE(seen, QStringList({"none", "finding", "failed"}).mid(seen.first() == "none" ? 0 : 1));
			InSession();
			QTRY_COMPARE(game->Session(), "found");
		}

		// Whichever of them was asked to slow down, nothing goes out by itself
		void APauseIsForAll()
		{
			pause->SlowDown(pause->Now());
			friends->loadPictures();
			QVERIFY(!friends->IsLoading());
			InSession();
			Play();
			game->start();
			// Opening it asked, and that worked, so there is no pause any more
			QTRY_COMPARE(game->Session(), "found");
			QVERIFY(!pause->IsOn());
			game->stop();
			service->session = [](const std::string &) -> PsnService::Answer<std::optional<Session>> { return FakePsnService::Refuse(Reason::rate_limited); };
			game->start();
			QTRY_COMPARE(game->Session(), "failed");
			QVERIFY(pause->IsOn());
			const int looks = service->Count("session");
			QTest::qWait(100);
			QCOMPARE(service->Count("session"), looks);
			// The person can
			game->lookAgain();
			QTRY_COMPARE(service->Count("session"), looks + 1);
		}

		// As messages were, when the next look was already planned
		void APauseHoldsUpAPlannedLook()
		{
			connect(game.get(), &PsnInvite::inviteChanged, this, [this] {
				if(service->Count("session") == 1 && game->Session() == "none")
					pause->SlowDown(pause->Now());
			});
			Play();
			game->start();
			QTRY_VERIFY(pause->IsOn());
			QTest::qWait(150);
			QCOMPARE(service->Count("session"), 1);
		}

		void MakesALinkOnlyWhereAnyoneMayJoin()
		{
			service->link = [] { return libchiaking::consoles::SessionLink{"https://example.invalid/join", "https://example.invalid/code.png"}; };
			InSession();
			Play();
			Open();
			game->share();
			QVERIFY(!game->IsSharing());
			game->stop();
			InSession("s1", true);
			Open();
			game->share();
			game->share();
			QTRY_COMPARE(game->Link(), "https://example.invalid/join");
			QCOMPARE(game->LinkPicture(), "https://example.invalid/code.png");
			QCOMPARE(service->Count("share"), 1);
			// Another session by now: its link has to be asked for
			InSession("s2", true);
			game->share();
			QTRY_COMPARE(game->ShareFailure(), "moved");
			QVERIFY(game->Link().isEmpty() && game->LinkPicture().isEmpty());
			QCOMPARE(service->Count("share"), 1);
			service->link = [] { return libchiaking::consoles::SessionLink{"http://example.invalid/join", "file:///x"}; };
			game->share();
			QTRY_COMPARE(game->ShareFailure(), "unavailable");
			QVERIFY(game->Link().isEmpty());
			QCOMPARE(service->Count("share s2"), 1);
		}

		void TheEndOfTheStreamAndSigningOutForgetIt_data()
		{
			QTest::addColumn<bool>("signs_out");
			QTest::newRow("stream ends") << false;
			QTest::newRow("signs out") << true;
		}
		void TheEndOfTheStreamAndSigningOutForgetIt()
		{
			QFETCH(bool, signs_out);
			InSession("s1", true);
			Play(Titles{"PPSA00001"}, Platform::ps4);
			Open();
			QCOMPARE(service->Count("session PPSA00001_00 ps4"), 1);
			game->choose("2");
			service->IgnoreStops();
			for(const char *call : {"invite", "share", "friends"})
				service->Hold(call);
			game->invite();
			game->share();
			friends->load();
			QTRY_COMPARE(service->Count("invite"), 1);
			QTRY_COMPARE(service->Count("share"), 1);
			QTRY_COMPARE(service->Count("friends"), 2);
			if(signs_out)
				Use(nullptr);
			else
				game->SetGame({});
			const int looks = service->Count("session");
			service->LetGo();
			pool.waitForDone();
			QCoreApplication::processEvents();
			QVERIFY(game->Chosen().isEmpty() && game->Link().isEmpty() && game->Invited() == 0);
			QVERIFY(game->Session() != "found" && !game->CanInvite() && !game->CanShare());
			QCOMPARE(friends->Friends().isEmpty(), signs_out);
			QCOMPARE(friends->Pictures().isEmpty(), signs_out);
			game->start();
			QTest::qWait(60);
			QCOMPARE(service->Count("session"), looks);
		}

		void AnotherGameOrAccountWhileItIsOpenIsLookedFor()
		{
			InSession();
			Play();
			Open();
			game->choose("2");
			InSession("s2");
			Play(Titles{"PPSA00002"});
			QVERIFY(game->Chosen().isEmpty());
			QTRY_COMPARE(game->Session(), "found");
			QCOMPARE(service->Count("session PPSA00002_00"), 1);
			const auto other = std::make_shared<FakePsnService>();
			Use(other);
			QTRY_VERIFY(other->Count("session PPSA00002_00") >= 1);
			QVERIFY(!game->IsReady());
		}

		void AFailedListCanBeAskedForAgain()
		{
			service->friends = []() -> PsnService::Answer<std::vector<libchiaking::consoles::PsnFriend>> { return FakePsnService::Refuse(Reason::sign_in_expired); };
			friends->load();
			QTRY_COMPARE(friends->Failure(), "signIn");
			QVERIFY(!friends->IsLoaded());
			service->friends = [] { return std::vector<libchiaking::consoles::PsnFriend>(); };
			friends->RenewService(service);
			QTRY_VERIFY(friends->IsLoaded());
			QVERIFY(friends->Failure().isEmpty());
		}

		// After a time-out only those of that group may have been invited; the rest were never asked
		void WhoWasNeverAskedStaysChosen()
		{
			service->friends = [] {
				std::vector<libchiaking::consoles::PsnFriend> all;
				for(int i = 1; i <= 40; i++)
					all.push_back(FakePsnService::Friend(std::to_string(i), "friend" + std::to_string(i)));
				return all;
			};
			InSession();
			Play();
			Open();
			for(int i = 1; i <= 40; i++)
				game->choose(QString::number(i));
			service->invite = []() -> PsnService::Answer<void> { return FakePsnService::Refuse(Reason::unavailable); };
			Invite();
			QCOMPARE(game->Failure(), "maybe");
			const int asked = static_cast<int>(Sent()[0].split(' ').size()) - 2;
			QVERIFY(asked < 40);
			QCOMPARE(game->MaybeInvited(), asked);
			QCOMPARE(game->Chosen().size(), 40 - asked);
		}

		void ASessionThatWasClosedGetsNoLink()
		{
			InSession("s1", true);
			Play();
			Open();
			QVERIFY(game->CanShare());
			InSession("s1", false);
			game->share();
			QTRY_VERIFY(!game->CanShare());
			QCOMPARE(service->Count("share"), 0);
			QVERIFY(game->Link().isEmpty());
		}

		// What was said about a session that is over doesn't stay beside the next
		void TheNextSessionStartsClean()
		{
			InSession();
			Play();
			Open();
			game->choose("2");
			service->session = [](const std::string &) { return std::optional<Session>(); };
			Invite();
			QCOMPARE(game->Failure(), "gone");
			InSession("s2", true);
			QTRY_COMPARE(game->Session(), "found");
			QVERIFY(game->Failure().isEmpty());
			// Seen to have moved by the link, and then used for inviting
			InSession("s3", true);
			game->share();
			QTRY_COMPARE(game->ShareFailure(), "moved");
			Invite();
			QCOMPARE(Sent().size(), 1);
			QVERIFY(game->ShareFailure().isEmpty());
			// And the other way round
			InSession("s4", true);
			game->choose("3");
			Invite();
			QCOMPARE(game->Failure(), "moved");
			game->share();
			QTRY_VERIFY(!game->Link().isEmpty());
			QVERIFY(game->Failure().isEmpty());
		}

		void AnAnswerFromBeforeThePauseDoesntEndIt()
		{
			service->Hold("friends");
			Play();
			friends->load();
			QTRY_COMPARE(service->Count("friends"), 1);
			service->session = [](const std::string &) -> PsnService::Answer<std::optional<Session>> { return FakePsnService::Refuse(Reason::rate_limited); };
			QTest::qWait(5);
			game->start();
			QTRY_VERIFY(pause->IsOn());
			service->LetGo();
			QTRY_VERIFY(friends->IsLoaded());
			QVERIFY(pause->IsOn());
			// One that was asked since does, and the session is looked for again
			InSession();
			QTest::qWait(5);
			friends->load();
			QTRY_VERIFY(!pause->IsOn());
			QTRY_COMPARE(game->Session(), "found");
		}

		void APauseDoesntGrowWhileItIsOn()
		{
			PsnPause short_pause(1000, 100000);
			for(int i = 0; i < 5; i++)
				short_pause.SlowDown(short_pause.Now());
			QVERIFY(short_pause.Left() <= 1000);
		}

		void APartyBelongsToItsAccount()
		{
			PsnInvite party(friends.get(), &pool, pause);
			party.SetService(service);
			party.SetTarget(Target{.kind = Target::Kind::party, .session_id = "p1"});
			QVERIFY(party.IsReady());
			const auto other = std::make_shared<FakePsnService>();
			friends->SetService(other);
			party.SetService(other);
			QVERIFY(!party.IsReady());
		}

		void APictureThatWasRemovedIsGone()
		{
			friends->load();
			QTRY_VERIFY(friends->IsLoaded());
			service->friends = [] { return std::vector{FakePsnService::Friend("2", "", true)}; };
			friends->load();
			QTRY_COMPARE(friends->Friends().size(), 1);
			// Nothing came but the id
			QVERIFY(!First()["picture"].toString().isEmpty());
			service->friends = [] { return std::vector{FakePsnService::Friend("2", "friend_one")}; };
			friends->load();
			QTRY_VERIFY(First()["picture"].toString().isEmpty());
			QVERIFY(friends->Pictures().isEmpty());
		}

		void AnExpiredSignInIsLookedWithAgainOnlyOnceRenewed()
		{
			service->session = [](const std::string &) -> PsnService::Answer<std::optional<Session>> { return FakePsnService::Refuse(Reason::sign_in_expired); };
			Play();
			game->start();
			QTRY_COMPARE(game->Session(), "failed");
			const int looks = service->Count("session");
			QTest::qWait(150);
			QCOMPARE(service->Count("session"), looks);
			InSession();
			game->RenewService(service);
			QTRY_COMPARE(game->Session(), "found");
		}

		// Nobody sees a minimized window, so nothing is looked for then
		void RestsAndGoesOn()
		{
			service->session = [](const std::string &) { return std::optional<Session>(); };
			Play();
			game->start();
			QTRY_VERIFY(service->Count("session") >= 2);
			game->rest(true);
			pool.waitForDone();
			int looks = service->Count("session");
			// Nor by asking, or by what inviting finds
			game->lookAgain();
			QTest::qWait(150);
			QCOMPARE(service->Count("session"), looks);
			InSession("s1", true);
			game->rest(false);
			QTRY_COMPARE(game->Session(), "found");
			// What was found stays, with its link
			game->share();
			QTRY_VERIFY(!game->Link().isEmpty());
			looks = service->Count("session");
			game->rest(true);
			game->rest(false);
			QTest::qWait(100);
			QCOMPARE(service->Count("session"), looks);
			QVERIFY(!game->Link().isEmpty());
			// Closed while it rests, it doesn't begin again by itself
			service->session = [](const std::string &) { return std::optional<Session>(); };
			game->stop();
			game->start();
			game->rest(true);
			game->stop();
			game->rest(false);
			pool.waitForDone();
			looks = service->Count("session");
			QTest::qWait(150);
			QCOMPARE(service->Count("session"), looks);
		}

		void SaysWhyTheSessionCantBeFound()
		{
			for(const auto &[reason, name] : {std::pair{Reason::sign_in_expired, "signIn"}, {Reason::rejected, "refused"}})
			{
				service->session = [reason](const std::string &) -> PsnService::Answer<std::optional<Session>> { return FakePsnService::Refuse(reason); };
				Play();
				game->start();
				QTRY_COMPARE(game->SessionFailure(), name);
				const int looks = service->Count("session");
				QTest::qWait(100);
				QCOMPARE(service->Count("session"), looks);
				game->stop();
			}
			Play();
			game->start();
			QTRY_COMPARE(game->SessionFailure(), "refused");
			InSession();
			game->lookAgain();
			QTRY_COMPARE(game->Session(), "found");
			QVERIFY(game->SessionFailure().isEmpty());
		}

		// A refusal that comes late, after something asked for since was answered
		void AnOlderRefusalStartsNoPause()
		{
			PsnPause one(1000, 100000);
			one.Worked(50);
			one.SlowDown(40);
			QVERIFY(!one.IsOn());
			one.SlowDown(60);
			QVERIFY(one.IsOn());

			service->Hold("friends");
			service->friends = []() -> PsnService::Answer<std::vector<libchiaking::consoles::PsnFriend>> { return FakePsnService::Refuse(Reason::rate_limited); };
			friends->load();
			QTRY_COMPARE(service->Count("friends"), 1);
			QTest::qWait(5);
			InSession();
			Play();
			game->start();
			QTRY_COMPARE(game->Session(), "found");
			service->LetGo();
			QTRY_COMPARE(friends->Failure(), "slowDown");
			QVERIFY(!pause->IsOn());
		}

		// What the old sign-in still answers is for nobody
		void ARenewedSignInAsksAgain()
		{
			service->IgnoreStops();
			service->Hold("friends");
			service->Hold("session");
			InSession("old");
			Play();
			friends->load();
			game->start();
			QTRY_VERIFY(service->Count("friends") == 1 && service->Count("session") == 1);
			const auto renewed = std::make_shared<FakePsnService>();
			renewed->friends = [] { return std::vector{FakePsnService::Friend("9", "friend_nine")}; };
			renewed->session = [](const std::string &) { return std::optional(Session{.session_id = "new"}); };
			friends->RenewService(renewed);
			game->RenewService(renewed);
			QTRY_VERIFY(friends->IsLoaded() && game->Session() == "found");
			service->LetGo();
			pool.waitForDone();
			QTest::qWait(30);
			QCOMPARE(First()["name"].toString(), "friend_nine");
			game->choose("9");
			game->invite();
			QTRY_VERIFY(!game->IsInviting());
			QCOMPARE(renewed->Calls().filter("invite"), QStringList("invite new 9"));
		}
};

QTEST_GUILESS_MAIN(PsnFriendsTest)

#include "psnfriends_test.moc"
