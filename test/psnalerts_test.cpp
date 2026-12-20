// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "fakepsnservice.h"
#include "psnalerts.h"
#include "psnmessages.h"

#include <QSignalSpy>
#include <QTest>

#include <memory>

class PsnAlertsTest : public QObject
{
	Q_OBJECT

	private:
		using Answer = PsnAlertGate::Answer;
		// A sender's messages are apart for 300 ms, and invitations for 1200 ms
		static PsnAlerts::Pace Quick() { return {.again_ms = 50, .longest_ms = 200, .worked_ms = 100000, .shown_ms = 60, .list_ms = 50, .speed = 100}; }

		struct Setup
		{
			QThreadPool pool;
			std::shared_ptr<FakePsnService> service = std::make_shared<FakePsnService>();
			PsnMessages messages{&pool};
			PsnAlerts alerts;
			explicit Setup(PsnAlerts::Pace pace = Quick(), std::shared_ptr<PsnPause> pause = std::make_shared<PsnPause>()) : alerts(&messages, pace, pause)
			{
				messages.SetService(service);
				alerts.SetService(service);
			}
			~Setup()
			{
				messages.SetService(nullptr);
				pool.waitForDone();
			}
			QVariantMap Entry(int at) const { return alerts.Entries().value(at).toMap(); }
		};

	private slots:
		void OneOfAKindFromASenderInAWhile()
		{
			PsnAlertGate gate;
			const PsnAlertSettings settings;
			QCOMPARE(gate.Admit("a", true, settings, 0).answer, Answer::Show);
			for(int count = 2; count <= 4; count++)
			{
				const auto decision = gate.Admit("a", true, settings, count * 1000);
				QCOMPARE(decision.answer, Answer::Repeated);
				QCOMPARE(decision.count, count);
			}
			// Another kind and another sender have windows of their own
			QCOMPARE(gate.Admit("a", false, settings, 5000).answer, Answer::Show);
			QCOMPARE(gate.Admit("b", true, settings, 5000).answer, Answer::Show);
			QCOMPARE(gate.Remaining("a", 15000), 20000);
			QCOMPARE(gate.Admit("a", false, settings, 34999).answer, Answer::Repeated);
			QCOMPARE(gate.Admit("a", false, settings, 35000).answer, Answer::Show);
			QCOMPARE(gate.Admit("a", true, settings, 119999).answer, Answer::Repeated);
			QCOMPARE(gate.Admit("a", true, settings, 121000).answer, Answer::Show);
		}

		void OnlyAFewInAMinute()
		{
			PsnAlertGate gate;
			const PsnAlertSettings settings;
			for(const auto *sender : {"a", "b", "c", "d"})
				QCOMPARE(gate.Admit(sender, false, settings, 0).answer, Answer::Show);
			QCOMPARE(gate.Admit("e", false, settings, 30000).answer, Answer::Busy);
			QVERIFY(!gate.AdmitSummary("a", settings, 30000));
			QCOMPARE(gate.Admit("e", false, settings, 61000).answer, Answer::Show);
			QVERIFY(gate.AdmitSummary("a", settings, 61000));
			// Which opens a window of its own
			QCOMPARE(gate.Admit("a", false, settings, 62000).answer, Answer::Repeated);
		}

		void UnwantedTakesNoRoom()
		{
			PsnAlertGate gate;
			PsnAlertSettings settings;
			settings.messages = false;
			settings.SetMuted("a", true);
			for(int i = 0; i < 10; i++)
			{
				QCOMPARE(gate.Admit("b", false, settings, i).answer, Answer::Unwanted);
				QCOMPARE(gate.Admit("a", true, settings, i).answer, Answer::Unwanted);
			}
			QVERIFY(!gate.AdmitSummary("b", settings, 0));
			QCOMPARE(gate.Admit("b", true, settings, 11).answer, Answer::Show);
		}

		void SettingsAreReadHoweverTheyWereSaved_data()
		{
			QTest::addColumn<QByteArray>("json");
			QTest::addColumn<bool>("invitations");
			QTest::addColumn<bool>("messages");
			QTest::addColumn<QStringList>("muted");
			QTest::newRow("never") << QByteArray() << true << true << QStringList();
			QTest::newRow("broken") << QByteArray("{\"messages\":fal") << true << true << QStringList();
			QTest::newRow("of another kind") << QByteArray("{\"messages\":3,\"muted\":\"a\",\"invitations\":false}") << false << true << QStringList();
			QTest::newRow("untidy") << QByteArray("{\"messages\":false,\"muted\":[\"b\",4,\"\",\"a\",\"b\"]}") << true << false << QStringList({"a", "b"});
		}
		void SettingsAreReadHoweverTheyWereSaved()
		{
			QFETCH(QByteArray, json);
			const auto settings = PsnAlertSettings::FromJson(json);
			QTEST(settings.invitations, "invitations");
			QTEST(settings.messages, "messages");
			QTEST(settings.muted, "muted");
			const auto again = PsnAlertSettings::FromJson(settings.ToJson());
			QCOMPARE(again.ToJson(), settings.ToJson());
		}

		void OnlySoManyAreMuted()
		{
			PsnAlertSettings settings;
			for(int i = 0; i < 300; i++)
				settings.SetMuted(QString::number(1000 + i), true);
			QCOMPARE(settings.muted.size(), 200);
			settings.SetMuted("1000", false);
			QVERIFY(!settings.muted.contains("1000"));
		}

		void AMessageIsShownAndListed()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveMessage("friend_one", "group", "thread");
			QTRY_COMPARE(setup.alerts.Shown()["sender"].toString(), "friend_one");
			QCOMPARE(setup.alerts.Shown()["kind"].toString(), "message");
			QCOMPARE(raised.size(), 1);
			QCOMPARE(setup.alerts.Unseen(), 1);
			QCOMPARE(setup.Entry(0)["group"].toString(), "group");
			QCOMPARE(setup.Entry(0)["thread"].toString(), "thread");
			// For a moment only
			QTRY_VERIFY(setup.alerts.Shown().isEmpty());
			QCOMPARE(setup.alerts.Entries().size(), 1);
			setup.alerts.setListShown(true);
			QCOMPARE(setup.alerts.Unseen(), 0);
			QCOMPARE(setup.alerts.Entries().size(), 1);
		}

		void NamesAreOneLineOfPlainText()
		{
			Setup setup;
			setup.service->ArriveMessage("a\nb\xE2\x80\xAE");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			QVERIFY(!setup.Entry(0)["sender"].toString().contains('\n'));
			QVERIFY(!setup.Entry(0)["sender"].toString().contains(QChar(0x202E)));
		}

		// More from the same friend are one entry, and one alert once their window is over
		void MoreMessagesAreSummedUp()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			for(int i = 0; i < 4; i++)
				setup.service->ArriveMessage("friend_one");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 4);
			QCOMPARE(setup.alerts.Entries().size(), 1);
			QCOMPARE(setup.alerts.Unseen(), 4);
			QCOMPARE(raised.size(), 1);
			QTRY_COMPARE(raised.size(), 2);
			QCOMPARE(setup.alerts.Shown()["count"].toInt(), 4);
		}

		void WhoLooksIsToldNothingMore()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveMessage("friend_one");
			setup.service->ArriveMessage("friend_one");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 2);
			setup.alerts.setListShown(true);
			QTest::qWait(450);
			QCOMPARE(raised.size(), 1);
		}

		void SeveralAreShownOneAfterTheOther()
		{
			Setup setup;
			setup.service->ArriveMessage("a");
			setup.service->ArriveInvitation("b", "s1");
			setup.service->ArriveParty("c", "p1");
			QTRY_COMPARE(setup.alerts.Shown()["sender"].toString(), "a");
			QTRY_COMPARE(setup.alerts.Shown()["kind"].toString(), "game");
			QCOMPARE(setup.alerts.Shown()["session"].toString(), "Squad");
			QTRY_COMPARE(setup.alerts.Shown()["kind"].toString(), "party");
			QTRY_VERIFY(setup.alerts.Shown().isEmpty());
			// Invitations are in a list of their own
			QCOMPARE(setup.alerts.Entries().size(), 1);
		}

		// Party invitations are both pushed and listed
		void AnInvitationIsToldOnce()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveParty("a", "p1");
			setup.service->ArriveParty("b", "p1");
			setup.service->ArriveInvitation("c", "p1");
			setup.service->ArriveMessage("last");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			QCOMPARE(raised.size(), 2);
			// Dismissed here, and sent again
			setup.alerts.Forget("p1");
			setup.service->ArriveParty("d", "p1");
			QTRY_COMPARE(raised.size(), 3);
		}

		void TheOpenConversationNeedsNoAlert()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.messages.open("g", "t", "x");
			QTRY_VERIFY(setup.messages.IsReady());
			const int read = setup.service->Count("thread");
			setup.service->ArriveMessage("friend_one", "g", "t");
			setup.service->ArriveMessage("friend_two", "other", "t");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			QCOMPARE(setup.Entry(0)["sender"].toString(), "friend_two");
			QCOMPARE(raised.size(), 1);
			QTRY_VERIFY(setup.service->Count("thread") > read);
			// Nobody sees it behind a stream
			setup.messages.SetStreaming(true);
			setup.alerts.SetStreaming(true);
			setup.service->ArriveMessage("friend_one", "g", "t");
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
			QCOMPARE(raised.size(), 2);
		}

		void WhatIsUnwantedIsListedOnly()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.alerts.setMuted("a", true);
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			setup.alerts.SetMessages(false);
			setup.service->ArriveMessage("b");
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
			QCOMPARE(setup.alerts.Unseen(), 0);
			QCOMPARE(raised.size(), 0);
		}

		// Muted while one is on the screen and others wait
		void MutingTakesThemAway()
		{
			auto pace = Quick();
			pace.shown_ms = 60000;
			Setup setup(pace);
			QSignalSpy saved(&setup.alerts, &PsnAlerts::settingsChanged);
			setup.service->ArriveMessage("a");
			setup.service->ArriveInvitation("a", "s");
			setup.service->ArriveMessage("b");
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
			setup.alerts.setMuted("a", true);
			QCOMPARE(setup.alerts.Shown()["sender"].toString(), "b");
			QCOMPARE(saved.size(), 1);
			setup.alerts.setMuted("a", true);
			QCOMPARE(saved.size(), 1);
			setup.alerts.SetMessages(false);
			QVERIFY(setup.alerts.Shown().isEmpty());
		}

		void SigningOutLeavesNothing()
		{
			auto pace = Quick();
			pace.shown_ms = 60000;
			Setup setup(pace);
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveMessage("a");
			setup.service->ArriveMessage("a");
			setup.service->ArriveInvitation("b", "s");
			QTRY_COMPARE(raised.size(), 2);
			// On its way as the account leaves
			setup.service->ArriveMessage("c");
			QTest::qSleep(20);
			setup.alerts.SetService(nullptr);
			QVERIFY(setup.alerts.Shown().isEmpty());
			QVERIFY(setup.alerts.Entries().isEmpty());
			QCOMPARE(setup.alerts.Unseen(), 0);
			QVERIFY(!setup.alerts.IsListening());
			QTest::qWait(450);
			QVERIFY(setup.alerts.Entries().isEmpty());
			QCOMPARE(raised.size(), 2);
			setup.alerts.WaitForDone();
		}

		void ListensAgainAfterItEnded()
		{
			Setup setup;
			QTRY_COMPARE(setup.service->Count("watch"), 1);
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			setup.service->EndWatch();
			QTRY_VERIFY(!setup.alerts.IsListening());
			QTRY_COMPARE(setup.service->Count("watch"), 2);
			setup.service->ArriveMessage("b");
			// What was there stays
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
		}

		void WaitsLongerWhileItKeepsEnding()
		{
			auto pace = Quick();
			pace.again_ms = 100;
			pace.longest_ms = 100000;
			auto service = std::make_shared<FakePsnService>();
			service->watch_fails = FakePsnService::Reason::unavailable;
			PsnMessages messages(QThreadPool::globalInstance());
			PsnAlerts alerts(&messages, pace);
			alerts.SetService(service);
			// After 100 ms, 200 ms and 400 ms
			QTRY_COMPARE(service->Count("watch"), 3);
			QTest::qWait(150);
			QCOMPARE(service->Count("watch"), 3);
			// Whoever opens the list doesn't wait
			alerts.setListShown(true);
			QTRY_COMPARE(service->Count("watch"), 4);
		}

		void AnExpiredSignInIsLeftAloneUntilRenewed()
		{
			Setup setup;
			QTRY_COMPARE(setup.service->Count("watch"), 1);
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			setup.alerts.RenewService(ExpiredPsnService());
			QTRY_VERIFY(!setup.alerts.IsListening());
			QTest::qWait(150);
			QVERIFY(!setup.alerts.IsListening());
			const auto renewed = std::make_shared<FakePsnService>();
			setup.alerts.RenewService(renewed);
			QTRY_COMPARE(renewed->Count("watch"), 1);
			QCOMPARE(setup.alerts.Entries().size(), 1);
		}

		// Listed as listening begins and for each that arrives, but not again and again, and not during a stream
		void InvitationsAreListedAgain()
		{
			auto pace = Quick();
			pace.list_ms = 200;
			Setup setup(pace);
			QSignalSpy wanted(&setup.alerts, &PsnAlerts::invitationsWanted);
			QTRY_COMPARE(wanted.size(), 1);
			for(int i = 0; i < 5; i++)
				setup.service->ArriveInvitation("a", "s" + std::to_string(i));
			setup.service->ArriveMessage("last");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			QCOMPARE(wanted.size(), 1);
			QTRY_COMPARE(wanted.size(), 2);
			setup.alerts.SetStreaming(true);
			setup.service->ArriveInvitation("a", "another");
			QTest::qWait(300);
			QCOMPARE(wanted.size(), 2);
			setup.alerts.SetStreaming(false);
			QTRY_COMPARE(wanted.size(), 3);
		}

		void OnlyTheNewestAreKept()
		{
			Setup setup;
			for(int i = 0; i < 60; i++)
				setup.service->ArriveMessage("friend" + std::to_string(i));
			QTRY_COMPARE(setup.Entry(0)["sender"].toString(), "friend59");
			QCOMPARE(setup.alerts.Entries().size(), 50);
			setup.alerts.remove(setup.Entry(0)["key"].toString());
			QCOMPARE(setup.Entry(0)["sender"].toString(), "friend58");
			setup.alerts.clear();
			QVERIFY(setup.alerts.Entries().isEmpty());
			QCOMPARE(setup.alerts.Unseen(), 0);
		}

		// The row keeps its key as it moves, so that the focus can stay with it
		void AConversationKeepsItsRow()
		{
			Setup setup;
			setup.service->ArriveMessage("a");
			setup.service->ArriveMessage("b");
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
			const auto key = setup.Entry(1)["key"];
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 2);
			QCOMPARE(setup.Entry(0)["key"], key);
			// Also once the window is over
			QTest::qWait(350);
			setup.service->ArriveMessage("b");
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 3);
			QCOMPARE(setup.Entry(0)["key"], key);
			QCOMPARE(setup.alerts.Entries().size(), 2);
		}

		void ConversationsAreApart()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveMessage("a", "g", "one");
			setup.service->ArriveMessage("a", "g", "two");
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
			QCOMPARE(setup.Entry(1)["thread"].toString(), "one");
			QCOMPARE(raised.size(), 2);
			// Nobody is named, and they aren't the same for that
			setup.service->ArriveMessage("", "h");
			setup.service->ArriveMessage("", "i");
			QTRY_COMPARE(setup.alerts.Entries().size(), 4);
			QCOMPARE(setup.Entry(0)["count"].toInt(), 1);
			QCOMPARE(raised.size(), 4);
			QCOMPARE(setup.Entry(0)["others"].toBool(), false);
			// Several in a group write in one conversation
			setup.service->ArriveMessage("b", "g", "two");
			QTRY_COMPARE(setup.Entry(0)["sender"].toString(), "b");
			QCOMPARE(setup.alerts.Entries().size(), 4);
			QCOMPARE(setup.Entry(0)["count"].toInt(), 2);
			QCOMPARE(setup.Entry(0)["others"].toBool(), true);
		}

		void WhatIsMutedPushesNobodyOut()
		{
			Setup setup;
			setup.alerts.setMuted("muted", true);
			setup.service->ArriveMessage("muted");
			for(int i = 0; i < 49; i++)
				setup.service->ArriveMessage("friend" + std::to_string(i));
			QTRY_COMPARE(setup.alerts.Entries().size(), 50);
			const auto has = [&setup](const QString &sender) {
				return std::ranges::any_of(setup.alerts.Entries(), [&sender](const QVariant &entry) { return entry.toMap()["sender"] == sender; });
			};
			// However much is written, it is one row, also long after the last
			for(int i = 0; i < 60; i++)
				setup.service->ArriveMessage("muted");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 61);
			QCOMPARE(setup.alerts.Entries().size(), 50);
			QVERIFY(has("friend0"));
			// Newer than all others, and still the first to go
			setup.service->ArriveMessage("friend49");
			QTRY_COMPARE(setup.Entry(0)["sender"].toString(), "friend49");
			QVERIFY(has("friend0") && !has("muted"));
			setup.service->ArriveMessage("muted");
			setup.service->ArriveMessage("friend48");
			QTRY_COMPARE(setup.Entry(0)["sender"].toString(), "friend48");
			QVERIFY(has("friend0") && !has("muted"));
			setup.service->ArriveMessage("friend50");
			QTRY_COMPARE(setup.Entry(0)["sender"].toString(), "friend50");
			QVERIFY(!has("friend0"));
		}

		void AnOpenedConversationIsDealtWith()
		{
			auto pace = Quick();
			pace.shown_ms = 60000;
			Setup setup(pace);
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveMessage("a", "g");
			setup.service->ArriveMessage("a", "g");
			setup.service->ArriveMessage("b");
			setup.service->ArriveMessage("b");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 2);
			QTRY_COMPARE(setup.alerts.Unseen(), 4);
			setup.messages.open("g", "t", "a");
			QCOMPARE(setup.alerts.Unseen(), 2);
			QCOMPARE(setup.alerts.Shown()["sender"].toString(), "b");
			setup.messages.close();
			// Only what b wrote since is told
			QTest::qWait(450);
			QCOMPARE(raised.size(), 3);
			QCOMPARE(setup.alerts.Entries().size(), 2);
			setup.service->ArriveMessage("a", "g");
			QTRY_COMPARE(setup.Entry(0)["sender"].toString(), "a");
			QCOMPARE(setup.Entry(0)["count"].toInt(), 1);
			QCOMPARE(setup.alerts.Unseen(), 3);
		}

		// Those that were read aren't told again with the next one
		void AfterReadingTheNextIsOne()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			for(int i = 0; i < 3; i++)
				setup.service->ArriveMessage("a", "g");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 3);
			setup.messages.open("g", "t", "a");
			setup.messages.close();
			setup.service->ArriveMessage("a", "g");
			QTRY_COMPARE(raised.size(), 2);
			QCOMPARE(setup.alerts.Shown()["count"].toInt(), 1);
		}

		void NobodySeesAMinimizedWindow()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.messages.open("g", "t", "x");
			setup.alerts.SetAway(true);
			setup.service->ArriveMessage("a", "g");
			QTRY_COMPARE(raised.size(), 1);
			QCOMPARE(setup.alerts.Unseen(), 1);
			setup.alerts.SetAway(false);
			QCOMPARE(setup.alerts.Unseen(), 0);
			QVERIFY(setup.alerts.Shown().isEmpty());
			setup.messages.close();
			setup.alerts.setListShown(true);
			setup.alerts.SetAway(true);
			setup.service->ArriveMessage("b");
			QTRY_COMPARE(setup.alerts.Unseen(), 1);
			setup.alerts.SetAway(false);
			QCOMPARE(setup.alerts.Unseen(), 0);
		}

		void ClearingCountsAnew()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			for(int i = 0; i < 3; i++)
				setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 3);
			setup.alerts.clear();
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 1);
			QCOMPARE(raised.size(), 1);
			QTRY_COMPARE(raised.size(), 2);
			QCOMPARE(setup.alerts.Shown()["count"].toInt(), 1);
		}

		void ClearingForgetsWhatWaits()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveMessage("a");
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 2);
			setup.alerts.clear();
			QTest::qWait(450);
			QCOMPARE(raised.size(), 1);
		}

		void WhatArrivesInTheOpenListIsSeen()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.alerts.setListShown(true);
			setup.service->ArriveMessage("a");
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 2);
			QCOMPARE(setup.alerts.Unseen(), 0);
			QTest::qWait(450);
			QCOMPARE(raised.size(), 1);
		}

		void AnotherAccountIsToldOfTheSameParty()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.service->ArriveParty("a", "p1");
			QTRY_COMPARE(raised.size(), 1);
			const auto other = std::make_shared<FakePsnService>();
			setup.alerts.SetService(other);
			other->ArriveParty("a", "p1");
			QTRY_COMPARE(raised.size(), 2);
		}

		void ARenewedSignInWaitsShortAgain()
		{
			auto pace = Quick();
			pace.again_ms = 100;
			pace.longest_ms = 100000;
			Setup setup(pace);
			setup.service->FailWatch(FakePsnService::Reason::unavailable);
			setup.service->EndWatch();
			QTRY_COMPARE(setup.service->Count("watch"), 4);
			// The next wait would be 800 ms or more
			const auto renewed = std::make_shared<FakePsnService>();
			renewed->FailWatch(FakePsnService::Reason::unavailable);
			setup.alerts.RenewService(renewed);
			QTRY_VERIFY_WITH_TIMEOUT(renewed->Count("watch") >= 2, 500);
		}

		void WaitsShortAgainOnceItWorked()
		{
			auto pace = Quick();
			pace.again_ms = 100;
			pace.longest_ms = 100000;
			pace.worked_ms = 300;
			Setup setup(pace);
			setup.service->FailWatch(FakePsnService::Reason::unavailable);
			setup.service->EndWatch();
			QTRY_COMPARE(setup.service->Count("watch"), 4);
			setup.service->FailWatch({});
			QTRY_COMPARE(setup.service->Count("watch"), 5);
			QTest::qWait(400);
			setup.service->EndWatch();
			QTRY_COMPARE_WITH_TIMEOUT(setup.service->Count("watch"), 6, 700);
		}

		void AnExpiredSignInIsTriedOnce()
		{
			auto service = std::make_shared<FakePsnService>();
			service->watch_fails = FakePsnService::Reason::sign_in_expired;
			PsnMessages messages(QThreadPool::globalInstance());
			PsnAlerts alerts(&messages, Quick());
			alerts.SetService(service);
			QTRY_VERIFY(!alerts.IsListening());
			alerts.setListShown(true);
			QTest::qWait(400);
			QCOMPARE(service->Count("watch"), 1);
		}

		// Opening the list listens at once, but not each time it is opened
		void LookingAgainAndAgainTriesOnce()
		{
			auto pace = Quick();
			pace.again_ms = pace.longest_ms = 100000;
			auto service = std::make_shared<FakePsnService>();
			service->watch_fails = FakePsnService::Reason::unavailable;
			PsnMessages messages(QThreadPool::globalInstance());
			PsnAlerts alerts(&messages, pace);
			alerts.SetService(service);
			QTRY_VERIFY(!alerts.IsListening());
			for(int i = 0; i < 5; i++)
			{
				alerts.setListShown(true);
				QTRY_VERIFY(!alerts.IsListening());
				alerts.setListShown(false);
			}
			QCOMPARE(service->Count("watch"), 2);
		}

		void NothingIsAskedForAfterSlowDown()
		{
			const auto pause = std::make_shared<PsnPause>(600, 600);
			auto service = std::make_shared<FakePsnService>();
			service->watch_fails = FakePsnService::Reason::rate_limited;
			PsnMessages messages(QThreadPool::globalInstance());
			PsnAlerts alerts(&messages, Quick(), pause);
			QSignalSpy wanted(&alerts, &PsnAlerts::invitationsWanted);
			alerts.SetService(service);
			QTRY_VERIFY(pause->IsOn());
			service->FailWatch({});
			QTRY_COMPARE(wanted.size(), 1);
			for(int i = 0; i < 5; i++)
			{
				alerts.setListShown(true);
				QVERIFY(!alerts.BeginListing());
				QTest::qWait(40);
				alerts.setListShown(false);
			}
			QVERIFY(pause->IsOn());
			QCOMPARE(service->Count("watch"), 1);
			QCOMPARE(wanted.size(), 1);
			// Both by themselves once it is over
			QTRY_COMPARE(service->Count("watch"), 2);
			QTRY_COMPARE(wanted.size(), 2);
			QVERIFY(alerts.BeginListing());
			// And asked for too much there, everything waits again
			alerts.Listed(pause->Now(), PsnTrouble::SlowDown);
			QVERIFY(pause->IsOn());
			alerts.RenewService(service);
			QTest::qWait(100);
			QCOMPARE(service->Count("watch"), 2);
			// Until something is answered
			pause->Worked(pause->Now());
			QTRY_COMPARE_WITH_TIMEOUT(service->Count("watch"), 3, 300);
			QTRY_COMPARE_WITH_TIMEOUT(wanted.size(), 3, 300);
		}

		void AListingThatFailedIsTriedAgain()
		{
			auto pace = Quick();
			pace.longest_ms = 400;
			Setup setup(pace);
			QElapsedTimer clock;
			clock.start();
			QList<qint64> asked;
			auto trouble = PsnTrouble::Unavailable;
			connect(&setup.alerts, &PsnAlerts::invitationsWanted, this, [&] {
				asked.append(clock.elapsed());
				QVERIFY(setup.alerts.BeginListing());
				setup.alerts.Listed(setup.alerts.Pause().Now(), trouble);
			});
			QTRY_COMPARE(asked.size(), 5);
			const int waits[] = {100, 200, 400, 400};
			for(int i = 0; i < 4; i++)
				QVERIFY2(asked[i + 1] - asked[i] >= waits[i] * 9 / 10, qPrintable(QString::number(asked[i + 1] - asked[i])));
			trouble = PsnTrouble::None;
			QTRY_COMPARE(asked.size(), 6);
			QTest::qWait(500);
			QCOMPARE(asked.size(), 6);
			disconnect(&setup.alerts, &PsnAlerts::invitationsWanted, this, nullptr);
		}

		void AnInvitationDoesntWaitAfterAFailure()
		{
			auto pace = Quick();
			pace.list_ms = 100000;
			pace.longest_ms = 1000000;
			const auto pause = std::make_shared<PsnPause>(100000, 100000);
			Setup setup(pace, pause);
			QSignalSpy wanted(&setup.alerts, &PsnAlerts::invitationsWanted);
			QTRY_COMPARE(wanted.size(), 1);
			QVERIFY(setup.alerts.BeginListing());
			setup.alerts.Listed(pause->Now(), PsnTrouble::Unavailable);
			setup.service->ArriveInvitation("a", "s1");
			QTRY_COMPARE(wanted.size(), 2);
			// Without a failure soon after the last time is soon enough
			QVERIFY(setup.alerts.BeginListing());
			setup.alerts.Listed(pause->Now(), PsnTrouble::None);
			setup.service->ArriveInvitation("a", "s2");
			setup.service->ArriveMessage("b");
			QTRY_COMPARE(setup.alerts.Entries().size(), 1);
			QCoreApplication::processEvents();
			QCOMPARE(wanted.size(), 2);
			setup.alerts.Listed(pause->Now(), PsnTrouble::SlowDown);
			setup.service->ArriveInvitation("a", "s3");
			setup.service->ArriveMessage("c");
			QTRY_COMPARE(setup.alerts.Entries().size(), 2);
			QCoreApplication::processEvents();
			QCOMPARE(wanted.size(), 2);
		}

		void AnotherAccountIsListedSoonAgain()
		{
			auto pace = Quick();
			pace.longest_ms = 1000000;
			Setup setup(pace);
			QSignalSpy wanted(&setup.alerts, &PsnAlerts::invitationsWanted);
			for(int i = 0; i < 10; i++)
				setup.alerts.Listed(setup.alerts.Pause().Now(), PsnTrouble::Unavailable);
			// It would be 100 seconds by now
			setup.alerts.SetService(std::make_shared<FakePsnService>());
			QTRY_VERIFY(!wanted.isEmpty());
			wanted.clear();
			setup.alerts.Listed(setup.alerts.Pause().Now(), PsnTrouble::Unavailable);
			QTRY_COMPARE(wanted.size(), 1);
		}

		// Left or dismissed while more from the same friend would be told later
		void WhatWasSeenInTheListIsntToldAfterIt_data()
		{
			QTest::addColumn<bool>("dismissed");
			QTest::addColumn<bool>("away");
			QTest::newRow("left") << false << false;
			QTest::newRow("dismissed") << true << false;
			QTest::newRow("minimized") << false << true;
		}
		void WhatWasSeenInTheListIsntToldAfterIt()
		{
			QFETCH(bool, dismissed);
			QFETCH(bool, away);
			auto pace = Quick();
			pace.shown_ms = 60000;
			// Three seconds for a sender's messages
			pace.speed = 10;
			Setup setup(pace);
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			if(!dismissed)
				setup.alerts.setListShown(true);
			setup.service->ArriveMessage("a");
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 2);
			QCOMPARE(raised.size(), 1);
			if(dismissed)
				setup.alerts.remove(setup.Entry(0)["key"].toString());
			else if(away)
				setup.alerts.SetAway(true);
			else
				setup.alerts.setListShown(false);
			QVERIFY(setup.alerts.Shown().isEmpty());
			QTest::qWait(3200);
			QCOMPARE(raised.size(), 1);
			// The next one is one
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(raised.size(), 2);
			QCOMPARE(setup.alerts.Shown()["count"].toInt(), 1);
		}

		void AfterTheListTheNextCountsAlone()
		{
			Setup setup;
			QSignalSpy raised(&setup.alerts, &PsnAlerts::raised);
			setup.alerts.setListShown(true);
			for(int i = 0; i < 3; i++)
				setup.service->ArriveMessage("a");
			QTRY_COMPARE(setup.Entry(0)["count"].toInt(), 3);
			setup.alerts.setListShown(false);
			setup.service->ArriveMessage("a");
			QTRY_COMPARE(raised.size(), 2);
			QCOMPARE(setup.alerts.Shown()["count"].toInt(), 1);
		}

		void EndsWhileItListens()
		{
			for(int i = 0; i < 20; i++)
			{
				Setup setup;
				setup.service->ArriveMessage("a");
				QTest::qWait(i % 5);
			}
		}
};

QTEST_GUILESS_MAIN(PsnAlertsTest)

#include "psnalerts_test.moc"
