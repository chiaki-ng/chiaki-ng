// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "afterleaving.h"

#include <QTest>

class AfterLeavingTest : public QObject
{
	Q_OBJECT

	private:
		QStringList done;
		AfterLeaving work{[this](const QString &account) { done << "out " + account; }, [this] { done << "profile"; }};

	private slots:
		void init() { done.clear(); }

		void SignsOutBeforeAnotherProfileOpens()
		{
			work.OpenProfile();
			work.SignOut("one");
			work.Run();
			QCOMPARE(done, (QStringList{"out one", "profile"}));
			// Each that waited calls, and the first did it all
			work.Run();
			QCOMPARE(done.size(), 2);

			done.clear();
			work.SignOut("one");
			work.SignOut("one");
			work.OpenProfile();
			work.OpenProfile();
			work.Run();
			QCOMPARE(done, (QStringList{"out one", "profile"}));
		}

		void QuittingStillSignsOut()
		{
			work.OpenProfile();
			work.SignOut("one");
			work.Quit();
			QCOMPARE(done, QStringList{"out one"});
			work.Run();
			QCOMPARE(done.size(), 1);
		}

		// The sign-in is taken into use once the voice chat has left, and then nothing may be forgotten any more
		void ASignOutAfterANewSignInCounts()
		{
			work.SignOut("one");
			work.KeepSignIn();
			work.SignOut("two");
			work.Run();
			QCOMPARE(done, QStringList{"out two"});

			done.clear();
			work.SignOut("one");
			work.KeepSignIn();
			work.OpenProfile();
			work.SignOut("two");
			work.Run();
			QCOMPARE(done, (QStringList{"out two", "profile"}));
		}

		void ANewSignInStays()
		{
			work.SignOut("one");
			work.KeepSignIn();
			work.Run();
			QVERIFY(done.isEmpty());
		}
};

QTEST_GUILESS_MAIN(AfterLeavingTest)
#include "afterleaving_test.moc"
