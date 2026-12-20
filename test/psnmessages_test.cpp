// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "fakepsnservice.h"
#include "psnmessages.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>

#include <atomic>

using Reason = FakePsnService::Reason;
using Conversation = libchiaking::messages::Conversation;
using ChatMessage = libchiaking::messages::ChatMessage;
using ChatThread = libchiaking::messages::ChatThread;

class PsnMessagesTest : public QObject
{
	Q_OBJECT

	private:
		QThreadPool pool;
		std::shared_ptr<FakePsnService> service;
		std::unique_ptr<PsnMessages> messages;

		void Start(PsnMessages::Pace pace)
		{
			messages = std::make_unique<PsnMessages>(&pool, nullptr, pace);
			messages->SetService(service);
		}

		QVariantMap Unsent(int at = 0) const { return messages->Unsent().value(at).toMap(); }

		QStringList Ids() const
		{
			QStringList ids;
			for(const auto &message : messages->Messages()->Messages())
				ids.append(QString::fromStdString(message.id));
			return ids;
		}

		void Open(const QString &thread = "t")
		{
			messages->open("g", thread, "Someone");
			QTRY_VERIFY(!messages->IsReading());
		}

		void Send(const QString &text)
		{
			messages->SetDraft(text);
			messages->send();
			QTRY_VERIFY(!messages->IsSending());
		}

	private slots:
		void init()
		{
			service = std::make_shared<FakePsnService>();
			Start({.apart_ms = 20, .burst = 100, .refill_ms = 1000000, .pause_ms = 200, .longest_pause_ms = 400, .settle_ms = 0});
		}

		void cleanup()
		{
			messages.reset();
			pool.waitForDone();
			service.reset();
		}

		void ListsConversationsWithTheirNames()
		{
			service->conversations = [] {
				Conversation named{.group_id = "g1", .thread_id = "t1", .group = true, .name = "Squad", .unread = true};
				named.latest = FakePsnService::Message("m", "secret", 9, false, "friend_two");
				Conversation pair{.group_id = "g2", .thread_id = "t2", .members = {{"2", "friend_one"}}};
				Conversation nobody{.group_id = "g3", .thread_id = "t3"};
				return std::vector{named, pair, nobody};
			};
			messages->refresh();
			QVERIFY(messages->IsListing());
			QTRY_COMPARE(messages->Conversations().size(), 3);
			const auto first = messages->Conversations()[0].toMap();
			QCOMPARE(first["title"].toString(), "Squad");
			QCOMPARE(first["sender"].toString(), "friend_two");
			QVERIFY(first["unread"].toBool());
			// What was written isn't for the list
			for(const auto &value : first)
				QVERIFY(!value.toString().contains("secret"));
			QCOMPARE(messages->Conversations()[1].toMap()["title"].toString(), "friend_one");
			QVERIFY(messages->Conversations()[2].toMap()["title"].toString().isEmpty());
		}

		void AFailedListKeepsWhatWasThere()
		{
			service->conversations = [] { return std::vector{Conversation{.group_id = "g", .thread_id = "t"}}; };
			messages->refresh();
			QTRY_VERIFY(messages->IsListed());
			service->conversations = []() -> PsnService::Answer<std::vector<Conversation>> { return FakePsnService::Refuse(Reason::sign_in_expired); };
			messages->refresh();
			QTRY_COMPARE(messages->ListFailure(), "signIn");
			QCOMPARE(messages->Conversations().size(), 1);
		}

		void ReadsAConversationAndItsOlderMessages()
		{
			service->thread = [](const std::string &before) {
				if(before == "c")
					return ChatThread{{FakePsnService::Message("a", "1", 1), FakePsnService::Message("b", "2", 2, true)}, true};
				return ChatThread{{FakePsnService::Message("c", "3", 3), FakePsnService::Message("d", "4", 4, true)}, false};
			};
			Open();
			QCOMPARE(Ids(), QStringList({"c", "d"}));
			QVERIFY(!messages->IsComplete());
			// Read up to the newest of someone else, not of the player
			QTRY_COMPARE(service->Count("read c"), 1);
			QSignalSpy resets(messages->Messages(), &QAbstractItemModel::modelReset);
			messages->loadOlder();
			messages->loadOlder();
			QTRY_COMPARE(Ids(), QStringList({"a", "b", "c", "d"}));
			QVERIFY(messages->IsComplete());
			QCOMPARE(service->Count("thread t c"), 1);
			QCOMPARE(resets.count(), 0);
			messages->loadOlder();
			QVERIFY(!messages->IsReadingOlder());
		}

		void OlderMessagesThatFailCanBeAskedForAgain()
		{
			bool works = false;
			service->thread = [&works](const std::string &before) -> PsnService::Answer<ChatThread> {
				if(before.empty())
					return ChatThread{{FakePsnService::Message("b", "2", 2)}, false};
				if(!works)
					return FakePsnService::Refuse(Reason::unavailable);
				return ChatThread{};
			};
			Open();
			messages->loadOlder();
			QTRY_COMPARE(messages->OlderFailure(), "unavailable");
			works = true;
			messages->loadOlder();
			QTRY_VERIFY(messages->IsComplete());
			QVERIFY(messages->OlderFailure().isEmpty());
		}

		void AGapStartsOverFromTheNewest()
		{
			int reads = 0;
			service->thread = [&reads](const std::string &) {
				return ++reads == 1 ? ChatThread{{FakePsnService::Message("a", "1", 1)}, true}
					: ChatThread{{FakePsnService::Message("x", "9", 9)}, false};
			};
			Open();
			QVERIFY(messages->IsComplete());
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList("x"));
			QVERIFY(!messages->IsComplete());
		}

		void SendsOnce()
		{
			Open();
			service->Hold("send");
			messages->SetDraft("  hello ");
			messages->send();
			QVERIFY(messages->IsSending());
			QVERIFY(messages->Draft().isEmpty());
			QCOMPARE(Unsent()["text"].toString(), "hello");
			messages->SetDraft("more");
			QVERIFY(!messages->CanSend());
			messages->send();
			messages->sendAgain(Unsent()["id"].toInt());
			messages->discard(Unsent()["id"].toInt());
			QCOMPARE(messages->Unsent().size(), 1);
			service->LetGo();
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 1);
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(messages->Draft(), "more");
			QCOMPARE(Ids(), QStringList("sent"));
		}

		void NothingGoesOutBeforeTheConversationIsRead()
		{
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("old", "hi", 1)}, false}; };
			service->Hold("thread");
			messages->open("g", "t", "x");
			messages->SetDraft("hello");
			QSignalSpy ready(messages.get(), &PsnMessages::readyChanged);
			messages->send();
			QVERIFY(!messages->CanSend());
			QCOMPARE(messages->Draft(), "hello");
			service->LetGo();
			QTRY_VERIFY(messages->CanSend());
			QVERIFY(ready.count() > 0);
			messages->send();
			QTRY_COMPARE(Ids(), QStringList({"old", "sent"}));
		}

		void ARefusedReplyIsKept_data()
		{
			QTest::addColumn<int>("reason");
			QTest::addColumn<QString>("failure");
			QTest::newRow("may not send") << int(Reason::rejected) << "refused";
			QTest::newRow("expired") << int(Reason::sign_in_expired) << "signIn";
			QTest::newRow("too many") << int(Reason::rate_limited) << "slowDown";
		}
		void ARefusedReplyIsKept()
		{
			QFETCH(int, reason);
			QFETCH(QString, failure);
			service->send = [reason](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason(reason)); };
			Open();
			const int reads = service->Count("thread");
			Send("hello");
			QCOMPARE(Unsent()["failure"].toString(), failure);
			QCOMPARE(Unsent()["text"].toString(), "hello");
			// The answer was clear, so there is nothing to look up
			QCOMPARE(service->Count("thread"), reads);
			service->send = [](const std::string &text) { return FakePsnService::Message("new", text, 2000, true); };
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(service->Count("send"), 2);
		}

		void AFailedReplyStaysBesideWhatIsWrittenNext()
		{
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			service->Hold("send");
			messages->SetDraft("one");
			messages->send();
			messages->SetDraft("two");
			service->LetGo();
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(Unsent()["text"].toString(), "one");
			QCOMPARE(messages->Draft(), "two");
			Send("two");
			QCOMPARE(messages->Unsent().size(), 2);
			messages->discard(Unsent()["id"].toInt());
			QCOMPARE(messages->Unsent().size(), 1);
			QCOMPARE(Unsent()["text"].toString(), "two");
		}

		void AReplyThatArrivedWithoutAnAnswerIsNotSentAgain()
		{
			std::atomic_bool arrived = false;
			service->thread = [&arrived](const std::string &) {
				ChatThread thread{{FakePsnService::Message("old", "hello", 1000, true)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("new", "hello", 2000, true));
				return thread;
			};
			service->send = [&arrived](const std::string &) -> PsnService::Answer<ChatMessage> {
				arrived = true;
				return FakePsnService::Refuse(Reason::malformed);
			};
			Open();
			Send("hello");
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(Ids(), QStringList({"old", "new"}));
			QCOMPARE(service->Count("send"), 1);
		}

		void TryingAgainLooksForTheReplyFirst()
		{
			std::atomic_bool online = true;
			std::atomic_bool arrived = false;
			service->thread = [&](const std::string &) -> PsnService::Answer<ChatThread> {
				if(!online)
					return FakePsnService::Refuse(Reason::unavailable);
				ChatThread thread{{FakePsnService::Message("old", "hi", 1000)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("new", "hello", 2000, true));
				return thread;
			};
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			online = false;
			Send("hello");
			QCOMPARE(Unsent()["failure"].toString(), "unavailable");
			// Still offline: not sent blindly
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 1);
			QCOMPARE(Unsent()["failure"].toString(), "unavailable");
			online = true;
			arrived = true;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 1);
			QVERIFY(messages->Unsent().isEmpty());
		}

		void TryingAgainSendsWhatNeverArrived()
		{
			std::atomic_bool works = false;
			service->send = [&works](const std::string &text) -> PsnService::Answer<ChatMessage> {
				if(!works)
					return FakePsnService::Refuse(Reason::unavailable);
				return FakePsnService::Message("new", text, 2000, true);
			};
			Open();
			Send("hello");
			works = true;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 2);
			QCOMPARE(Ids(), QStringList("new"));
		}

		// This computer's clock is five minutes ahead of PlayStation Network's
		void TheClockHasNoSayInWhatArrived()
		{
			std::atomic_bool arrived = false, broken = false;
			const qint64 server = 10000000, ahead = 5 * 60000;
			service->thread = [&](const std::string &) -> PsnService::Answer<ChatThread> {
				if(broken)
					return FakePsnService::Refuse(Reason::unavailable);
				ChatThread thread{{FakePsnService::Message("a", "hi", server - 1000)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("two", "two", server + 1000, true));
				return thread;
			};
			service->send = [&](const std::string &text) -> PsnService::Answer<ChatMessage> {
				if(text == "one")
					return FakePsnService::Message("one", text, server + ahead, true);
				arrived = true;
				broken = true;
				return FakePsnService::Refuse(Reason::unavailable);
			};
			Open();
			Send("one");
			Send("two");
			broken = false;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send t two"), 1);
			QVERIFY(messages->Unsent().isEmpty());
		}

		void AReadThatBringsAReplySettlesItAndTheSameWordsGoOutAgain()
		{
			std::atomic_bool arrived = false, broken = true;
			service->thread = [&](const std::string &) -> PsnService::Answer<ChatThread> {
				if(broken && arrived)
					return FakePsnService::Refuse(Reason::unavailable);
				ChatThread thread{{FakePsnService::Message("a", "hi", 1000)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("ok1", "ok", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &) -> PsnService::Answer<ChatMessage> { arrived = true; return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			Send("ok");
			QCOMPARE(messages->Unsent().size(), 1);
			broken = false;
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList({"a", "ok1"}));
			QVERIFY(messages->Unsent().isEmpty());
			messages->close();
			Open();
			service->send = [](const std::string &text) { return FakePsnService::Message("ok2", text, 900000, true); };
			Send("ok");
			QCOMPARE(service->Count("send"), 2);
			QCOMPARE(Ids(), QStringList({"a", "ok1", "ok2"}));
		}

		// Two replies with the same words and no answer: which of them arrived can't be told, so nothing goes out by itself
		void OneArrivalLeavesBothToThePerson()
		{
			std::atomic_bool arrived = false;
			service->thread = [&](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "hi", 1000)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("ok1", "ok", 2000, true));
				return thread;
			};
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			Send("ok");
			Send("ok");
			QCOMPARE(messages->Unsent().size(), 2);
			arrived = true;
			messages->refreshOpen();
			QTRY_COMPARE(messages->Messages()->rowCount(), 2);
			for(const int at : {0, 1})
			{
				messages->sendAgain(messages->Unsent()[at].toMap()["id"].toInt());
				QTRY_VERIFY(!messages->IsSending());
				QCOMPARE(messages->Unsent()[at].toMap()["failure"].toString(), "unknown");
			}
			QCOMPARE(service->Count("send"), 2);
		}

		// "ok" never arrived and is written again: a read that brings the second one says nothing about the first
		void AReadWhileTheSameWordsAreSentSettlesNothing()
		{
			std::atomic_bool there = false, works = false;
			service->thread = [&](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(there)
					thread.messages.push_back(FakePsnService::Message("ok2", "ok", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &text) -> PsnService::Answer<ChatMessage> {
				if(!works)
					return FakePsnService::Refuse(Reason::unavailable);
				return FakePsnService::Message("ok2", text, 2000, true);
			};
			Open();
			Send("ok");
			const int first = Unsent()["id"].toInt();
			works = true;
			service->Hold("send");
			messages->SetDraft("ok");
			messages->send();
			QTRY_COMPARE(service->Count("send"), 2);
			there = true;
			messages->refreshOpen();
			QTRY_COMPARE(Ids().size(), 2);
			QCOMPARE(messages->Unsent().size(), 2);
			service->LetGo();
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(messages->Unsent().size(), 1);
			QCOMPARE(Unsent()["id"].toInt(), first);
			// Nor does a later read
			messages->refreshOpen();
			QTRY_VERIFY(!messages->IsReading());
			QCOMPARE(messages->Unsent().size(), 1);
			// And looking for it finds only the other, so it goes out
			messages->sendAgain(first);
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 3);
		}

		void AReplyWithoutAnIdIsNotTakenForAnother()
		{
			std::atomic_int sent = 0;
			service->thread = [&](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(sent >= 2)
					thread.messages.push_back(FakePsnService::Message("s2", "ok", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &text) -> PsnService::Answer<ChatMessage> {
				if(++sent == 1)
					return FakePsnService::Refuse(Reason::unavailable);
				return FakePsnService::Message("", text, 2000, true);
			};
			Open();
			Send("ok");
			Send("ok");
			QTRY_VERIFY(messages->IsReady());
			QCOMPARE(messages->Unsent().size(), 1);
			QCOMPARE(Ids(), QStringList({"a", "s2"}));
		}

		// The same, where a read finds out about the one without an id while the other is being sent
		void AMessageThatIsAnotherReplyIsNotFoundAgain()
		{
			std::atomic_int sent = 0;
			std::atomic_bool there = false;
			service->thread = [&](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(there)
					thread.messages.push_back(FakePsnService::Message("s2", "ok", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &text) -> PsnService::Answer<ChatMessage> {
				if(++sent == 2)
					return FakePsnService::Message("", text, 2000, true);
				return FakePsnService::Refuse(Reason::unavailable);
			};
			Open();
			Send("ok");
			const int first = Unsent()["id"].toInt();
			Send("ok");
			QTRY_VERIFY(messages->IsReady());
			QCOMPARE(messages->Unsent().size(), 1);
			service->Hold("send");
			messages->sendAgain(first);
			QTRY_COMPARE(service->Count("send"), 3);
			there = true;
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList({"a", "s2"}));
			service->LetGo();
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(messages->Unsent().size(), 1);
			QCOMPARE(Unsent()["id"].toInt(), first);
		}

		// An old read may lack what was sent from a phone, so the conversation is read again before sending
		void TheSameWordsFromAPhoneAreNotTheReply()
		{
			Start({.apart_ms = 20, .burst = 100, .refill_ms = 1000000, .pause_ms = 200, .longest_pause_ms = 400, .trust_ms = -1, .settle_ms = 0});
			std::atomic_bool phone = false;
			service->thread = [&](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(phone)
					thread.messages.push_back(FakePsnService::Message("phone", "ok", 2000, true));
				return thread;
			};
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			phone = true;
			Send("ok");
			QCOMPARE(messages->Unsent().size(), 1);
			QCOMPARE(service->Count("send"), 1);
			// What that read brought shows too
			QCOMPARE(Ids(), QStringList({"a", "phone"}));
			messages->refreshOpen();
			QTRY_VERIFY(!messages->IsReading());
			QCOMPARE(messages->Unsent().size(), 1);
		}

		void NothingGoesOutWhenTheReadBeforeItFails()
		{
			Start({.apart_ms = 20, .burst = 100, .refill_ms = 1000000, .pause_ms = 200, .longest_pause_ms = 400, .trust_ms = -1, .settle_ms = 0});
			Open();
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::unavailable); };
			service->Hold("thread");
			messages->SetDraft("hello");
			messages->send();
			QVERIFY(Unsent()["sending"].toBool());
			service->LetGo();
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(Unsent()["failure"].toString(), "unavailable");
			QCOMPARE(service->Count("send"), 0);
			// It can't have arrived, so the same words from a phone don't settle it
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("phone", "hello", 2000, true)}, true}; };
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList("phone"));
			QCOMPARE(messages->Unsent().size(), 1);
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 1);
		}

		// It timed out, then looking for it was refused: still no reason to send it blindly
		void AnUnsureReplyStaysUnsureUntilItIsFound()
		{
			std::atomic_int answers = 0;
			std::atomic_bool arrived = false;
			service->thread = [&](const std::string &) -> PsnService::Answer<ChatThread> {
				if(answers == 1)
					return FakePsnService::Refuse(Reason::unavailable);
				if(answers == 2)
					return FakePsnService::Refuse(Reason::rate_limited);
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("new", "hello", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &) -> PsnService::Answer<ChatMessage> { arrived = true; return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			answers = 1;
			Send("hello");
			answers = 2;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(Unsent()["failure"].toString(), "slowDown");
			answers = 3;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 1);
			QVERIFY(messages->Unsent().isEmpty());
		}

		// The message shows in the conversation when the reply is tried again, which must not count it as known
		void WhatAnUnsureReplyIsComparedWithStaysAsItWas()
		{
			std::atomic_bool arrived = false, broken = false;
			service->thread = [&](const std::string &before) -> PsnService::Answer<ChatThread> {
				if(broken)
					return FakePsnService::Refuse(Reason::unavailable);
				if(!before.empty())
					return ChatThread{{FakePsnService::Message("new", "hello", 0, true)}, true};
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, false};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("new", "hello", 0, true));
				return thread;
			};
			service->send = [&](const std::string &) -> PsnService::Answer<ChatMessage> { arrived = true; broken = true; return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			Send("hello");
			broken = false;
			messages->loadOlder();
			QTRY_COMPARE(Ids(), QStringList({"new", "a"}));
			QCOMPARE(messages->Unsent().size(), 1);
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), 1);
			QVERIFY(messages->Unsent().isEmpty());
		}

		// The reply being sent is found by its own look, and only there
		void AReadLeavesTheReplyBeingSentAlone()
		{
			std::atomic_bool arrived = false, broken = false;
			service->thread = [&](const std::string &) -> PsnService::Answer<ChatThread> {
				if(broken)
					return FakePsnService::Refuse(Reason::unavailable);
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(arrived)
					thread.messages.push_back(FakePsnService::Message("new", "hello", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::unavailable); };
			Open();
			broken = true;
			Send("hello");
			broken = false;
			service->Hold("send");
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_COMPARE(service->Count("send"), 2);
			arrived = true;
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList({"a", "new"}));
			QCOMPARE(messages->Unsent().size(), 1);
			QVERIFY(messages->IsSending());
			service->LetGo();
			QTRY_VERIFY(!messages->IsSending());
			QVERIFY(messages->Unsent().isEmpty());
		}

		void EarlierMessagesStartFromWhatWasRead()
		{
			service->thread = [](const std::string &before) {
				return before.empty() ? ChatThread{{FakePsnService::Message("a", "1", 9000)}, false} : ChatThread{{FakePsnService::Message("z", "0", 1)}, true};
			};
			Open();
			// By this clock it is from before what was read
			Send("hello");
			QCOMPARE(Ids(), QStringList({"sent", "a"}));
			messages->loadOlder();
			QTRY_COMPARE(service->Count("thread t a"), 1);
			QCOMPARE(service->Count("thread t sent"), 0);
		}

		// The first read failed, as when a conversation with an unsent reply is opened without internet
		void TryingAgainReadsFirstWhenNothingIsLoaded()
		{
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rejected); };
			Open();
			Send("hello");
			messages->close();
			const auto works = service->thread;
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::unavailable); };
			service->send = [](const std::string &text) { return FakePsnService::Message("sent", text, 5000, true); };
			messages->open("g", "t", "x");
			QTRY_COMPARE(messages->ReadFailure(), "unavailable");
			const int id = Unsent()["id"].toInt();
			messages->sendAgain(id);
			QCOMPARE(Unsent()["failure"].toString(), "");
			QTRY_COMPARE(Unsent()["failure"].toString(), "unavailable");
			QCOMPARE(service->Count("send"), 1);
			service->thread = works;
			messages->sendAgain(id);
			messages->sendAgain(id);
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(service->Count("send"), 2);
		}

		// It arrived, but others wrote more than one answer holds before it was looked for
		void AReplyIsLookedForOnEarlierPages_data()
		{
			QTest::addColumn<int>("later");
			QTest::addColumn<bool>("arrives");
			QTest::addColumn<int>("sent");
			QTest::addColumn<QString>("failure");
			QTest::newRow("arrived, a few pages up") << 5 << true << 1 << QString();
			QTest::newRow("never arrived, a few pages up") << 5 << false << 2 << QString();
			QTest::newRow("arrived, too far up") << 30 << true << 1 << "unknown";
			QTest::newRow("never arrived, too far up") << 30 << false << 1 << "unknown";
		}
		void AReplyIsLookedForOnEarlierPages()
		{
			QFETCH(int, later);
			QFETCH(bool, arrives);
			QFETCH(int, sent);
			QFETCH(QString, failure);
			QMutex mutex;
			// The same words from long ago, which the first read didn't hold, say nothing
			std::vector<ChatMessage> all{FakePsnService::Message("old", "ok", 1, true), FakePsnService::Message("a", "1", 2), FakePsnService::Message("b", "2", 3)};
			bool broken = false;
			service->thread = [&](const std::string &before) -> PsnService::Answer<ChatThread> {
				QMutexLocker lock(&mutex);
				if(broken)
					return FakePsnService::Refuse(Reason::unavailable);
				const auto end = before.empty() ? all.end() : std::ranges::find(all, before, &ChatMessage::id);
				const auto begin = end - std::min<ptrdiff_t>(2, end - all.begin());
				return ChatThread{{begin, end}, begin == all.begin()};
			};
			std::atomic_bool answers = false;
			service->send = [&](const std::string &text) -> PsnService::Answer<ChatMessage> {
				QMutexLocker lock(&mutex);
				auto message = FakePsnService::Message("new" + std::to_string(all.size()), text, 100 + static_cast<qint64>(all.size()), true);
				if(answers || arrives)
					all.push_back(message);
				if(answers)
					return message;
				broken = true;
				return FakePsnService::Refuse(Reason::unavailable);
			};
			Open();
			Send("ok");
			{
				QMutexLocker lock(&mutex);
				for(int i = 0; i < later; i++)
					all.push_back(FakePsnService::Message("later" + std::to_string(i), "x", 1000 + i));
				broken = false;
			}
			answers = true;
			const int id = Unsent()["id"].toInt();
			messages->sendAgain(id);
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), sent);
			QCOMPARE(messages->Unsent().isEmpty(), failure.isEmpty());
			if(failure.isEmpty())
				return;
			QCOMPARE(Unsent()["failure"].toString(), failure);
			// The newest page and five before it
			QCOMPARE(service->Count("thread"), 1 + 1 + 6);
			messages->sendAgain(id);
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), sent);
			messages->sendAnyway(id);
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(service->Count("send"), sent + 1);
			QVERIFY(messages->Unsent().isEmpty());
		}

		// One arrived without its id, and no read has shown yet which message it is
		void AMessageThatMayBeTheNamelessReplyIsNotTaken()
		{
			std::atomic_int sent = 0;
			std::atomic_bool there = false;
			service->thread = [&](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "hi", 1)}, true};
				if(there)
					thread.messages.push_back(FakePsnService::Message("s2", "ok", 2000, true));
				return thread;
			};
			service->send = [&](const std::string &text) -> PsnService::Answer<ChatMessage> {
				if(++sent == 1)
					return FakePsnService::Refuse(Reason::unavailable);
				return FakePsnService::Message("", text, 2000, true);
			};
			Open();
			Send("ok");
			Send("ok");
			QTRY_VERIFY(messages->IsReady());
			QCOMPARE(messages->Unsent().size(), 1);
			there = true;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(messages->Unsent().size(), 1);
		}

		// Once it was read, a reply from here is a message like any other
		void AReplyThatWasReadJoinsWhatIsThere()
		{
			std::atomic_int reads = 0;
			service->thread = [&](const std::string &) {
				const auto reply = FakePsnService::Message("sent", "hello", 5000, true);
				switch(++reads)
				{
					case 1: return ChatThread{{FakePsnService::Message("a", "1", 1)}, false};
					case 2: return ChatThread{{FakePsnService::Message("a", "1", 1), reply}, false};
					default: return ChatThread{{reply, FakePsnService::Message("b", "2", 6000)}, false};
				}
			};
			Open();
			Send("hello");
			for(int i = 0; i < 2; i++)
			{
				messages->refreshOpen();
				QTRY_VERIFY(!messages->IsReading());
			}
			QCOMPARE(Ids(), QStringList({"a", "sent", "b"}));
		}

		// A page of one's own replies, which were there already as they were sent from here
		void EarlierRepliesFromHereDontEndTheConversation()
		{
			service->thread = [](const std::string &before) {
				if(before.empty())
					return ChatThread{{FakePsnService::Message("b", "2", 9000)}, false};
				if(before == "b")
					return ChatThread{{FakePsnService::Message("sent", "hello", 5000, true)}, false};
				return ChatThread{{FakePsnService::Message("a", "1", 1)}, true};
			};
			Open();
			Send("hello");
			messages->loadOlder();
			QTRY_VERIFY(!messages->IsReadingOlder());
			QVERIFY(!messages->IsComplete());
			messages->loadOlder();
			QTRY_VERIFY(messages->IsComplete());
			QCOMPARE(Ids(), QStringList({"a", "sent", "b"}));
		}

		void AReplyDoesntHideAGap()
		{
			int reads = 0;
			service->thread = [&](const std::string &before) {
				if(!before.empty())
					return ChatThread{{FakePsnService::Message("b", "2", 2)}, false};
				return ++reads == 1 ? ChatThread{{FakePsnService::Message("a", "1", 1)}, true}
					: ChatThread{{FakePsnService::Message("x", "9", 4000), FakePsnService::Message("sent", "hello", 5000, true)}, false};
			};
			Open();
			Send("hello");
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList({"x", "sent"}));
			QVERIFY(!messages->IsComplete());
			messages->loadOlder();
			QTRY_COMPARE(service->Count("thread t x"), 1);
		}

		void AGapKeepsAReplyNoReadHasBroughtAndDropsOlderAnswers()
		{
			int reads = 0;
			service->thread = [&](const std::string &before) {
				if(!before.empty())
					return ChatThread{{FakePsnService::Message("late", "0", 0)}, true};
				return ++reads == 1 ? ChatThread{{FakePsnService::Message("a", "1", 1)}, false}
					: ChatThread{{FakePsnService::Message("x", "9", 4000)}, false};
			};
			Open();
			Send("hello");
			service->IgnoreStops();
			service->Hold("thread t a");
			messages->loadOlder();
			QTRY_COMPARE(service->Count("thread t a"), 1);
			messages->refreshOpen();
			QTRY_COMPARE(Ids(), QStringList({"x", "sent"}));
			service->LetGo();
			pool.waitForDone();
			QCoreApplication::processEvents();
			QCOMPARE(Ids(), QStringList({"x", "sent"}));
			QVERIFY(!messages->IsComplete());
		}

		void AReplyWithoutAnIdIsReadAgain()
		{
			std::atomic_int sent = 0;
			service->send = [&sent](const std::string &text) { sent++; return FakePsnService::Message("", text, 5000, true); };
			service->thread = [&sent](const std::string &) {
				ChatThread thread{{FakePsnService::Message("a", "1", 1)}, true};
				for(int i = 1; i <= sent; i++)
					thread.messages.push_back(FakePsnService::Message("s" + std::to_string(i), "same", 10 + i, true));
				return thread;
			};
			Open();
			service->Hold("thread");
			Send("same");
			QVERIFY(!messages->IsReady());
			service->LetGo();
			QTRY_VERIFY(messages->IsReady());
			QCOMPARE(Ids(), QStringList({"a", "s1"}));
			Send("same");
			QTRY_COMPARE(Ids(), QStringList({"a", "s1", "s2"}));
		}

		void AReplyOutlivesItsClosedConversation()
		{
			service->conversations = [] { return std::vector{Conversation{.group_id = "g", .thread_id = "t"}}; };
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rejected); };
			messages->refresh();
			QTRY_VERIFY(messages->IsListed());
			Open();
			service->Hold("send");
			messages->SetDraft("hello");
			messages->send();
			messages->SetDraft("more");
			messages->close();
			QVERIFY(messages->Draft().isEmpty());
			Open("other");
			QVERIFY(messages->Unsent().isEmpty());
			QVERIFY(messages->IsReady());
			service->LetGo();
			QTRY_VERIFY(messages->Conversations()[0].toMap()["unsent"].toBool());
			QVERIFY(messages->Unsent().isEmpty());
			Open();
			QCOMPARE(messages->Draft(), "more");
			QCOMPARE(Unsent()["text"].toString(), "hello");
			QCOMPARE(Unsent()["failure"].toString(), "refused");
		}

		void ReadingIsToldAndOutlastsWhatTheListKnows()
		{
			service->conversations = [] {
				Conversation conversation{.group_id = "g", .thread_id = "t", .unread = true};
				conversation.latest = FakePsnService::Message("a", "", 1);
				return std::vector{conversation};
			};
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("a", "1", 1)}, true}; };
			const auto unread = [this] { return messages->Conversations()[0].toMap()["unread"].toBool(); };
			messages->refresh();
			QTRY_VERIFY(messages->IsListed());
			QVERIFY(unread());
			service->Hold("read");
			messages->open("g", "t", "x");
			QSignalSpy told(messages.get(), &PsnMessages::conversationsChanged);
			QTRY_VERIFY(messages->IsLoaded());
			QVERIFY(!unread());
			QVERIFY(told.count() > 0);
			// Closing reads the list again, which doesn't know of the mark that is still on its way
			QTRY_COMPARE(service->Count("read a"), 1);
			messages->close();
			QTRY_COMPARE(service->Count("conversations"), 2);
			QTRY_VERIFY(!messages->IsListing());
			QVERIFY(!unread());
			QCOMPARE(service->Stopped("read a"), 0);
			service->LetGo();
			pool.waitForDone();
			QCOMPARE(service->Count("read a"), 1);
		}

		void AFailedReadMarkIsTriedAgain()
		{
			service->conversations = [] {
				Conversation conversation{.group_id = "g", .thread_id = "t", .unread = true};
				conversation.latest = FakePsnService::Message("a", "", 1);
				return std::vector{conversation};
			};
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("a", "1", 1)}, true}; };
			std::atomic_bool works = false;
			service->mark = [&works]() -> PsnService::Answer<void> {
				if(!works)
					return FakePsnService::Refuse(Reason::unavailable);
				return {};
			};
			messages->refresh();
			QTRY_VERIFY(messages->IsListed());
			Open();
			QTRY_COMPARE(service->Count("read a"), 1);
			pool.waitForDone();
			QCoreApplication::processEvents();
			messages->close();
			// Nobody else knows it was read, so it shows as PlayStation Network has it
			QTRY_VERIFY(!messages->IsListing());
			QVERIFY(messages->Conversations()[0].toMap()["unread"].toBool());
			works = true;
			Open();
			QTRY_COMPARE(service->Count("read a"), 2);
			messages->refreshOpen();
			QTRY_VERIFY(!messages->IsReading());
			pool.waitForDone();
			QCOMPARE(service->Count("read a"), 2);
		}

		void TooLongOrEmptyIsNotSent()
		{
			Open();
			messages->SetDraft("   ");
			QVERIFY(!messages->CanSend());
			messages->SetDraft(QString(PsnMessages::LongestText() + 1, 'x'));
			QVERIFY(!messages->CanSend());
			messages->SetDraft(QString(PsnMessages::LongestText(), 'x'));
			QVERIFY(messages->CanSend());
		}

		void SigningOutDropsEverythingAndLateAnswers_data()
		{
			QTest::addColumn<bool>("deaf");
			QTest::newRow("stopped") << false;
			QTest::newRow("answering late") << true;
		}
		void SigningOutDropsEverythingAndLateAnswers()
		{
			QFETCH(bool, deaf);
			if(deaf)
				service->IgnoreStops();
			service->conversations = [] { return std::vector{Conversation{.group_id = "g", .thread_id = "t", .name = "Squad"}}; };
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("a", "1", 1)}, false}; };
			messages->refresh();
			Open();
			QTRY_VERIFY(messages->IsListed());
			messages->SetDraft("hello");
			for(const char *call : {"send", "conversations", "thread"})
				service->Hold(call);
			const int reads = service->Count("thread");
			messages->send();
			messages->SetDraft("more");
			messages->refresh();
			messages->refreshOpen();
			messages->loadOlder();
			QTRY_COMPARE(service->Count("send"), 1);
			QTRY_COMPARE(service->Count("conversations"), 2);
			QTRY_COMPARE(service->Count("thread"), reads + 2);
			messages->SetService(nullptr);
			const auto gone = [this] {
				return messages->Conversations().isEmpty() && messages->OpenKey().isEmpty() && Ids().isEmpty() && messages->Unsent().isEmpty()
					&& messages->Draft().isEmpty() && messages->Title().isEmpty() && !messages->IsListed() && !messages->IsListing();
			};
			QVERIFY(gone());
			QVERIFY(!messages->IsAvailable());
			// The next account is in before the answers for this one
			messages->SetService(std::make_shared<FakePsnService>());
			service->LetGo();
			pool.waitForDone();
			QCoreApplication::processEvents();
			QVERIFY(gone());
			Open();
			QVERIFY(messages->Draft().isEmpty());
			QVERIFY(messages->Unsent().isEmpty());
			QVERIFY(Ids().isEmpty());
		}

		void ANewerReadReplacesALateOne()
		{
			Open();
			service->IgnoreStops();
			service->Hold("thread t");
			messages->refreshOpen();
			QTRY_COMPARE(service->Count("thread t"), 2);
			Open("other");
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("a", "1", 1)}, true}; };
			service->LetGo();
			pool.waitForDone();
			QCoreApplication::processEvents();
			QVERIFY(Ids().isEmpty());
		}

		void AnArrivalWaitingIsDroppedWithItsAccount()
		{
			Start({.apart_ms = 100, .burst = 100, .refill_ms = 1000000, .pause_ms = 200, .longest_pause_ms = 400, .settle_ms = 0});
			messages->SetListShown(true);
			Open();
			messages->Arrived("g", "t");
			QTRY_COMPARE(service->Count("thread"), 2);
			QTRY_VERIFY(!messages->IsReading() && messages->IsListed());
			const int lists = service->Count("conversations");
			messages->Arrived("g", "t");
			messages->Arrived("g", "other");
			const auto next = std::make_shared<FakePsnService>();
			messages->SetService(next);
			messages->open("g", "t", "x");
			QTRY_VERIFY(!messages->IsReading());
			QTest::qWait(200);
			QCOMPARE(next->Count("thread"), 1);
			QCOMPARE(next->Count("conversations"), 0);
			QCOMPARE(service->Count("thread"), 2);
			QCOMPARE(service->Count("conversations"), lists);
		}

		void GoingAwayWhileACallRunsIsSafe()
		{
			service->IgnoreStops();
			service->Hold("thread");
			messages->open("g", "t", "x");
			QTRY_COMPARE(service->Count("thread"), 1);
			messages.reset();
			service->LetGo();
			pool.waitForDone();
			QCoreApplication::processEvents();
		}

		void ABurstOfArrivalsIsReadTogether()
		{
			Open();
			messages->refresh();
			QTRY_VERIFY(messages->IsListed());
			const int reads = service->Count("thread");
			for(int i = 0; i < 20; i++)
				QVERIFY(messages->Arrived("g", "t"));
			QVERIFY(!messages->Arrived("g", "other"));
			QTRY_COMPARE(service->Count("thread"), reads + 1);
			for(int i = 0; i < 20; i++)
				messages->Arrived("g", "t");
			QTRY_COMPARE(service->Count("thread"), reads + 2);
			QTest::qWait(60);
			QCOMPARE(service->Count("thread"), reads + 2);
			// Nobody looks at the list, so it waits until someone does
			QCOMPARE(service->Count("conversations"), 1);
			messages->SetListShown(true);
			QTRY_COMPARE(service->Count("conversations"), 2);
			messages->Arrived("g", "other");
			QTRY_COMPARE(service->Count("conversations"), 3);
		}

		void ABusyConversationIsReadLessOften()
		{
			Start({.apart_ms = 1, .burst = 3, .refill_ms = 400, .pause_ms = 200, .longest_pause_ms = 400, .settle_ms = 0});
			Open();
			QElapsedTimer passed;
			passed.start();
			while(passed.elapsed() < 250)
			{
				messages->Arrived("g", "t");
				QTest::qWait(2);
			}
			QVERIFY2(service->Count("thread") <= 5, qPrintable(QString::number(service->Count("thread"))));
			QVERIFY(service->Count("thread") >= 3);
			// The last one isn't forgotten
			const int reads = service->Count("thread");
			QTRY_VERIFY(service->Count("thread") > reads);
		}

		void AskedToSlowDownItWaitsLongerEachTime()
		{
			Open();
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::rate_limited); };
			QElapsedTimer passed;
			messages->Arrived("g", "t");
			QTRY_COMPARE(messages->ReadFailure(), "slowDown");
			// What couldn't be read is tried again by itself
			passed.start();
			QTRY_COMPARE(service->Count("thread"), 3);
			QVERIFY(passed.elapsed() >= 150);
			QTRY_VERIFY(!messages->IsReading());
			passed.start();
			QTRY_COMPARE(service->Count("thread"), 4);
			QVERIFY(passed.elapsed() >= 350);
		}

		// It was about to read when another answer asked to slow down
		void ATimerSetBeforeThePauseWaitsToo()
		{
			Start({.apart_ms = 100, .burst = 100, .refill_ms = 1000000, .pause_ms = 600, .longest_pause_ms = 600});
			Open();
			messages->Arrived("g", "t");
			QTRY_COMPARE(service->Count("thread"), 2);
			messages->Arrived("g", "t");
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::rate_limited); };
			messages->refreshOpen();
			QTRY_COMPARE(messages->ReadFailure(), "slowDown");
			QTest::qWait(300);
			QCOMPARE(service->Count("thread"), 3);
			QTRY_COMPARE(service->Count("thread"), 4);
		}

		void AReadThatWorksEndsThePause()
		{
			Start({.apart_ms = 20, .burst = 100, .refill_ms = 1000000, .pause_ms = 60000, .longest_pause_ms = 90000});
			std::atomic_bool slow = false;
			service->thread = [&](const std::string &) -> PsnService::Answer<ChatThread> {
				if(slow)
					return FakePsnService::Refuse(Reason::rate_limited);
				return ChatThread{};
			};
			Open();
			slow = true;
			messages->Arrived("g", "t");
			QTRY_COMPARE(messages->ReadFailure(), "slowDown");
			messages->Arrived("g", "t");
			slow = false;
			messages->refreshOpen();
			QTRY_VERIFY(!messages->IsReading());
			const int reads = service->Count("thread");
			messages->Arrived("g", "t");
			QTRY_COMPARE(service->Count("thread"), reads + 1);
		}

		void ThePauseOfOneAccountIsNotForTheNext()
		{
			Start({.apart_ms = 1, .burst = 100, .refill_ms = 1000000, .pause_ms = 60000, .longest_pause_ms = 90000});
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::rate_limited); };
			Open();
			QCOMPARE(messages->ReadFailure(), "slowDown");
			service = std::make_shared<FakePsnService>();
			// Nothing works for the next one either, as what works ends a pause too
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::unavailable); };
			messages->SetService(service);
			Open();
			QCOMPARE(messages->ReadFailure(), "unavailable");
			messages->Arrived("g", "t");
			QTRY_COMPARE(service->Count("thread"), 2);
		}

		void ReadsNoFasterThanThePace()
		{
			Start({.apart_ms = 10, .burst = 2, .refill_ms = 200, .pause_ms = 200, .longest_pause_ms = 400, .settle_ms = 0});
			Open();
			QElapsedTimer passed;
			passed.start();
			while(passed.elapsed() < 1100)
			{
				messages->Arrived("g", "t");
				QTest::qWait(3);
			}
			// Two at once, and then one each time the 200 ms pass
			const int reads = service->Count("thread") - 1;
			QVERIFY2(reads >= 4 && reads <= 8, qPrintable(QString::number(reads)));
		}

		void AnArrivalDuringAListingIsListedWhenShown()
		{
			messages->refresh();
			QTRY_VERIFY(messages->IsListed());
			service->Hold("conversations");
			messages->refresh();
			messages->Arrived("g", "other");
			messages->SetListShown(true);
			QTRY_COMPARE(service->Count("conversations"), 2);
			service->LetGo();
			QTRY_COMPARE(service->Count("conversations"), 3);
		}

		void ClosingDuringAPauseListsAfterwards()
		{
			messages->SetListShown(true);
			QTRY_VERIFY(messages->IsListed());
			Open();
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::rate_limited); };
			messages->refreshOpen();
			QTRY_COMPARE(messages->ReadFailure(), "slowDown");
			messages->close();
			QCOMPARE(service->Count("conversations"), 1);
			QTRY_COMPARE(service->Count("conversations"), 2);
		}

		void NothingIsReadDuringAStream()
		{
			Open();
			messages->SetStreaming(true);
			messages->SetListShown(true);
			QTRY_VERIFY(messages->IsListed());
			messages->Arrived("g", "t");
			messages->Arrived("g", "other");
			QTest::qWait(80);
			QCOMPARE(service->Count("thread"), 1);
			QCOMPARE(service->Count("conversations"), 1);
			messages->SetStreaming(false);
			QTRY_COMPARE(service->Count("thread"), 2);
			QTRY_COMPARE(service->Count("conversations"), 2);
		}

		void SeveralWritersNameTheConversation()
		{
			service->thread = [](const std::string &) {
				return ChatThread{{FakePsnService::Message("a", "1", 1, false, "one"), FakePsnService::Message("b", "2", 2, false, "two")}, true};
			};
			Open();
			QVERIFY(messages->Title().contains("one") && messages->Title().contains("two"));
		}

		void WhatCantBeShownHasNoText()
		{
			service->thread = [](const std::string &) {
				auto picture = FakePsnService::Message("a", "", 1);
				picture.kind = ChatMessage::Kind::other;
				return ChatThread{{picture}, true};
			};
			Open();
			auto *model = messages->Messages();
			QVERIFY(!model->data(model->index(0), ChatMessagesModel::IsTextRole).toBool());
		}

		void LinksAreSpelledOut()
		{
			QCOMPARE(LinksIn("see https://example.com/a_(b), or (http://example.org)."), QStringList({"https://example.com/a_(b)", "http://example.org"}));
			QCOMPARE(LinksIn("https://ex\u0430mple.com"), QStringList("https://xn--exmple-4nf.com"));
			QVERIFY(LinksIn("https://bank.example@evil.example/ javascript:alert(1) file:///etc/passwd www.example.com").isEmpty());
			QCOMPARE(LinksIn(QString("https://example.com ").repeated(50)).size(), 1);
			QString many;
			for(int i = 0; i < 9; i++)
				many += QString("https://example.com/%1 ").arg(i);
			QCOMPARE(LinksIn(many).size(), 5);
		}

		void NamesStayOnOneLineInTheirOwnDirection()
		{
			QCOMPARE(PsnName("a\n\nb\u202Egnp"), "a b gnp");
			QCOMPARE(PsnName("\u05d0\u05d1"), QString::fromUtf8("\u05d0\u05d1"));
		}

		// A reply, or two, that couldn't be sent in a conversation that can't be read now
		void FailUnread(int replies)
		{
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rejected); };
			Open();
			for(int i = 0; i < replies; i++)
				Send(QString::number(i));
			messages->close();
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::unavailable); };
			messages->open("g", "t", "x");
			QTRY_COMPARE(messages->ReadFailure(), "unavailable");
		}

		// However the wait for the conversation ends, a reply has its buttons again
		void WaitingForTheConversationLeavesNothingStuck()
		{
			FailUnread(2);
			const auto failure = [this](int at) { return messages->Unsent()[at].toMap()["failure"].toString(); };
			const auto id = [this](int at) { return messages->Unsent()[at].toMap()["id"].toInt(); };
			service->Hold("thread");
			messages->sendAgain(id(0));
			QVERIFY(failure(0).isEmpty());
			QVERIFY(messages->Unsent()[0].toMap()["sending"].toBool());
			messages->sendAgain(id(1));
			// Neither makes the other forgotten
			QVERIFY(failure(0).isEmpty());
			QVERIFY(failure(1).isEmpty());
			messages->close();
			messages->open("g", "t", "x");
			QVERIFY(!failure(0).isEmpty());
			QVERIFY(!failure(1).isEmpty());
			service->LetGo();
			QTRY_COMPARE(messages->ReadFailure(), "unavailable");
			messages->sendAgain(id(0));
			QTRY_VERIFY(!failure(0).isEmpty());
		}

		// Wanted again, but not any more by the time the conversation can be read
		void AReplyWantedOnceMoreIsSentOnceAtMost_data()
		{
			QTest::addColumn<QString>("then");
			QTest::addColumn<int>("sent");
			for(const char *then : {"close", "other", "discard", "fail"})
				QTest::newRow(then) << then << 0;
			for(const char *then : {"nothing", "twice", "renew", "reread"})
				QTest::newRow(then) << then << 1;
		}
		void AReplyWantedOnceMoreIsSentOnceAtMost()
		{
			QFETCH(QString, then);
			const auto works = service->thread;
			FailUnread(1);
			const int before = service->Count("send");
			const int id = messages->Unsent()[0].toMap()["id"].toInt();
			service->Hold("thread");
			messages->sendAgain(id);
			if(then == "close" || then == "other")
				messages->close();
			else if(then == "discard")
				messages->discard(id);
			else if(then == "twice")
				messages->sendAgain(id);
			else if(then == "renew")
				messages->RenewService(service);
			else if(then == "reread")
				messages->refreshOpen();
			else if(then == "fail")
			{
				service->LetGo();
				QTRY_COMPARE(messages->ReadFailure(), "unavailable");
			}
			service->thread = works;
			service->LetGo();
			if(then == "close" || then == "fail")
				messages->open("g", "t", "x");
			else if(then == "other")
				messages->open("g", "u", "x");
			QTRY_VERIFY(messages->IsReady());
			// Nor at any later read
			for(int i = 0; i < 2; i++)
			{
				const int read = service->Count("thread");
				messages->refreshOpen();
				QTRY_VERIFY(service->Count("thread") > read && messages->IsReady());
			}
			QTEST(service->Count("send") - before, "sent");
		}

		// What was asked with the old sign-in is asked again with the new one
		void ARenewedSignInDoesntHearTheOldOne()
		{
			service->thread = [](const std::string &) -> PsnService::Answer<ChatThread> { return FakePsnService::Refuse(Reason::sign_in_expired); };
			service->conversations = []() -> PsnService::Answer<std::vector<FakePsnService::Conversation>> { return FakePsnService::Refuse(Reason::sign_in_expired); };
			service->IgnoreStops();
			service->Hold("thread");
			service->Hold("conversations");
			messages->SetListShown(true);
			messages->open("g", "t", "x");
			QTRY_VERIFY(service->Count("thread") == 1 && service->Count("conversations") == 1);
			const auto fresh = std::make_shared<FakePsnService>();
			messages->RenewService(fresh);
			service->LetGo();
			QTRY_VERIFY(messages->IsReady());
			QTRY_COMPARE(fresh->Count("conversations"), 1);
			QTest::qWait(50);
			QVERIFY(messages->ReadFailure().isEmpty());
			QVERIFY(messages->ListFailure().isEmpty());
		}

	private:
		// A conversation read four messages at a time, where each reply goes as it is told
		struct World
		{
			QMutex mutex;
			std::vector<ChatMessage> all;
			// ok, noid: arrives without saying its id, late: arrives without an answer, lost: never arrives
			QString next = "ok";
			bool dead = false;
			void Write(const std::string &text, bool from_user = false)
			{
				all.push_back(FakePsnService::Message("m" + std::to_string(100 + all.size()), text, 1 + static_cast<qint64>(all.size()), from_user));
			}
			qint64 Own() { QMutexLocker lock(&mutex); return std::ranges::count_if(all, &ChatMessage::from_user); }
		};
		std::shared_ptr<World> MakeWorld(const std::vector<std::string> &there = {"hi"})
		{
			const auto world = std::make_shared<World>();
			for(const auto &text : there)
				world->Write(text);
			service->thread = [world](const std::string &before) -> PsnService::Answer<ChatThread> {
				QMutexLocker lock(&world->mutex);
				if(world->dead)
					return FakePsnService::Refuse(Reason::unavailable);
				const auto &all = world->all;
				const auto end = before.empty() ? all.end() : std::ranges::find(all, before, &ChatMessage::id);
				const auto begin = end - std::min<ptrdiff_t>(4, end - all.begin());
				return ChatThread{{begin, end}, begin == all.begin()};
			};
			service->send = [world](const std::string &text) -> PsnService::Answer<ChatMessage> {
				QMutexLocker lock(&world->mutex);
				world->dead = world->next != "ok";
				if(world->next != "lost")
					world->Write(text, true);
				if(world->next == "lost" || world->next == "late")
					return FakePsnService::Refuse(Reason::unavailable);
				auto message = world->all.back();
				if(world->next == "noid")
					message.id.clear();
				return message;
			};
			return world;
		}
		// Says "ok", and then the friend writes some
		void Say(World &world, const QString &goes, int then = 0)
		{
			{
				QMutexLocker lock(&world.mutex);
				world.next = goes;
				world.dead = false;
			}
			if(!messages->IsReady())
				messages->refreshOpen();
			QTRY_VERIFY(messages->IsReady());
			messages->SetDraft("ok");
			messages->send();
			QTRY_VERIFY(!messages->IsSending() && !messages->IsReading());
			QMutexLocker lock(&world.mutex);
			while(then-- > 0)
				world.Write("x");
		}
		// When a reply went out last
		struct Went
		{
			QElapsedTimer clock;
			std::atomic<qint64> last = 0;
		};
		std::shared_ptr<Went> NoteSends()
		{
			const auto went = std::make_shared<Went>();
			went->clock.start();
			service->noted = [went](const QString &call) {
				if(call.startsWith("send"))
					went->last = went->clock.elapsed();
			};
			return went;
		}
		// Tries again until each is sent or the person is asked
		void TryAgain(World &world)
		{
			{
				QMutexLocker lock(&world.mutex);
				world.next = "ok";
				world.dead = false;
			}
			messages->refreshOpen();
			QTRY_VERIFY(messages->IsReady());
			for(int tries = 0; tries < 3; tries++)
			{
				for(const auto &reply : messages->Unsent())
				{
					messages->sendAgain(reply.toMap()["id"].toInt());
					QTRY_VERIFY(messages->IsReady());
				}
			}
		}

	private slots:
		void RepliesWithTheSameWordsAreNeverTwiceNorStuck_data()
		{
			QTest::addColumn<QStringList>("goes");
			QTest::addColumn<int>("most");
			// How each one goes, with how many messages come after it
			QTest::newRow("lost, then without an id") << QStringList{"lost 0", "noid 6"} << 2;
			QTest::newRow("without an id, then late") << QStringList{"noid 6", "late 0"} << 2;
			QTest::newRow("late around one without an id") << QStringList{"late 0", "noid 0", "late 3"} << 3;
			QTest::newRow("late and lost") << QStringList{"late 5", "lost 2"} << 2;
		}
		void RepliesWithTheSameWordsAreNeverTwiceNorStuck()
		{
			QFETCH(QStringList, goes);
			QFETCH(int, most);
			const auto world = MakeWorld();
			Open();
			for(const auto &one : goes)
			{
				Say(*world, one.section(' ', 0, 0), one.section(' ', 1).toInt());
				if(QTest::currentTestFailed())
					return;
			}
			TryAgain(*world);
			QVERIFY(world->Own() <= most);
			QVERIFY(world->Own() + messages->Unsent().size() >= most);
			for(const auto &left : messages->Unsent())
				QCOMPARE(left.toMap()["failure"].toString(), "unknown");
			// What the person decides then is done
			for(int tries = 0; tries < 5 && !messages->Unsent().isEmpty(); tries++)
			{
				const int id = messages->Unsent()[0].toMap()["id"].toInt();
				if(world->Own() + messages->Unsent().size() > most)
					messages->discard(id);
				else
					messages->sendAnyway(id);
				QTRY_VERIFY(messages->IsReady());
			}
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), most);
		}

		// A discarded one may be there, and isn't another one with the same words then
		void ADiscardedReplyIsntTakenForAnother()
		{
			const auto world = MakeWorld();
			Open();
			Say(*world, "late");
			Say(*world, "lost");
			messages->discard(messages->Unsent()[0].toMap()["id"].toInt());
			TryAgain(*world);
			QCOMPARE(messages->Unsent().size(), 1);
			QCOMPARE(Unsent()["failure"].toString(), "unknown");
		}

		// The same words from long ago, which come in with the page that goes back to before the reply
		void OldWordsAreNotTheReply()
		{
			const auto world = MakeWorld({"a", "b", "c", "d", "e"});
			world->all[1] = FakePsnService::Message("m101", "ok", 2, true);
			service->thread = [world, inner = service->thread, first = std::make_shared<bool>(true)](const std::string &before) {
				auto read = inner(before);
				// The first read shows less than the later ones
				if(read && std::exchange(*first, false))
					read->messages.erase(read->messages.begin(), read->messages.begin() + 2);
				return read;
			};
			Open();
			QCOMPARE(messages->Messages()->rowCount(), 2);
			Say(*world, "lost");
			QCOMPARE(messages->Unsent().size(), 1);
			TryAgain(*world);
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 2);
		}

		// What was sent from a phone before the reply was read just before sending it
		void WhatWasReadBeforeSendingIsNotTheReply()
		{
			Start({.trust_ms = -1, .settle_ms = 0});
			const auto world = MakeWorld();
			Open();
			{
				QMutexLocker lock(&world->mutex);
				world->Write("ok", true);
			}
			Send("ok");
			QVERIFY(messages->Unsent().isEmpty());
			{
				QMutexLocker lock(&world->mutex);
				world->Write("ok", true);
				world->next = "lost";
			}
			Send("ok");
			QCOMPARE(messages->Unsent().size(), 1);
			TryAgain(*world);
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 4);
		}

		// A conversation that was empty, so only its beginning says the reply isn't there
		void TheBeginningReachesBackFarEnough()
		{
			const auto world = MakeWorld({});
			Open();
			Say(*world, "lost", 1);
			TryAgain(*world);
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}

		// Leaving while a reply is looked for leaves it as it was
		void LeavingWhileLookingSendsNothing_data()
		{
			QTest::addColumn<QString>("how");
			for(const char *how : {"close", "other", "signOut"})
				QTest::newRow(how) << how;
		}
		void LeavingWhileLookingSendsNothing()
		{
			QFETCH(QString, how);
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost", 6);
			{
				QMutexLocker lock(&world->mutex);
				world->dead = false;
				world->next = "ok";
			}
			messages->refreshOpen();
			QTRY_VERIFY(messages->IsReady());
			const int reads = service->Count("thread");
			service->IgnoreStops();
			service->Hold("thread");
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(service->Count("thread") > reads);
			if(how == "close")
				messages->close();
			else if(how == "other")
				messages->open("g", "u", "x");
			else
				messages->SetService(nullptr);
			service->LetGo();
			pool.waitForDone();
			QCOMPARE(service->Count("send"), 1);
			if(how == "signOut")
				return;
			messages->open("g", "t", "x");
			QCOMPARE(Unsent()["failure"].toString(), "unavailable");
			QTRY_VERIFY(messages->IsReady());
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}

		// Asked for while another reply is on its way, it goes out after that one
		void OneAfterTheOther()
		{
			const auto world = MakeWorld();
			Open();
			Say(*world, "late", 40);
			TryAgain(*world);
			QCOMPARE(Unsent()["failure"].toString(), "unknown");
			const int id = Unsent()["id"].toInt();
			service->Hold("send");
			messages->SetDraft("new");
			messages->send();
			messages->sendAnyway(id);
			QVERIFY(messages->Unsent()[0].toMap()["sending"].toBool());
			messages->sendAnyway(id);
			service->LetGo();
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(service->Count("send t ok"), 2);
			QCOMPARE(service->Count("send t new"), 1);
		}

		// What PlayStation Network answers lacks a message for a while
		void AReplyThatIsSeenLateIsntSentTwice()
		{
			Start({.settle_ms = 300});
			const auto world = MakeWorld();
			std::atomic_bool seen = false;
			service->thread = [inner = service->thread, &seen](const std::string &before) {
				auto answer = inner(before);
				if(answer && !seen)
					std::erase_if(answer->messages, [](const auto &message) { return message.from_user; });
				return answer;
			};
			Open();
			Say(*world, "late");
			{
				QMutexLocker lock(&world->mutex);
				world->next = "ok";
				world->dead = false;
			}
			messages->sendAgain(Unsent()["id"].toInt());
			QVERIFY(Unsent()["sending"].toBool());
			QVERIFY(Unsent()["failure"].toString().isEmpty());
			// Another one can go meanwhile
			messages->SetDraft("new");
			messages->send();
			QTRY_COMPARE(service->Count("send t new"), 1);
			QTest::qWait(100);
			QCOMPARE(service->Count("send t ok"), 1);
			seen = true;
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(service->Count("send t ok"), 1);
		}

		void AReplyThatIsStillMissingGoesOut()
		{
			Start({.settle_ms = 200});
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			{
				QMutexLocker lock(&world->mutex);
				world->next = "ok";
				world->dead = false;
			}
			messages->sendAgain(Unsent()["id"].toInt());
			QTest::qWait(50);
			QCOMPARE(service->Count("send"), 1);
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}

		void LeavingOrDiscardingWhileItWaitsSendsNothing()
		{
			Start({.settle_ms = 150});
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			{
				QMutexLocker lock(&world->mutex);
				world->next = "ok";
				world->dead = false;
			}
			messages->sendAgain(Unsent()["id"].toInt());
			messages->close();
			Open();
			QCOMPARE(Unsent()["failure"].toString(), "unavailable");
			QVERIFY(!Unsent()["sending"].toBool());
			messages->sendAgain(Unsent()["id"].toInt());
			messages->discard(Unsent()["id"].toInt());
			QTest::qWait(250);
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(service->Count("send"), 1);
		}

		// Refused, or never on its way, there is nothing to wait for
		void AReplyThatDidntGoOutDoesntWait_data()
		{
			QTest::addColumn<bool>("read");
			QTest::newRow("refused") << false;
			QTest::newRow("not read") << true;
		}
		void AReplyThatDidntGoOutDoesntWait()
		{
			QFETCH(bool, read);
			Start({.trust_ms = read ? -1 : 100000, .settle_ms = 100000});
			const auto world = MakeWorld();
			Open();
			const auto send = service->send;
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rejected); };
			world->dead = read;
			Send("ok");
			QCOMPARE(Unsent()["failure"].toString(), read ? "unavailable" : "refused");
			QCOMPARE(service->Count("send"), read ? 0 : 1);
			{
				QMutexLocker lock(&world->mutex);
				world->dead = false;
			}
			service->send = send;
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}

		void SeveralWantedAgainAllGo()
		{
			const auto world = MakeWorld();
			Open();
			world->dead = true;
			service->send = [inner = service->send, world](const std::string &text) -> PsnService::Answer<ChatMessage> {
				{
					QMutexLocker lock(&world->mutex);
					if(world->dead)
						return FakePsnService::Refuse(Reason::unavailable);
				}
				return inner(text);
			};
			for(const char *text : {"one", "two", "three"})
				Send(text);
			QCOMPARE(messages->Unsent().size(), 3);
			{
				QMutexLocker lock(&world->mutex);
				world->dead = false;
			}
			for(const auto &reply : messages->Unsent())
				messages->sendAgain(reply.toMap()["id"].toInt());
			for(const auto &reply : messages->Unsent())
				QVERIFY(reply.toMap()["sending"].toBool());
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 3);
			QCOMPARE(QString::fromStdString(world->all.back().text), "three");
		}

		// What was read right before sending is where looking for the reply ends
		void ALotMayBeWrittenBeforeSending()
		{
			Start({.trust_ms = -1, .settle_ms = 0});
			const auto world = MakeWorld();
			Open();
			{
				QMutexLocker lock(&world->mutex);
				for(int i = 0; i < 60; i++)
					world->Write("x");
				world->next = "lost";
			}
			Send("ok");
			{
				QMutexLocker lock(&world->mutex);
				world->next = "ok";
				world->dead = false;
			}
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending());
			QCOMPARE(Unsent()["failure"].toString(), QString());
			QCOMPARE(world->Own(), 1);
		}

		// The first one may still turn up, and isn't the second then
		void OneSentAnywayIsAnotherMessage()
		{
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			world->dead = false;
			world->next = "lost";
			messages->sendAnyway(Unsent()["id"].toInt());
			QTRY_COMPARE(service->Count("send"), 2);
			QTRY_VERIFY(!messages->IsSending());
			{
				QMutexLocker lock(&world->mutex);
				world->dead = false;
				world->Write("ok", true);
			}
			messages->refreshOpen();
			QTRY_COMPARE(messages->Messages()->rowCount(), 2);
			QCOMPARE(messages->Unsent().size(), 1);
		}

		void OlderMessagesAreAskedForAgainWithARenewedSignIn()
		{
			MakeWorld({"1", "2", "3", "4", "5", "6"});
			Open();
			service->IgnoreStops();
			service->Hold("thread");
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("old", "old", 1)}, true}; };
			const int reads = service->Count("thread");
			messages->loadOlder();
			QTRY_VERIFY(service->Count("thread") > reads);
			const auto renewed = std::make_shared<FakePsnService>();
			renewed->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("new", "new", 1)}, true}; };
			messages->RenewService(renewed);
			QTRY_VERIFY(!messages->IsReadingOlder());
			service->LetGo();
			pool.waitForDone();
			QTest::qWait(20);
			QVERIFY(Ids().contains("new"));
			QVERIFY(!Ids().contains("old"));
		}

		// Signing out drops the call without asking what it does
		void SigningOutWhileLookingSendsNothing()
		{
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			world->dead = false;
			world->next = "ok";
			service->IgnoreStops();
			const int reads = service->Count("thread");
			service->Hold("thread");
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(service->Count("thread") > reads);
			messages->SetService(std::make_shared<FakePsnService>());
			service->LetGo();
			pool.waitForDone();
			QCOMPARE(service->Count("send"), 1);
		}

		// One that went out again before its conversation was left is through once its answer comes
		void LeavingOnceItWentOutHearsTheAnswer()
		{
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			world->dead = false;
			world->next = "ok";
			service->Hold("send");
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_COMPARE(service->Count("send"), 2);
			messages->close();
			service->LetGo();
			pool.waitForDone();
			QTest::qWait(20);
			service->thread = [](const std::string &) { return ChatThread{{FakePsnService::Message("m100", "hi", 1)}, true}; };
			Open();
			QVERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}

		// One waits for time to pass while the conversation can't be read for another
		void AFailedReadDoesntForgetOneThatWaits()
		{
			Start({.settle_ms = 250});
			const auto world = MakeWorld();
			const auto send = service->send;
			Open();
			Say(*world, "lost");
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rejected); };
			world->dead = false;
			messages->refreshOpen();
			QTRY_VERIFY(messages->IsReady());
			Send("other");
			service->send = send;
			messages->close();
			world->dead = true;
			messages->open("g", "t", "x");
			QTRY_COMPARE(messages->ReadFailure(), "unavailable");
			messages->sendAgain(Unsent(0)["id"].toInt());
			messages->sendAgain(Unsent(1)["id"].toInt());
			QTRY_COMPARE(Unsent(1)["failure"].toString(), "unavailable");
			QVERIFY(Unsent(0)["sending"].toBool());
			{
				QMutexLocker lock(&world->mutex);
				world->dead = false;
				world->next = "ok";
			}
			QTRY_COMPARE(messages->Unsent().size(), 1);
			QCOMPARE(Unsent(0)["text"].toString(), "other");
			QCOMPARE(world->Own(), 1);
		}

		void ASignInThatRunsOutStopsLooking()
		{
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			world->dead = false;
			world->next = "ok";
			service->IgnoreStops();
			const int reads = service->Count("thread");
			service->Hold("thread");
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(service->Count("thread") > reads);
			messages->SetAside();
			messages->SetService(nullptr);
			service->LetGo();
			pool.waitForDone();
			QCOMPARE(service->Count("send"), 1);
			messages->SetService(service);
			messages->TakeBack();
			Open();
			QCOMPARE(Unsent()["failure"].toString(), "unavailable");
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}

		// These measure that enough time passes, so a slow computer makes no difference
		void OneOnItsWayAsTheSignInRunsOutWaits()
		{
			static constexpr int SETTLE = 300;
			Start({.settle_ms = SETTLE});
			const auto world = MakeWorld();
			const auto went = NoteSends();
			Open();
			// Long after the start, as a time that was never noted is as long ago
			QTest::qWait(SETTLE);
			service->IgnoreStops();
			service->Hold("send");
			world->next = "lost";
			messages->SetDraft("ok");
			messages->send();
			QTRY_COMPARE(service->Count("send"), 1);
			const qint64 left = went->clock.elapsed();
			messages->SetAside();
			messages->SetService(nullptr);
			service->LetGo();
			pool.waitForDone();
			world->dead = false;
			world->next = "ok";
			messages->SetService(service);
			messages->TakeBack();
			Open();
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(service->Count("send"), 2);
			QVERIFY2(went->last - left >= SETTLE - 2, qPrintable(QString::number(went->last - left)));
		}

		void EachAttemptWithoutAnAnswerStartsTheWaitAnew()
		{
			static constexpr int SETTLE = 300;
			Start({.settle_ms = SETTLE});
			const auto world = MakeWorld();
			const auto went = NoteSends();
			Open();
			Say(*world, "lost");
			for(const char *goes : {"lost", "ok"})
			{
				const qint64 before = went->last;
				const int sends = service->Count("send");
				{
					QMutexLocker lock(&world->mutex);
					world->next = goes;
					world->dead = false;
				}
				messages->sendAgain(Unsent()["id"].toInt());
				QTRY_VERIFY(service->Count("send") > sends && !messages->IsSending());
				QVERIFY2(went->last - before >= SETTLE - 2, qPrintable(QString::number(went->last - before)));
			}
			QTRY_VERIFY(messages->Unsent().isEmpty());
		}

		void AfterSlowDownTheOthersStay()
		{
			const auto world = MakeWorld();
			Open();
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rejected); };
			for(const char *text : {"one", "two", "three"})
				Send(text);
			service->send = [](const std::string &) -> PsnService::Answer<ChatMessage> { return FakePsnService::Refuse(Reason::rate_limited); };
			for(const auto &reply : messages->Unsent())
				messages->sendAgain(reply.toMap()["id"].toInt());
			QTRY_COMPARE(Unsent(0)["failure"].toString(), "slowDown");
			for(int other : {1, 2})
			{
				QVERIFY(!Unsent(other)["sending"].toBool());
				QCOMPARE(Unsent(other)["failure"].toString(), "refused");
			}
			QCOMPARE(service->Count("send"), 4);
		}

		// One that arrived and isn't seen yet, with or without an id, isn't the next one with the same words
		void AReplyThatIsntSeenYetIsRemembered_data()
		{
			QTest::addColumn<QString>("goes");
			QTest::newRow("with an id") << "ok";
			QTest::newRow("without an id") << "noid";
		}
		void AReplyThatIsntSeenYetIsRemembered()
		{
			QFETCH(QString, goes);
			const auto world = MakeWorld();
			std::atomic_bool seen = false;
			service->thread = [inner = service->thread, &seen](const std::string &before) {
				auto answer = inner(before);
				if(answer && !seen)
					std::erase_if(answer->messages, [](const auto &message) { return message.from_user; });
				return answer;
			};
			Open();
			Say(*world, goes);
			QVERIFY(messages->Unsent().isEmpty());
			messages->close();
			world->dead = false;
			Open();
			Say(*world, "lost");
			QCOMPARE(messages->Unsent().size(), 1);
			seen = true;
			{
				QMutexLocker lock(&world->mutex);
				world->next = "ok";
				world->dead = false;
			}
			messages->sendAgain(Unsent()["id"].toInt());
			QTRY_VERIFY(!messages->IsSending() && !Unsent()["sending"].toBool());
			// Sent, or still there for the person to decide
			QCOMPARE(world->Own() + messages->Unsent().size(), 2);
		}

		void OneThatWaitsCanBeSentAnyway()
		{
			Start({.settle_ms = 1000000});
			const auto world = MakeWorld();
			Open();
			Say(*world, "lost");
			world->dead = false;
			world->next = "ok";
			messages->sendAgain(Unsent()["id"].toInt());
			QVERIFY(Unsent()["sending"].toBool() && !messages->IsSending());
			messages->sendAnyway(Unsent()["id"].toInt());
			QTRY_VERIFY(messages->Unsent().isEmpty());
			QCOMPARE(world->Own(), 1);
		}
};

QTEST_GUILESS_MAIN(PsnMessagesTest)

#include "psnmessages_test.moc"
