// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "accountchanges.h"
#include "settings.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QtConcurrent>
#include <QtTest>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtInfoMsg)

namespace
{
	constexpr quint64 anna = 11;
	constexpr quint64 ben = 22;

	SavedAccount Account(quint64 id, const QString &name)
	{
		return {.id = id, .name = name, .token = name + "-token", .token_expiry = "2031-05-06 07:08:09 UTC", .refresh_token = name + "-refresh"};
	}

	// The app around the changes, which notes what it is asked to do and who was in use by then
	struct App
	{
		Settings settings{QString()};
		AccountChanges::Busy busy;
		QStringList done;
		std::optional<AccountChanges> changes;

		App()
		{
			settings.SignedIn(Account(ben, "ben"));
			settings.SignedIn(Account(anna, "anna"));
			Follow();
		}

		void Follow()
		{
			const auto note = [this](const char *what) { done.append(QString("%1 %2").arg(what, settings.Accounts().InUse() == anna ? "anna" : settings.Accounts().InUse() == ben ? "ben" : "nobody")); };
			changes.emplace(&settings, AccountChanges::Parts{
				[this] { return busy; },
				[note] { note("forget"); },
				[note] { note("reload"); },
				[this, note](quint64 account) { settings.RemoveAccount(account); note("sign out"); },
				[note] { note("refresh"); },
				[note] { note("expired"); }});
			QObject::connect(&*changes, &AccountChanges::changed, [note] { note("changed"); });
			QObject::connect(&*changes, &AccountChanges::signInNeeded, [note] { note("ask"); });
			QObject::connect(&*changes, &AccountChanges::refused, [this](const QString &title) { done.append(title); });
		}

		QStringList Done() { return std::exchange(done, {}); }
	};

	const QStringList to_ben = {"forget anna", "reload ben", "changed ben", "refresh ben"};
	const QString stays = "Couldn't change accounts";
}

class AccountChangesTest : public QObject
{
	Q_OBJECT

	private:
		std::optional<QTemporaryDir> folder;

	private slots:
		void initTestCase()
		{
			QSettings::setDefaultFormat(QSettings::IniFormat);
			QCoreApplication::setOrganizationName("ChiakiAccountChangesTest");
			QCoreApplication::setApplicationName("Test");
		}

		void init()
		{
			folder.emplace();
			QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder->path());
		}

		void AChosenAccountIsTakenIntoUse()
		{
			App app;
			bool played = false;
			QVERIFY(app.changes->Use(ben, [&] { played = app.settings.Accounts().InUse() == ben; }));
			QVERIFY(played);
			QCOMPARE(app.Done(), to_ben);
			QCoreApplication::processEvents();
			QVERIFY(app.Done().isEmpty());
			QCOMPARE(Settings{QString()}.Accounts().InUse(), ben);
			QVERIFY(app.changes->Use(ben));
			QVERIFY(!app.changes->Use(77));
			QVERIFY(app.Done().isEmpty());
		}

		void AnAccountStaysWhileItIsNeeded()
		{
			App app;
			for(bool AccountChanges::Busy::*what : {&AccountChanges::Busy::streaming, &AccountChanges::Busy::waiting, &AccountChanges::Busy::starting,
				&AccountChanges::Busy::registering, &AccountChanges::Busy::signing_in})
			{
				app.busy = {};
				app.busy.*what = true;
				QVERIFY(!app.changes->WhyItStays().isEmpty());
				bool played = false;
				QVERIFY(!app.changes->Use(ben, [&] { played = true; }));
				QVERIFY(!app.changes->AddById(33, "cleo"));
				QVERIFY(!app.changes->SignOut(0));
				QVERIFY(!app.changes->SignOut(anna));
				QCOMPARE(app.Done(), QStringList(4, stays));
				QVERIFY(!played);
				QCOMPARE(app.settings.Accounts().InUse(), anna);
				QCOMPARE(app.settings.Accounts().All().size(), 2);
			}
			// One that isn't in use can go at any time
			QVERIFY(app.changes->SignOut(ben));
			QVERIFY(!app.settings.Accounts().Holds(ben));
			// And with one account signing out is what it was
			app.Done();
			app.busy = {.streaming = true};
			QVERIFY(app.changes->SignOut(0));
			QCOMPARE(app.Done(), (QStringList{"forget anna", "sign out nobody", "reload nobody", "changed nobody"}));
		}

		void AStreamTakesItsAccountWithIt()
		{
			App app;
			app.busy = {.streaming = true};
			QVERIFY(!app.changes->UseHere(ben));
			app.busy = {.waiting = true, .registering = true};
			QVERIFY(!app.changes->UseHere(ben));
			app.Done();
			// It replaces the wait for the console that connects at launch
			app.busy = {.waiting = true, .starting = true};
			bool played = false;
			QVERIFY(app.changes->UseHere(ben, [&] { played = true; }));
			QVERIFY(played);
			QCOMPARE(app.Done(), to_ben);
			QCOMPARE(Settings{QString()}.Accounts().InUse(), anna);
		}

		void SigningOutPutsTheNextInItsPlace()
		{
			App app;
			QVERIFY(app.changes->SignOut(0));
			QCOMPARE(app.Done(), (QStringList{"forget anna", "sign out ben", "reload ben", "changed ben", "refresh ben"}));
			QCOMPARE(app.settings.Accounts().All().size(), 1);
		}

		void ASignInIsTakenIntoUseUnlessSomethingPlays()
		{
			App app;
			// Its own request is still there
			app.busy = {.signing_in = true};
			app.changes->SignedIn(ben, "Ben again");
			QCOMPARE(app.Done(), to_ben);
			QCOMPARE(app.settings.Accounts().Find(ben)->name, QString("Ben again"));

			app.busy = {.streaming = true};
			app.changes->SignedIn(anna, QString());
			QCOMPARE(app.Done(), (QStringList{"Account added", "changed ben"}));
			QCOMPARE(app.settings.Accounts().Find(anna)->name, QString("anna"));
			// The same account again is for the stream that plays
			app.changes->SignedIn(ben, QString());
			QCOMPARE(app.Done(), (QStringList{"forget ben", "reload ben", "changed ben", "refresh ben"}));
			app.changes->SignedIn(77, "nobody");
			QVERIFY(app.Done().isEmpty());
		}

		void ARefusedSignInIsAskedForWhenItIsNeeded()
		{
			App app;
			app.changes->Refused(ben, "ben-refresh");
			QCOMPARE(app.Done(), QStringList{"reload anna"});
			QCOMPARE(app.settings.Accounts().KindOf(ben), AccountKind::Expired);
			QVERIFY(app.changes->Use(ben));
			QCOMPARE(app.Done(), to_ben + QStringList{"ask ben"});

			app.changes->Use(anna);
			app.Done();
			app.changes->Refused(anna, "anna-refresh");
			QCOMPARE(app.Done(), (QStringList{"forget anna", "expired anna", "reload anna", "changed anna", "ask anna"}));
			QCOMPARE(app.settings.Accounts().KindOf(anna), AccountKind::Expired);

			app.settings.RemoveAccount(ben);
			app.settings.SignedIn(Account(anna, "anna"));
			app.changes->Refused(anna, "anna-refresh");
			QCOMPARE(app.Done(), (QStringList{"forget anna", "expired anna", "reload nobody", "changed nobody", "ask nobody"}));
		}

		void KnowsWhatNobodyAskedFor()
		{
			App app;
			QList<bool> asked;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) {
				asked.append(app.changes->IsAskedFor());
				go_on();
			};
			app.changes->Use(ben);
			app.changes->Refused(ben, "ben-refresh");
			app.changes->Use(anna);
			QCOMPARE(asked, (QList<bool>{true, false, true}));
			// Signed out by another copy of the app
			app.settings.RemoveAccount(anna);
			QTRY_COMPARE(asked.size(), 4);
			QVERIFY(!asked.last());
			app.changes->SignOut(0);
			QCOMPARE(asked.size(), 5);
			QVERIFY(asked.last());
		}

		void TheLastChoiceCounts()
		{
			App app;
			QList<AccountChanges::GoOn> waits;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) { waits.append(go_on); };
			int used = 0;
			QVERIFY(app.changes->Use(ben));
			QVERIFY(app.changes->Use(anna, [&used] { used++; }));
			QCOMPARE(used, 0);
			while(!waits.isEmpty())
				waits.takeFirst()();
			QCOMPARE(app.settings.Accounts().InUse(), anna);
			QCOMPARE(used, 1);
		}

		// Two links for the same account: the first one's stream doesn't make the second fail
		void ASecondStartForTheSameAccountIsNotRefused()
		{
			App app;
			QList<AccountChanges::GoOn> waits;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) { waits.append(go_on); };
			int started = 0;
			const auto start = [&] {
				started++;
				app.busy.streaming = true;
			};
			QVERIFY(app.changes->UseHere(ben, start));
			QVERIFY(app.changes->UseHere(ben, start));
			while(!waits.isEmpty())
				waits.takeFirst()();
			QCOMPARE(started, 2);
			QVERIFY(!app.Done().contains("Couldn't change accounts"));
		}

		// The question named anna, and ben came into use before it was answered
		void SigningOutMeansWhoWasAskedAbout()
		{
			App app;
			QVERIFY(app.changes->Use(ben));
			QVERIFY(app.changes->SignOut(anna));
			QVERIFY(app.settings.Accounts().Holds(ben) && !app.settings.Accounts().Holds(anna));
			QVERIFY(!app.changes->SignOut(anna));
			QVERIFY(app.settings.Accounts().Holds(ben));
		}

		// Who signs out and quits asked for it, also while a refused sign-in waits its turn
		void SigningOutBeforeTheEndIsAskedFor()
		{
			App app;
			QList<AccountChanges::GoOn> waits;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) { waits.append(go_on); };
			app.changes->Refused(anna, "anna-refresh");
			QVERIFY(!app.changes->IsAskedFor());
			QVERIFY(app.changes->SignOut(0));
			QVERIFY(!app.changes->IsAskedFor());
			app.changes->FinishSignOuts();
			QVERIFY(app.changes->IsAskedFor());
			QVERIFY(!app.settings.Accounts().Holds(anna));
		}

		void EachChangeWaitsForWhatHasToEndFirst()
		{
			App app;
			QList<AccountChanges::GoOn> waits;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) { waits.append(go_on); };
			QVERIFY(app.changes->Use(ben));
			app.changes->SignedIn(anna, QString());
			QCOMPARE(waits.size(), 1);
			QVERIFY(app.Done().isEmpty());
			QCOMPARE(app.settings.Accounts().InUse(), anna);
			waits[0]();
			QCOMPARE(app.settings.Accounts().InUse(), ben);
			QCOMPARE(app.Done(), to_ben);
			// The next one waits for itself, and the same answer twice counts once
			QCOMPARE(waits.size(), 2);
			waits[0]();
			QCOMPARE(app.settings.Accounts().InUse(), ben);
			waits[1]();
			QCOMPARE(app.settings.Accounts().InUse(), anna);
			app.Done();

			// A stream started meanwhile
			app.changes->Use(ben);
			app.busy = {.starting = true};
			waits[2]();
			QCOMPARE(app.Done(), QStringList{stays});
			QCOMPARE(app.settings.Accounts().InUse(), anna);

			// Another profile, and the end of the app
			app.busy = {};
			app.changes->Use(ben);
			app.changes->SetSettings(&app.settings);
			waits[3]();
			QVERIFY(app.Done().isEmpty());
			app.changes->Use(ben);
			app.changes.reset();
			waits[4]();
			QCOMPARE(app.settings.Accounts().InUse(), anna);
		}

		void ASignOutThatWaitsIsNotLost()
		{
			App app;
			QList<AccountChanges::GoOn> waits;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) { waits.append(go_on); };
			// Another account comes into use first: who asked is still the one who signs out
			QVERIFY(app.changes->Use(ben));
			QVERIFY(app.changes->SignOut(0));
			QVERIFY(app.changes->SignOut(0));
			while(!waits.isEmpty())
				waits.takeFirst()();
			QVERIFY(!app.settings.Accounts().Holds(anna));
			QCOMPARE(app.settings.Accounts().InUse(), ben);
			QCOMPARE(app.Done().count("sign out ben"), 1);

			// Quitting or another profile
			QVERIFY(app.changes->SignOut(0));
			app.changes->FinishSignOuts();
			QVERIFY(!app.settings.Accounts().Holds(ben));
			QCOMPARE(app.Done(), (QStringList{"forget ben", "sign out nobody"}));
			waits.takeFirst()();
			app.changes->FinishSignOuts();
			QVERIFY(app.Done().isEmpty());
		}

		void WhoSignsInAgainStays()
		{
			App app;
			QList<AccountChanges::GoOn> waits;
			app.changes->wait_before = [&](const AccountChanges::GoOn &go_on) { waits.append(go_on); };
			QVERIFY(app.changes->SignOut(0));
			app.settings.SignedIn(Account(anna, "anna"));
			app.changes->SignedIn(anna, "anna");
			while(!waits.isEmpty())
				waits.takeFirst()();
			QVERIFY(app.settings.Accounts().Holds(anna));
			QCOMPARE(app.settings.Accounts().InUse(), anna);
			QVERIFY(!app.Done().contains("sign out ben"));
			// And can sign out after that
			QVERIFY(app.changes->SignOut(0));
			waits.takeFirst()();
			QVERIFY(!app.settings.Accounts().Holds(anna));
		}

		void AChangeFromElsewhereIsFollowed()
		{
			App app;
			app.settings.RemoveAccount(anna);
			QVERIFY(app.Done().isEmpty());
			QCoreApplication::processEvents();
			QCOMPARE(app.Done(), (QStringList{"forget ben", "reload ben", "changed ben", "refresh ben"}));
		}

		void WorkIsStoppedTogether()
		{
			constexpr int count = 6, slow_ms = 200;
			QThreadPool pool;
			pool.setMaxThreadCount(count);
			std::vector<libchiaking::platform::StopSource> stops(count);
			QList<AccountWork> work;
			std::atomic<int> running = 0;
			for(auto &stop : stops)
				work.append({&stop, {QtConcurrent::run(&pool, [&running, token = stop.token()] {
					running++;
					while(!token.stop_requested())
						QThread::msleep(1);
					// An answer that is on its way
					QThread::msleep(slow_ms);
				})}});
			QTRY_COMPARE(running.load(), count);
			QElapsedTimer timer;
			timer.start();
			StopAccountWork(work);
			const qint64 took = timer.elapsed();
			qInfo() << count << "that take" << slow_ms << "ms each were waited for in" << took << "ms";
			for(const AccountWork &one : std::as_const(work))
				QVERIFY(one.running.first().isFinished());
			QVERIFY(took >= slow_ms && took < slow_ms * 3);
		}
};

QTEST_GUILESS_MAIN(AccountChangesTest)

#include "accountchanges_test.moc"
