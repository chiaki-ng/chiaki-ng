// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "keepuntil.h"
#include "signinrenewal.h"

#include <QPointer>
#include <QTest>

class SignInRenewalTest : public QObject
{
	Q_OBJECT

	private:
		QList<SignInRenewal::Answer> asked;
		int started = 0, failed = 0;
		SignInRenewal::Ask Ask() { return [this](const SignInRenewal::Answer &answer) { asked.append(answer); return true; }; }
		std::function<void()> Start() { return [this] { started++; }; }
		std::function<void()> Fail() { return [this] { failed++; }; }

	private slots:
		void init()
		{
			asked.clear();
			started = failed = 0;
		}

		void TheStreamStartsOnceItIsRenewed()
		{
			SignInRenewal renewal(Ask());
			renewal.Once(Start(), Fail());
			QVERIFY(renewal.IsPending());
			QCOMPARE(asked.size(), 1);
			QCOMPARE(started, 0);
			asked[0](true);
			QCOMPARE(started, 1);
			QVERIFY(!renewal.IsPending());
			asked[0](true);
			QCOMPARE(started, 1);

			renewal.Once(Start(), Fail());
			asked[1](false);
			QCOMPARE(started, 1);
			QCOMPARE(failed, 1);
		}

		void ACancelledStreamNeverStarts()
		{
			SignInRenewal renewal(Ask());
			renewal.Once(Start(), Fail());
			renewal.Cancel();
			asked[0](true);
			renewal.Once(Start(), Fail());
			renewal.Cancel();
			asked[1](false);
			QCOMPARE(started, 0);
			QCOMPARE(failed, 0);

			// Another console was chosen meanwhile
			int other = 0;
			renewal.Once(Start(), Fail());
			renewal.Once([&other] { other++; }, Fail());
			asked[2](true);
			QCOMPARE(started, 0);
			QCOMPARE(other, 0);
			asked[3](true);
			QCOMPARE(other, 1);
		}

		void ItWaitsForTheInternetAndGivesUp()
		{
			SignInRenewal renewal(Ask(), nullptr, 1);
			renewal.Patiently(Start(), Fail());
			for(int i = 0; i < SignInRenewal::TRIES; i++)
			{
				QCOMPARE(failed, 0);
				QTRY_COMPARE(asked.size(), i + 1);
				// Not asked again while one is on its way
				QTest::qWait(10);
				QCOMPARE(asked.size(), i + 1);
				asked[i](false);
			}
			QCOMPARE(failed, 1);
			QTest::qWait(10);
			QCOMPARE(asked.size(), SignInRenewal::TRIES);

			renewal.Patiently(Start(), Fail());
			QTRY_COMPARE(asked.size(), SignInRenewal::TRIES + 1);
			asked.last()(false);
			QTRY_COMPARE(asked.size(), SignInRenewal::TRIES + 2);
			asked.last()(true);
			QCOMPARE(started, 1);
			QCOMPARE(failed, 1);
		}

		void ItStopsWaitingForTheInternetWhenCancelled()
		{
			SignInRenewal renewal(Ask(), nullptr, 1);
			renewal.Patiently(Start(), Fail());
			renewal.Cancel();
			QTest::qWait(20);
			QVERIFY(asked.isEmpty());
			QCOMPARE(failed, 0);
		}

		void WithoutASignInItFailsAtOnce()
		{
			SignInRenewal renewal([](const SignInRenewal::Answer &) { return false; });
			renewal.Once(Start(), Fail());
			QCOMPARE(failed, 1);
			QVERIFY(!renewal.IsPending());
		}

		// The settings of the last profile, with two requests that save into them
		void SettingsStayUntilTheLastRequestIsDone()
		{
			QPointer<QObject> settings = new QObject;
			auto *first = new QObject, *second = new QObject;
			DeleteAfter(settings, QObjectList{first, second});
			const auto settle = [] { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); };
			delete first;
			settle();
			QVERIFY(settings);
			delete second;
			settle();
			QVERIFY(!settings);

			settings = new QObject;
			DeleteAfter(settings, QObjectList());
			settle();
			QVERIFY(!settings);
		}
};

QTEST_GUILESS_MAIN(SignInRenewalTest)
#include "signinrenewal_test.moc"
