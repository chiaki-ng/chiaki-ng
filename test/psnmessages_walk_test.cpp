// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Random use of the conversations over a connection that fails a lot: every reply arrives once or is still shown, and
// in the end the screen has what PlayStation Network has. A seed decides what is done and how each call goes, but
// not what happens first on the threads, so a run that goes wrong prints all that happened in it.

#include "fakepsnservice.h"
#include "psnmessages.h"

#include <QElapsedTimer>
#include <QTest>

#include <iterator>
#include <map>
#include <random>

using Reason = FakePsnService::Reason;
using Conversation = FakePsnService::Conversation;
using ChatThread = FakePsnService::ChatThread;
using ChatMessage = FakePsnService::ChatMessage;

namespace
{

// Two conversations, t and u, of which an answer holds a page
class BadNetwork : public FakePsnService
{
	public:
		BadNetwork(unsigned int seed, size_t page, bool mostly_fails, int latest_ms) : latest_ms(latest_ms), calls{std::mt19937(seed), std::mt19937(seed + 1000003), std::mt19937(seed + 2000003), std::mt19937(seed + 3000017)}, page(page), mostly_fails(mostly_fails) { clock.start(); }

		QMutex mutex;
		// The longest time before one of the person's own messages is seen
		const int latest_ms;
		bool works = false;
		std::map<std::string, std::vector<ChatMessage>> all;
		// How often each text arrived
		std::map<std::pair<std::string, std::string>, int> arrived;
		// What happened, in order
		std::vector<std::string> log;

		void Note(std::string what)
		{
			QMutexLocker lock(&mutex);
			log.push_back(std::move(what));
		}

		ChatMessage Put(const std::string &thread, const std::string &text, bool from_user)
		{
			now += static_cast<int>(calls[WRITING]() % 3);
			// As long as each other, as ids say the order of messages from the same moment
			all[thread].push_back(Message("m" + std::to_string(100000 + ++count), text, now, from_user));
			if(from_user && latest_ms > 0)
				seen_ms[all[thread].back().id] = clock.elapsed() + Random(WRITING, latest_ms + 1);
			return all[thread].back();
		}

		// Whether no message is held back any more
		bool ShowsAll()
		{
			QMutexLocker lock(&mutex);
			return std::ranges::all_of(seen_ms, [this](const auto &one) { return one.second <= clock.elapsed(); });
		}

		Answer<std::vector<Conversation>> Conversations(const StopToken &) override
		{
			Wait(LISTING);
			QMutexLocker lock(&mutex);
			if(!works && Random(LISTING, 4) == 0)
				return Refuse(Random(LISTING, 2) ? Reason::unavailable : Reason::rate_limited);
			return std::vector{Conversation{.group_id = "g", .thread_id = "t"}, Conversation{.group_id = "g", .thread_id = "u"}};
		}

		Answer<ChatThread> Thread(const std::string &, const std::string &thread, const std::string &before, const StopToken &stop) override
		{
			Wait(READING);
			QMutexLocker lock(&mutex);
			if(stop.stop_requested())
				return Refuse(Reason::cancelled);
			if(!works && (Random(READING, 4) == 0) != mostly_fails)
				return Refuse(Random(READING, 2) ? Reason::unavailable : Reason::rate_limited);
			// Without the person's own that are held back
			std::vector<ChatMessage> messages;
			std::ranges::copy_if(all[thread], std::back_inserter(messages), [this](const auto &message) {
				const auto held = seen_ms.find(message.id);
				return held == seen_ms.end() || held->second <= clock.elapsed();
			});
			const auto end = before.empty() ? messages.end() : std::ranges::find(messages, before, &ChatMessage::id);
			const auto begin = end - std::min<ptrdiff_t>(static_cast<ptrdiff_t>(page), end - messages.begin());
			log.push_back("read " + thread + " from " + std::to_string(begin - messages.begin()) + " to " + std::to_string(end - messages.begin()));
			return ChatThread{{begin, end}, begin == messages.begin()};
		}

		Answer<ChatMessage> Send(const std::string &, const std::string &thread, const std::string &text, const StopToken &stop) override
		{
			Wait(SENDING);
			QMutexLocker lock(&mutex);
			if(stop.stop_requested())
				return Refuse(Reason::cancelled);
			const int outcome = works ? 0 : Random(SENDING, 10);
			constexpr const char *what[] = {"arrives", "arrives", "arrives", "arrives without an id", "arrives without an id", "arrives, no answer",
				"arrives, no answer", "lost, no answer", "refused", "too many"};
			log.push_back("send " + thread + " " + text + ": " + what[outcome]);
			if(outcome == 7)
				return Refuse(Reason::unavailable);
			if(outcome == 8)
				return Refuse(Reason::rejected);
			if(outcome == 9)
				return Refuse(Reason::rate_limited);
			auto message = Put(thread, text, true);
			arrived[{thread, text}]++;
			if(outcome >= 5)
				return Refuse(Reason::unavailable);
			if(outcome >= 3)
				message.id.clear();
			return message;
		}

	private:
		// Each kind of call has numbers of its own, so one more read changes nothing about what is sent
		enum Kind { LISTING, READING, SENDING, WRITING };
		int Random(Kind kind, int below) { return static_cast<int>(calls[kind]() % static_cast<unsigned int>(below)); }
		void Wait(Kind kind)
		{
			int time = 0;
			{
				QMutexLocker lock(&mutex);
				time = works ? 0 : Random(kind, 4) * 300;
			}
			if(time)
				QThread::usleep(static_cast<unsigned long>(time));
		}

		std::mt19937 calls[4];
		const size_t page;
		const bool mostly_fails;
		// When each of the person's own messages is seen
		std::map<std::string, qint64> seen_ms;
		QElapsedTimer clock;
		qint64 now = 1000;
		int count = 0;
};

template<typename Condition> bool Until(Condition condition)
{
	QElapsedTimer passed;
	passed.start();
	while(!condition())
	{
		if(passed.elapsed() > 3000)
			return false;
		QCoreApplication::processEvents();
		QThread::usleep(50);
	}
	return true;
}

}

class PsnMessagesWalkTest : public QObject
{
	Q_OBJECT

	private slots:
		void EveryReplyArrivesOnceOrIsStillShown_data()
		{
			QTest::addColumn<unsigned int>("first_seed");
			QTest::addColumn<int>("page");
			QTest::addColumn<bool>("mostly_fails");
			QTest::addColumn<int>("latest_ms");
			QTest::newRow("some calls fail") << 20000u << 1000 << false << 0;
			QTest::newRow("small pages") << 9000u << 4 << false << 0;
			QTest::newRow("small pages, most reads fail") << 5000u << 4 << true << 0;
			QTest::newRow("seen late") << 30000u << 1000 << false << 10;
			QTest::newRow("small pages, seen late") << 40000u << 4 << false << 10;
			QTest::newRow("small pages, most reads fail, seen late") << 50000u << 4 << true << 10;
		}
		void EveryReplyArrivesOnceOrIsStillShown()
		{
			QFETCH(unsigned int, first_seed);
			QFETCH(int, page);
			QFETCH(bool, mostly_fails);
			QFETCH(int, latest_ms);
			for(unsigned int seed = first_seed; seed < first_seed + 60; seed++)
			{
				const QString wrong = Walk(seed, static_cast<size_t>(page), mostly_fails, latest_ms);
				QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("seed %1: %2").arg(seed).arg(wrong)));
			}
		}

	private:
		static QString Walk(unsigned int seed, size_t page, bool mostly_fails, int latest_ms)
		{
			QThreadPool pool;
			const auto network = std::make_shared<BadNetwork>(seed, page, mostly_fails, latest_ms);
			std::mt19937 rng(seed * 7919 + 1);
			QString wrong;
			{
				// Time enough for what is seen late, which both measure from when it arrived or later
				PsnMessages messages(&pool, nullptr, PsnMessages::Pace{.apart_ms = 1, .burst = 1000, .refill_ms = 1, .pause_ms = 3,
					.longest_pause_ms = 6, .trust_ms = seed % 3 == 0 ? -1 : seed % 3 == 1 ? 4 : 1000000, .settle_ms = latest_ms > 0 ? latest_ms + 2 : 0});
				messages.SetService(network);
				messages.SetListShown(true);
				std::map<std::pair<std::string, std::string>, int> wanted;
				std::string open;
				const auto go = [&](const std::string &thread) {
					messages.open("g", QString::fromStdString(thread), {});
					open = thread;
				};
				go("t");
				for(int steps = 12 + static_cast<int>(rng() % 30); steps > 0; steps--)
				{
					Step(messages, *network, rng, go, open, wanted);
					if(rng() % 3)
						QTest::qWait(static_cast<int>(rng() % 4));
				}
				{
					QMutexLocker lock(&network->mutex);
					network->works = true;
				}
				for(const std::string thread : {"t", "u"})
				{
					go(thread);
					wrong += Finish(messages, *network, thread, wanted);
				}
			}
			pool.waitForDone();
			if(!wrong.isEmpty())
			{
				for(const auto &line : network->log)
					qInfo().noquote() << QString::fromStdString(line);
			}
			return wrong;
		}

		template<typename Go>
		static void Step(PsnMessages &messages, BadNetwork &network, std::mt19937 &rng, Go go, std::string &open,
				std::map<std::pair<std::string, std::string>, int> &wanted)
		{
			const auto some = [&rng] { return rng() % 3 ? "t" : "u"; };
			const auto step = rng() % 11;
			network.Note("step " + std::to_string(step) + " in " + open);
			switch(step)
			{
				case 0: case 1: case 2: case 3:
				{
					const std::string text = rng() % 3 ? "ok" : "yes";
					if(open.empty())
						break;
					if(rng() % 2)
						Until([&messages] { return messages.IsReady() || !messages.ReadFailure().isEmpty(); });
					messages.SetDraft(QString::fromStdString(text));
					if(!messages.CanSend())
						break;
					messages.send();
					wanted[{open, text}]++;
					break;
				}
				case 4: case 5:
					if(const auto unsent = messages.Unsent(); !unsent.isEmpty())
						messages.sendAgain(unsent[static_cast<qsizetype>(rng()) % unsent.size()].toMap()["id"].toInt());
					break;
				case 6:
					messages.refreshOpen();
					break;
				case 7:
					messages.close();
					open.clear();
					if(rng() % 2)
						go(some());
					break;
				case 8:
					go(some());
					break;
				case 9:
				{
					{
						QMutexLocker lock(&network.mutex);
						network.Put("t", "ok", false);
					}
					messages.Arrived("g", "t");
					break;
				}
				case 10:
					messages.loadOlder();
					break;
			}
		}

		// With everything working, what is unsent goes out and all of the conversation can be read
		static QString Finish(PsnMessages &messages, BadNetwork &network, const std::string &thread,
				const std::map<std::pair<std::string, std::string>, int> &wanted)
		{
			const auto ready = [&messages] {
				return Until([&messages] {
					return messages.IsReady() && !messages.IsReading()
						&& std::ranges::none_of(messages.Unsent(), [](const auto &reply) { return reply.toMap()["sending"].toBool(); });
				});
			};
			for(int tries = 0; tries < 40; tries++)
			{
				if(!ready())
				{
					messages.refreshOpen();
					continue;
				}
				const auto unsent = messages.Unsent();
				for(const auto &[what, times] : wanted)
				{
					QMutexLocker lock(&network.mutex);
					const auto shown = std::ranges::count_if(unsent, [&](const auto &reply) { return reply.toMap()["text"].toString().toStdString() == what.second; });
					if(what.first == thread && network.arrived[what] + shown < times)
						return QStringLiteral("a reply is lost");
				}
				if(unsent.isEmpty())
					break;
				const auto reply = unsent[0].toMap();
				const std::pair what{thread, reply["text"].toString().toStdString()};
				if(reply["failure"].toString() != "unknown")
				{
					messages.sendAgain(reply["id"].toInt());
					continue;
				}
				// The person looks whether it is there
				bool there;
				{
					QMutexLocker lock(&network.mutex);
					const auto shown = std::ranges::count_if(unsent, [&](const auto &other) { return other.toMap()["text"] == reply["text"]; });
					there = network.arrived[what] + shown > wanted.at(what);
				}
				network.Note(there ? "found, discarded" : "sent anyway");
				if(there)
					messages.discard(reply["id"].toInt());
				else
					messages.sendAnyway(reply["id"].toInt());
			}
			if(!messages.Unsent().isEmpty())
				return QStringLiteral("a reply is stuck");
			Until([&network] { return network.ShowsAll(); });
			// What is seen only once newer messages are there is read when the conversation is opened again
			if(network.latest_ms > 0)
				messages.open("g", QString::fromStdString(thread), {});
			else
				messages.refreshOpen();
			ready();
			while(!messages.IsComplete())
			{
				const int count = messages.Messages()->rowCount();
				messages.loadOlder();
				if(!Until([&messages] { return !messages.IsReadingOlder(); }) || messages.Messages()->rowCount() == count)
					break;
			}
			QMutexLocker lock(&network.mutex);
			for(const auto &[what, times] : wanted)
			{
				if(what.first == thread && network.arrived[what] > times)
					return QStringLiteral("a reply went out twice");
			}
			if(!std::ranges::equal(network.all[thread], messages.Messages()->Messages(), {}, &ChatMessage::id, &ChatMessage::id))
				return QStringLiteral("the conversation isn't what was written");
			return {};
		}
};

QTEST_GUILESS_MAIN(PsnMessagesWalkTest)

#include "psnmessages_walk_test.moc"
