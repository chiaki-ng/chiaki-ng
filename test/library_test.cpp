// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "consolelist.h"
#include "consolewait.h"
#include "invitationlist.h"
#include "launchrequest.h"
#include "linkserver.h"
#include "settings.h"

#include <QFile>
#include <QFileOpenEvent>
#include <QJSEngine>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

namespace
{
	HostMAC Mac(uint8_t last)
	{
		const uint8_t bytes[6] = {0xaa, 0xbb, 0xcc, 0xdd, 0xee, last};
		return HostMAC(bytes);
	}

	RegisteredHost Registered(uint8_t last, const QString &name, bool ps5 = true, const QString &uid = {}, const QString &address = {})
	{
		return RegisteredHost(ps5 ? CHIAKI_TARGET_PS5_1 : CHIAKI_TARGET_PS4_10, Mac(last), name, QByteArray(16, 'a'), QByteArray(16, 'b'), 2, 0, uid, address);
	}

	NearbyConsole Nearby(uint8_t last, const QString &name, bool ps5 = true)
	{
		return {Mac(last), name, QStringLiteral("10.0.0.%1").arg(last), ps5, false};
	}

	// Each card as its id's end, place and PSN id, such as "01:nearby:uid1"
	QString Shown(const QList<LibraryConsole> &consoles)
	{
		QStringList shown;
		for(const auto &console : consoles)
		{
			static const QStringList places = {"nearby", "address", "internet", "away"};
			shown.append(console.id.section("ccddee", -1) + ":" + places[int(console.place)] + (console.psn_host ? ":" + console.psn_host->GetDuid() : QString()));
		}
		return shown.join(' ');
	}

	struct Invitation
	{
		std::vector<std::string> notification_ids;
	};
}

class LibraryTest : public QObject
{
	Q_OBJECT

	QTemporaryDir folder;
	QJSEngine engine;

	QString Run(const QString &call)
	{
		const QJSValue result = engine.evaluate(call);
		return result.isError() ? "error: " + result.toString() : result.toString();
	}

	private slots:
		void initTestCase()
		{
			QVERIFY(folder.isValid());
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
			QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, folder.path());
			QFile file(TROPHY_ARRANGEMENT);
			QVERIFY(file.open(QIODevice::ReadOnly));
			QString source = QString::fromUtf8(file.readAll());
			source.remove(".pragma library");
			const QJSValue loaded = engine.evaluate(source);
			QVERIFY2(!loaded.isError(), qPrintable(loaded.toString()));
		}

		void EveryConsoleIsShownOnce()
		{
			const QList<RegisteredHost> registered = {Registered(1, "Nearby"), Registered(2, "By address"), Registered(3, "On PSN", true, "uid3"), Registered(4, "Away")};
			const QList<ManualHost> manual = {ManualHost(0, "far.local", true, Mac(2)), ManualHost(1, "10.0.0.9", false, HostMAC())};
			const QList<PsnHost> psn = {PsnHost("uid3", "Renamed on the console", true)};
			QCOMPARE(Shown(ListConsoles({Nearby(1, "Nearby"), Nearby(1, "Nearby")}, manual, registered, psn)),
				QString("01:nearby 02:address address:10.0.0.9:address 03:internet:uid3 04:away"));
			// One just told to wake is expected back on this network
			QCOMPARE(Shown(ListConsoles({}, {}, {registered[2]}, psn, {Mac(3).ToString()})), QString("03:away:uid3"));
		}

		void AddressesOfAConsoleJoinItsCard()
		{
			const QList<RegisteredHost> registered = {Registered(1, "PS5")};
			// Another address than it is found at, a second one, and its own address without the console
			const QList<ManualHost> manual = {ManualHost(0, "10.0.0.1", false, HostMAC()), ManualHost(1, "ps5.vpn", true, Mac(1)), ManualHost(2, "ps5.local", true, Mac(1))};
			for(const auto &nearby : {QList<NearbyConsole>{Nearby(1, "PS5")}, QList<NearbyConsole>{}})
			{
				const auto consoles = ListConsoles(nearby, manual, registered, {});
				QCOMPARE(consoles.first().id, Mac(1).ToString());
				QCOMPARE(consoles.first().manual.size(), nearby.isEmpty() ? 2 : 3);
				QCOMPARE(consoles.size(), nearby.isEmpty() ? 2 : 1);
			}
			// The address of one that is hidden still has its card
			auto hidden = Nearby(5, "Old");
			hidden.hidden = true;
			QCOMPARE(Shown(ListConsoles({hidden}, {ManualHost(0, "10.0.0.5", false, HostMAC())}, {}, {})), QString("05:nearby address:10.0.0.5:address"));
		}

		void ConsolesOfTheSameNameStayApart()
		{
			const auto one = Registered(1, "PS5"), two = Registered(2, "PS5"), known = Registered(3, "PS5", true, "uid3");
			const PsnHost first("uid1", "PS5", true), second("uid2", "PS5", true), third("uid3", "PS5", true);
			// With two of a name on either side, nothing says which is which
			QVERIFY(PairConsoles({one, two}, {first}).isEmpty());
			QVERIFY(PairConsoles({one}, {first, second}).isEmpty());
			// One that can't be played may still be the one meant
			QVERIFY(PairConsoles({one}, {first, PsnHost("uid2", "PS5", true, false)}).isEmpty());
			const auto pairs = PairConsoles({one, known}, {third, first});
			QCOMPARE(PsnHostOf(Mac(1), pairs)->GetDuid(), QString("uid1"));
			QCOMPARE(PsnHostOf(Mac(3), pairs)->GetDuid(), QString("uid3"));
			QVERIFY(PairConsoles({Registered(1, "PS5", false)}, {first}).isEmpty());
			QVERIFY(!PsnHostOf(Mac(3), PairConsoles({known}, {PsnHost("uid3", "PS5", true, false)})));
			// Neither can one that isn't registered take what belongs to another
			QCOMPARE(Shown(ListConsoles({Nearby(4, "PS5")}, {}, {known}, {third})), QString("04:nearby 03:internet:uid3"));
			QCOMPARE(Shown(ListConsoles({Nearby(4, "PS5")}, {}, {known}, {third, first})), QString("04:nearby:uid1 03:internet:uid3"));
			QCOMPARE(Shown(ListConsoles({Nearby(4, "PS5"), Nearby(5, "PS5")}, {}, {}, {first})), QString("04:nearby 05:nearby"));
		}

		void TheMainPS4IsShownOnce()
		{
			const PsnHost main("main", "Main PS4 Console", false);
			const auto one = Registered(1, "Den", false), two = Registered(2, "Attic", false), ps5 = Registered(3, "PS5");
			QCOMPARE(Shown(ListConsoles({}, {}, {one, ps5}, {main})), QString("01:internet:main 03:away"));
			QCOMPARE(Shown(ListConsoles({Nearby(1, "Den", false)}, {}, {one}, {main})), QString("01:nearby:main"));
			// Either could be it, so it has a card of its own while one isn't here
			QCOMPARE(Shown(ListConsoles({Nearby(1, "Den", false)}, {}, {one, two}, {main})), QString("01:nearby psn:main:internet:main 02:away"));
			QCOMPARE(Shown(ListConsoles({Nearby(1, "Den", false), Nearby(2, "Attic", false)}, {}, {one, two}, {main})), QString("01:nearby 02:nearby"));
			// Known to be it
			QCOMPARE(Shown(ListConsoles({}, {}, {one, Registered(2, "Attic", false, "main")}, {main})), QString("02:internet:main 01:away"));
			QCOMPARE(Shown(ListConsoles({}, {}, {ps5}, {main})), QString("03:away"));
		}

		void AWaitTriesAgainAndEnds()
		{
			for(const char *route : {"", "remote", "local"})
			{
				ConsoleWait wait(nullptr, 20, 200);
				QSignalSpy tries(&wait, &ConsoleWait::tryInternet), over(&wait, &ConsoleWait::gaveUp);
				wait.Start({Mac(1), route, {}});
				QCOMPARE(wait.WantsNearby(), QString(route) != "remote");
				QVERIFY(over.wait(5000));
				QVERIFY(!wait.IsWaiting());
				QVERIFY(QString(route) == "local" ? tries.isEmpty() : tries.size() > 1);
				const auto tried = tries.size();
				QTest::qWait(60);
				QCOMPARE(tries.size(), tried);
				QCOMPARE(over.size(), 1);
			}
			ConsoleWait wait(nullptr, 20, 200);
			QSignalSpy tries(&wait, &ConsoleWait::tryInternet), over(&wait, &ConsoleWait::gaveUp);
			wait.Start({Mac(1), {}, {}});
			// The command line goes before what was set
			wait.Start({Mac(2), "remote", {}});
			QCOMPARE(wait.GetRequest().mac, Mac(2));
			// Renewing the sign-in: no second try, and its failure ends the wait
			wait.Hold();
			QTest::qWait(60);
			QCOMPARE(tries.size(), 0);
			wait.GiveUp();
			wait.GiveUp();
			QCOMPARE(over.size(), 1);
			wait.Start({Mac(1), {}, {}});
			wait.Stop();
			QTest::qWait(250);
			QCOMPARE(over.size(), 1);
		}

		void AConsoleAskedForGoesBeforeTheOneSet()
		{
			ConsoleWait wait;
			wait.StartSet(HostMAC());
			QVERIFY(!wait.IsWaiting());
			// The app waits for the one that is set until the command line names another
			wait.StartSet(Mac(1));
			QCOMPARE(wait.GetRequest().mac, Mac(1));
			wait.Start({Mac(2), "local", {WindowType::Zoom, "1234"}});
			QCOMPARE(wait.GetRequest().mac, Mac(2));
			// Whichever comes first
			wait.StartSet(Mac(1));
			QCOMPARE(wait.GetRequest().mac, Mac(2));
			QCOMPARE(wait.GetRequest().route, QString("local"));
			QCOMPARE(wait.GetRequest().options.passcode, QString("1234"));
		}

		void AGuessedIdIsNeverKept()
		{
			Settings settings("psnid");
			const auto with_key = [](uint8_t last, bool ps5, char key) {
				return RegisteredHost(ps5 ? CHIAKI_TARGET_PS5_1 : CHIAKI_TARGET_PS4_10, Mac(last), "Den", QByteArray(16, key), QByteArray(16, 'b'), 2, 0, {}, {});
			};
			settings.AddRegisteredHost(with_key(1, true, 'p'));
			settings.AddRegisteredHost(with_key(2, false, 'q'));
			settings.AddRegisteredHost(with_key(3, true, 'r'));
			// A lone PS4 is taken to be the main one to play it, and nothing more
			const PsnHost main("main", "Main PS4 Console", false);
			QVERIFY(PsnHostOf(Mac(2), PairConsoles(settings.GetRegisteredHosts(), {main})).has_value());
			KeepPsnId(&settings, QByteArray(16, 'q'), false, "main");
			QCOMPARE(settings.GetRegisteredHost(Mac(2)).GetDeviceUid(), QString());
			KeepPsnId(&settings, QByteArray(16, 'p'), true, "uid1");
			QCOMPARE(settings.GetRegisteredHost(Mac(1)).GetDeviceUid(), QString("uid1"));
			QCOMPARE(settings.GetRegisteredHost(Mac(3)).GetDeviceUid(), QString());
			// What is known stays
			KeepPsnId(&settings, QByteArray(16, 'p'), true, "other");
			QCOMPARE(settings.GetRegisteredHost(Mac(1)).GetDeviceUid(), QString("uid1"));
		}

		void ConsolesToldToWakeGoByHardwareId()
		{
			WakingConsoles waking(nullptr, 50);
			QSignalSpy changed(&waking, &WakingConsoles::changed);
			waking.Add(Mac(1));
			QCOMPARE(changed.size(), 1);
			waking.Add(HostMAC());
			QCOMPARE(waking.Ids(), QSet<QString>{Mac(1).ToString()});
			// Another of the same name is not affected
			const QList<RegisteredHost> registered = {Registered(1, "PS5", true, "uid1"), Registered(2, "PS5", true, "uid2")};
			QCOMPARE(Shown(ListConsoles({}, {}, registered, {PsnHost("uid1", "PS5", true), PsnHost("uid2", "PS5", true)}, waking.Ids())), QString("02:internet:uid2 01:away:uid1"));
			// Told again meanwhile, it is expected until the second time is over
			QList<qsizetype> expected;
			connect(&waking, &WakingConsoles::changed, this, [&] { expected.append(waking.Ids().size()); });
			waking.Add(Mac(1));
			QTRY_COMPARE(expected, (QList<qsizetype>{1, 1, 0}));
		}

		void DismissedInvitationsStayAway()
		{
			const std::vector<Invitation> listed = {{{"1"}}, {{"2", "3"}}, {{"4"}}, {{}}};
			QVERIFY((KeptInvitations(listed, {"1", "2"}) == std::vector<std::size_t>{1, 2, 3}));
			QVERIFY((KeptInvitations(listed, {"1", "2", "3", "4"}) == std::vector<std::size_t>{3}));
		}

		void TheCommandLineNamesOneConsole()
		{
			const QList<RegisteredHost> registered = {Registered(1, "Den"), Registered(2, "Den", false), Registered(3, "Attic")};
			QString problem;
			QCOMPARE(ConsoleToLaunch(registered, "attic", &problem)->GetServerMAC(), Mac(3));
			QCOMPARE(ConsoleToLaunch(registered, Mac(2).ToString(), &problem)->GetServerMAC(), Mac(2));
			QVERIFY(problem.isEmpty());
			QVERIFY(!ConsoleToLaunch(registered, "Den", &problem));
			QVERIFY(problem.contains(Mac(1).ToString()) && problem.contains(Mac(2).ToString()) && !problem.contains(Mac(3).ToString()));
			QVERIFY(!ConsoleToLaunch(registered, "Cellar", &problem));
			// An address decides between those that share the name, and only between them
			QCOMPARE(ConsoleToLaunch(registered, "Den", &problem, {Mac(3), Mac(2)})->GetServerMAC(), Mac(2));
			QVERIFY(!ConsoleToLaunch(registered, "Den", &problem, {Mac(3)}));
		}

		void LaunchOptionsAreChecked()
		{
			QString problem;
			const auto options = ParseLaunchOptions(false, true, false, "1234", &problem);
			QVERIFY(options->window_type == WindowType::Zoom);
			QCOMPARE(options->passcode, QString("1234"));
			QVERIFY(!ParseLaunchOptions(false, false, false, {}, &problem)->window_type);
			QVERIFY(problem.isEmpty());
			QVERIFY(!ParseLaunchOptions(true, false, true, {}, &problem));
			QVERIFY(!problem.isEmpty());
			for(const char *bad : {"123", "12345", "12a4"})
				QVERIFY(!ParseLaunchOptions(false, false, false, bad, &problem));
		}

		void ALinkGoesToTheOpenCopy()
		{
#ifdef Q_OS_WIN
			const QString name = QStringLiteral("chiaki-ng-test-%1").arg(QCoreApplication::applicationPid());
#else
			const QString name = folder.filePath("link");
#endif
			const QString link = "chiaki-ng://stream/Den";
			QVERIFY(!LinkServer::HandOver(link, name));
			LinkServer open, second;
			QSignalSpy received(&open, &LinkServer::received);
			QVERIFY(open.Listen(name));
			// A second copy without a link runs beside it
			QVERIFY(!second.Listen(name));
			const auto hand_over = [&](const QString &text) {
				std::atomic<int> result = -1;
				std::unique_ptr<QThread> other(QThread::create([&] { result = LinkServer::HandOver(text, name); }));
				other->start();
				while(result < 0)
					QTest::qWait(5);
				other->wait();
				return result == 1;
			};
			QVERIFY(hand_over(link));
			QCOMPARE(received.size(), 1);
			QCOMPARE(received[0][0].toString(), link);
			QVERIFY(!hand_over("chiaki-ng://settings/a"));
			// Whatever else is written there
			for(const QByteArray &text : {QByteArray("chiaki-ng://quit/now\n"), QByteArray("--profile x\n"), QByteArray(9000, 'a')})
			{
				QLocalSocket socket;
				socket.connectToServer(name);
				QVERIFY(socket.waitForConnected());
				socket.write(text);
				QTRY_COMPARE(socket.state(), QLocalSocket::UnconnectedState);
			}
			QCOMPARE(received.size(), 1);
		}

		void FindsAConsoleByWhatItIsCalled()
		{
			const QList<RegisteredHost> registered = {Registered(1, "den"), Registered(2, "Den", true, {}, "192.168.1.7")};
			const auto found = [&](const QString &wanted) {
				QString ends;
				for(const auto &host : FindRegisteredConsoles(registered, wanted))
					ends += host.GetServerMAC().ToString().right(1);
				return ends;
			};
			QCOMPARE(found("Den"), QString("2"));
			QCOMPARE(found(" DEN "), QString("12"));
			QCOMPARE(found("AA:BB:CC:DD:EE:02"), QString("2"));
			QCOMPARE(found("192.168.1.7"), QString("2"));
			QCOMPARE(found("De"), QString());
			QCOMPARE(found(""), QString());
		}

		void AnAddressIsAddedChangedAndRemoved()
		{
			Settings settings{QString()};
			const auto console = Registered(1, "PS5");
			settings.AddRegisteredHost(console);
			settings.SetManualHost(ManualHost(-1, "10.0.0.1", false, HostMAC()));
			QVERIFY(SetConsoleAddress(&settings, Mac(1), " console.local "));
			QCOMPARE(ConsoleAddress(settings.GetManualHosts(), Mac(1)), QString("console.local"));
			QVERIFY(SetConsoleAddress(&settings, Mac(1), "192.168.1.50"));
			QCOMPARE(settings.GetManualHosts().size(), 2);
			QCOMPARE(ConsoleAddress(Settings{QString()}.GetManualHosts(), Mac(1)), QString("192.168.1.50"));
			for(const char *bad : {"not an address", "http://10.0.0.1/", "a;b"})
				QVERIFY(!SetConsoleAddress(&settings, Mac(1), bad));
			QCOMPARE(ConsoleAddress(settings.GetManualHosts(), Mac(1)), QString("192.168.1.50"));
			QVERIFY(SetConsoleAddress(&settings, Mac(1), ""));
			// The entry with no console of its own stays
			QCOMPARE(settings.GetManualHosts().size(), 1);
		}

		void LinksNameOneConsole()
		{
			const auto link = ParseStreamLink("CHIAKI-NG://Stream/Living%20Room%20PS5?route=REMOTE&exit=1");
			QVERIFY(link);
			QCOMPARE(link->console, QString("Living Room PS5"));
			QVERIFY(link->route == StreamLink::Route::remote);
			QVERIFY(ParseStreamLink("chiaki-ng://stream/a?route=sideways")->route == StreamLink::Route::any);
			QCOMPARE(ParseStreamLink("chiaki-ng://stream/Den%20%F0%9F%8E%AE")->console, QString::fromUtf8("Den \xF0\x9F\x8E\xAE"));
			QCOMPARE(ParseStreamLink("chiaki-ng://stream/Tom%2FAnn")->console, QString("Tom/Ann"));
			for(const char *bad : {"", "https://stream/a", "chiaki-ng://stream", "chiaki-ng://stream/", "chiaki-ng://stream/a/b", "chiaki-ng://settings/a",
				"chiaki-ng://stream/%20", "chiaki-ng://stream/a%0Ab", "chiaki-ng://user@stream/a", "chiaki-ng://stream:1/a", "chiaki-ng:stream/a"})
				QVERIFY2(!ParseStreamLink(bad), bad);
			QVERIFY(!ParseStreamLink("chiaki-ng://stream/" + QString(2000, 'a')));
		}

		void LinksWaitForTheWindow()
		{
			LinkOpener links;
			QSignalSpy opened(&links, &LinkOpener::opened);
			QObject target;
			target.installEventFilter(&links);
			QFileOpenEvent link(QUrl("chiaki-ng://stream/a")), file(QUrl("file:///tmp/a"));
			QCoreApplication::sendEvent(&target, &link);
			QCoreApplication::sendEvent(&target, &file);
			links.Open("chiaki-ng://stream/b");
			QCOMPARE(opened.size(), 0);
			links.Start();
			QCOMPARE(opened.size(), 1);
			QCOMPARE(opened[0][0].toString(), QString("chiaki-ng://stream/b"));
			QCoreApplication::sendEvent(&target, &link);
			QCOMPARE(opened.size(), 2);
		}

		void ArrangesGames()
		{
			engine.evaluate("var list = [{name: 'b', progress: 40, earned: {bronze: 2}}, {name: 'A', progress: 100, earned: {platinum: 1}},"
				"{name: 'c', progress: 0, earned: {}}, {name: 'd', progress: 0, earned: {bronze: 1}}]; var names = l => l.map(t => t.name + (t.index ?? '')).join(' ');");
			QCOMPARE(Run("names(titles(list, 'all', 'recent', false))"), QString("b0 A1 c2 d3"));
			QCOMPARE(Run("names(titles(list, 'all', 'recent', true))"), QString("d3 c2 A1 b0"));
			QCOMPARE(Run("names(titles(list, 'inProgress', 'recent', false))"), QString("b0 d3"));
			QCOMPARE(Run("names(titles(list, 'completed', 'recent', false))"), QString("A1"));
			QCOMPARE(Run("names(titles(list, 'notStarted', 'recent', false))"), QString("c2"));
			QCOMPARE(Run("names(titles(list, 'all', 'progress', false))"), QString("A1 b0 c2 d3"));
			QCOMPARE(Run("names(titles(list, 'all', 'name', false))"), QString("A1 b0 c2 d3"));
		}

		void ArrangesTrophies()
		{
			engine.evaluate("var won = [{name: 'x', grade: 'bronze', group: 'default', groupName: 'Base', earned: true, earnedAt: 5, earnedRate: 50},"
				"{name: 'y', grade: 'platinum', group: 'default', groupName: 'Base', earned: false, earnedRate: 1},"
				"{name: 'z', grade: 'gold', group: '001', groupName: 'DLC', earned: true, earnedAt: 9}];");
			QCOMPARE(Run("names(trophies(won, '', 'all', 'game', false))"), QString("x y z"));
			QCOMPARE(Run("names(trophies(won, '001', 'all', 'game', false))"), QString("z"));
			QCOMPARE(Run("names(trophies(won, '', 'earned', 'recentlyEarned', false))"), QString("z x"));
			QCOMPARE(Run("names(trophies(won, '', 'unearned', 'game', false))"), QString("y"));
			QCOMPARE(Run("names(trophies(won, '', 'all', 'grade', false))"), QString("y z x"));
			// One PSN gives no rate for comes last
			QCOMPARE(Run("names(trophies(won, '', 'all', 'rarity', false))"), QString("y x z"));
			QCOMPARE(Run("groups(won).map(g => g.name).join(' ')"), QString("Base DLC"));
			QCOMPARE(Run("groups(won.slice(0, 2)).length"), QString("0"));
		}
};

QTEST_GUILESS_MAIN(LibraryTest)
#include "library_test.moc"
