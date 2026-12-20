// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "fakepsnservice.h"
#include "psnsocial.h"

#include <QTest>

class PsnSocialTest : public QObject
{
	Q_OBJECT

	private:
		static auto Account(const char *id) { return libchiaking::AccountId::parse(id); }

	private slots:
		// A reply that couldn't be sent as the sign-in had expired goes out after signing in again
		void SigningInAgainKeepsWhatWasWritten()
		{
			PsnSocial social;
			auto &messages = *social.Messages();
			social.Use(Account("1"), std::make_shared<FakePsnService>());
			messages.open("g", "t", "x");
			QTRY_VERIFY(messages.IsReady());
			// The sign-in expires
			social.Use(Account("1"), nullptr);
			social.Use(Account("1"), nullptr);
			QVERIFY(messages.IsAvailable());
			messages.SetDraft("hello");
			messages.send();
			messages.SetDraft("more");
			QTRY_VERIFY(!messages.IsSending());
			QCOMPARE(messages.Unsent()[0].toMap()["failure"].toString(), "signIn");
			messages.refreshOpen();
			QTRY_COMPARE(messages.ReadFailure(), "signIn");

			const auto renewed = std::make_shared<FakePsnService>();
			social.Use(Account("1"), renewed);
			QCOMPARE(messages.Draft(), "more");
			// What couldn't be read is, without being asked for
			QTRY_COMPARE(renewed->Count("thread"), 1);
			QTRY_VERIFY(messages.IsReady());
			messages.sendAgain(messages.Unsent()[0].toMap()["id"].toInt());
			QTRY_COMPARE(renewed->Count("send t hello"), 1);
			QTRY_VERIFY(messages.Unsent().isEmpty());
		}

		void AnotherAccountOrNoneStartsWithNothing_data()
		{
			QTest::addColumn<QString>("next");
			QTest::addColumn<bool>("works");
			QTest::newRow("another") << "2" << true;
			QTest::newRow("another, not loaded yet") << "2" << false;
			QTest::newRow("none") << "" << false;
		}
		void AnotherAccountOrNoneStartsWithNothing()
		{
			QFETCH(QString, next);
			QFETCH(bool, works);
			PsnSocial social;
			auto &messages = *social.Messages();
			const auto service = std::make_shared<FakePsnService>();
			service->thread = [](const std::string &) { return FakePsnService::ChatThread{{FakePsnService::Message("a", "hi", 1)}, true}; };
			service->friends = [] { return std::vector{FakePsnService::Friend("2", "friend_one")}; };
			social.Use(Account("1"), service);
			messages.open("g", "t", "x");
			social.Friends()->load();
			QTRY_VERIFY(messages.IsReady() && social.Friends()->IsLoaded());
			messages.SetDraft("hello");
			social.Use(next.isEmpty() ? std::nullopt : Account(qPrintable(next)), works ? std::make_shared<FakePsnService>() : nullptr);
			QVERIFY(messages.OpenKey().isEmpty());
			QCOMPARE(messages.Messages()->rowCount(), 0);
			QVERIFY(social.Friends()->Friends().isEmpty());
			QCOMPARE(messages.IsAvailable(), works);
			social.Use(Account("1"), std::make_shared<FakePsnService>());
			messages.open("g", "t", "x");
			QVERIFY(messages.Draft().isEmpty());
		}

		// Another account's ID is saved, while the core still has the old sign-in, as it does as long as a stream runs
		void AnotherAccountTakesTheOldOnesAwayAtOnce()
		{
			PsnSocial social;
			auto &messages = *social.Messages();
			const auto service = std::make_shared<FakePsnService>();
			service->conversations = [] { return std::vector{FakePsnService::Conversation{.group_id = "g", .thread_id = "t"}}; };
			service->thread = [](const std::string &) { return FakePsnService::ChatThread{{FakePsnService::Message("a", "hi", 1)}, true}; };
			service->friends = [] { return std::vector{FakePsnService::Friend("2", "friend_one")}; };
			const auto old = std::make_shared<int>();
			int made = 0;
			const auto make = [&] { made++; return service; };
			social.SetSignIn(Account("1"), old, Account("1"), make);
			social.SetSignIn(Account("1"), old, Account("1"), make);
			QCOMPARE(made, 1);
			messages.refresh();
			messages.open("g", "t", "x");
			social.Friends()->load();
			service->ArriveMessage("friend_one", "other");
			QTRY_VERIFY(messages.IsReady() && social.Friends()->IsLoaded() && !messages.Conversations().isEmpty() && !social.Alerts()->Entries().isEmpty());

			social.SetSignIn(Account("2"), old, Account("1"), make);
			QVERIFY(messages.OpenKey().isEmpty());
			QVERIFY(messages.Conversations().isEmpty());
			QCOMPARE(messages.Messages()->rowCount(), 0);
			QVERIFY(social.Friends()->Friends().isEmpty());
			QVERIFY(social.Alerts()->Entries().isEmpty());
			QVERIFY(social.Alerts()->Shown().isEmpty());
			const int asked = static_cast<int>(service->Calls().size());
			messages.refresh();
			messages.open("g", "t", "x");
			social.Friends()->load();
			QTest::qWait(50);
			QCOMPARE(service->Calls().size(), asked);
			// And then the core has the new one
			social.SetSignIn(Account("2"), std::make_shared<int>(), Account("2"), make);
			QCOMPARE(made, 2);
			QVERIFY(messages.IsAvailable());
		}

		// The sign-in runs out for good: what was written waits for its account alone, out of sight
		void RepliesWaitForTheSameAccount_data()
		{
			QTest::addColumn<QString>("then");
			QTest::addColumn<bool>("kept");
			QTest::newRow("same account") << "1" << true;
			QTest::newRow("nobody, then the same") << "nobody" << true;
			QTest::newRow("its id first, then its sign-in") << "id" << true;
			QTest::newRow("another account") << "2" << false;
			QTest::newRow("another id") << "id2" << false;
			QTest::newRow("signed out") << "out" << false;
		}
		void RepliesWaitForTheSameAccount()
		{
			QFETCH(QString, then);
			QFETCH(bool, kept);
			const auto service = std::make_shared<FakePsnService>();
			service->conversations = [] { return std::vector{FakePsnService::Conversation{.group_id = "g", .thread_id = "t"}}; };
			service->thread = [](const std::string &) { return FakePsnService::ChatThread{{FakePsnService::Message("a", "hi", 1)}, true}; };
			service->send = [](const std::string &) -> PsnService::Answer<FakePsnService::ChatMessage> { return FakePsnService::Refuse(FakePsnService::Reason::unavailable); };
			PsnSocial social(nullptr, {.settle_ms = 0});
			auto &messages = *social.Messages();
			const auto open = [&] {
				messages.open("g", "t", "x");
				QTRY_VERIFY(messages.IsReady());
			};
			social.Use(Account("1"), service);
			open();
			messages.SetDraft("lost");
			messages.send();
			QTRY_VERIFY(!messages.IsSending());
			// This one has gone out as the sign-in ends
			service->Hold("send");
			messages.SetDraft("going");
			messages.send();
			QTRY_COMPARE(service->Count("send"), 2);
			messages.SetDraft("draft");

			social.Use(Account("1"), nullptr);
			social.Expire();
			service->LetGo();
			QVERIFY(!messages.IsAvailable());
			QVERIFY(messages.Draft().isEmpty());
			QVERIFY(messages.Unsent().isEmpty());
			QVERIFY(messages.Conversations().isEmpty());

			if(then == "nobody")
				social.Use({}, nullptr);
			else if(then == "id")
				social.Use(Account("1"), nullptr);
			else if(then == "id2")
				social.Use(Account("2"), nullptr);
			else if(then == "out")
				social.SignOut();
			else if(then == "2")
			{
				social.Use(Account("2"), service);
				open();
				QVERIFY(messages.Draft().isEmpty());
				QVERIFY(messages.Unsent().isEmpty());
			}
			social.Use(Account("1"), service);
			open();
			QCOMPARE(messages.Draft(), kept ? QString("draft") : QString());
			QCOMPARE(messages.Unsent().size(), kept ? 2 : 0);
			if(!kept)
				return;
			// Both are looked for before they go out again
			service->thread = [](const std::string &) { return FakePsnService::ChatThread{{FakePsnService::Message("a", "hi", 1),
				FakePsnService::Message("b", "lost", 2, true), FakePsnService::Message("c", "going", 3, true)}, true}; };
			const int sent = service->Count("send");
			for(const auto &reply : messages.Unsent())
				messages.sendAgain(reply.toMap()["id"].toInt());
			QTRY_VERIFY(messages.Unsent().isEmpty());
			QCOMPARE(service->Count("send"), sent);
		}
};

QTEST_GUILESS_MAIN(PsnSocialTest)

#include "psnsocial_test.moc"
