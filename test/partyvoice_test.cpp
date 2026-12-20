// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "echocanceller.h"
#include "partyvoice.h"

#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QSignalSpy>
#include <QTest>

#include <atomic>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>

Q_LOGGING_CATEGORY(chiakiGui, "chiaki.gui", QtWarningMsg)

using namespace libchiaking::party;

// What a pretended PlayStation knows, shared by the voice chats of one test
struct World
{
	std::mutex mutex;
	std::condition_variable changed;
	QStringList calls;
	VoiceChatListener *listener = nullptr;
	std::optional<VoiceJoinRefusal> refusal;
	// Leaving waits for this
	bool may_close = true;
	// So does getting in
	bool may_open = true;
	// The core doesn't say anything by itself
	bool answers = true;
	VoiceAudio::Recorded recorded;
	std::atomic<int> open = 0;
	std::atomic<int> most_open = 0;
	std::atomic<int> sent = 0;

	void Note(const QString &call)
	{
		const std::lock_guard lock(mutex);
		calls.append(call);
	}
	QStringList Calls()
	{
		const std::lock_guard lock(mutex);
		return calls;
	}
	void Say(VoiceChatStage stage, const std::string &party = "p-1", std::optional<VoiceChatProblem> problem = {}, bool muted = false)
	{
		VoiceChatListener *told = nullptr;
		{
			const std::lock_guard lock(mutex);
			told = listener;
		}
		VoiceChatStatus status;
		status.stage = stage;
		status.party_id = party;
		status.problem = problem;
		status.microphone_muted = muted;
		status.members = {{.account_id = 1, .online_id = "me", .you = true, .heard = true}, {.account_id = 42, .online_id = "host", .heard = true}};
		if(told)
			told->on_status(status);
	}
	void MayOpen(bool may)
	{
		const std::lock_guard lock(mutex);
		may_open = may;
		changed.notify_all();
	}
	// As if the microphone had recorded something
	void Record()
	{
		const std::array<int16_t, VoiceAudio::frame_samples> samples = {};
		recorded(samples);
	}
	void MayClose(bool may)
	{
		const std::lock_guard lock(mutex);
		may_close = may;
		changed.notify_all();
	}
};

class FakeConnection final : public VoiceConnection
{
	public:
		explicit FakeConnection(World &world) : world(world)
		{
			world.most_open = std::max<int>(world.most_open, ++world.open);
		}
		~FakeConnection() override
		{
			std::unique_lock lock(world.mutex);
			world.listener = nullptr;
			world.changed.wait(lock, [this] { return world.may_close; });
			world.calls.append("closed");
			--world.open;
		}
		void Leave() override
		{
			world.Note("leave");
			if(world.answers)
				world.Say(VoiceChatStage::left);
		}
		void SetMuted(bool muted) override { world.Note(muted ? "mute" : "unmute"); }
		void SetMemberMuted(uint64_t member, bool muted) override { world.Note(QString("%1 %2").arg(muted ? "mute" : "unmute").arg(member)); }
		void SendMicrophone(std::span<const int16_t, VoiceAudio::frame_samples>) override { ++world.sent; }

	private:
		World &world;
};

class FakeSound final : public VoiceSound
{
	public:
		explicit FakeSound(World &world) : world(world) {}
		void Start(VoiceAudio::Recorded recorded) override
		{
			world.recorded = std::move(recorded);
			world.Record();
			world.Note("sound on");
		}
		void Stop() override { world.Note("sound off"); }
		void Play(std::span<const int16_t>) override {}

	private:
		World &world;
};

// Takes the devices' place: plays through SDL's silent driver, which records silence as well
class PartyVoiceTest : public QObject
{
	Q_OBJECT

	private:
		std::unique_ptr<World> world;
		std::unique_ptr<PartyVoiceChat> voice;
		std::optional<bool> microphone = true;
		std::function<void(bool)> microphone_asked;
		QString signed_in;

		std::unique_ptr<PartyVoiceChat> Make()
		{
			auto made = std::make_unique<PartyVoiceChat>(std::make_shared<FakeSound>(*world),
				[this]() -> std::optional<PartyVoiceChat::Account> {
					if(signed_in.isEmpty())
						return std::nullopt;
					return PartyVoiceChat::Account{signed_in, [this](const std::string &party) -> PartyVisits::Open {
						return [this, party](VoiceChatListener &listener) -> PartyVisits::Opened {
							world->Note(party.empty() ? QString("start") : "join " + QString::fromStdString(party));
							if(world->refusal)
								return libchiaking::unexpected(*world->refusal);
							{
								std::unique_lock lock(world->mutex);
								world->changed.wait(lock, [this] { return world->may_open; });
								world->listener = &listener;
							}
							return std::make_unique<FakeConnection>(*world);
						};
					}};
				},
				[this](std::function<void(bool)> answer) {
					if(microphone)
						answer(*microphone);
					else
						microphone_asked = std::move(answer);
				});
			made->SetAvailable(true);
			return made;
		}

		void GoLive(const QString &party = "p-1")
		{
			voice->join(party);
			QTRY_VERIFY(world->Calls().contains("join " + party));
			QTRY_VERIFY(world->open == 1);
			world->Say(VoiceChatStage::live, party.toStdString());
			QTRY_COMPARE(voice->Phase(), "live");
		}

	private slots:
		void init()
		{
			world = std::make_unique<World>();
			microphone = true;
			microphone_asked = nullptr;
			signed_in = "account-a";
			voice = Make();
		}

		void cleanup()
		{
			world->MayClose(true);
			world->MayOpen(true);
			world->answers = true;
			voice.reset();
			QCOMPARE(world->open.load(), 0);
			QVERIFY(world->most_open <= 1);
		}

		void JoinsListensAndLeaves()
		{
			QCOMPARE(voice->Phase(), "off");
			GoLive();
			QCOMPARE(voice->JoinedAs(), "account-a");
			QCOMPARE(voice->PartyId(), "p-1");
			QCOMPARE(voice->Members().size(), 2);
			QCOMPARE(voice->Members()[1].toMap().value("name").toString(), "host");
			// The microphone is recorded only once it is live
			QTRY_COMPARE(world->sent.load(), 1);
			voice->toggleMemberMute("42");
			QVERIFY(world->Calls().contains("mute 42"));
			voice->toggleMute();
			QVERIFY(world->Calls().contains("mute"));
			voice->leave();
			QCOMPARE(voice->Phase(), "leaving");
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->Problem().isEmpty());
			QVERIFY(voice->Members().isEmpty());
			const auto calls = world->Calls();
			QVERIFY(calls.indexOf("sound off") > calls.indexOf("sound on"));
			QCOMPARE(calls.last(), "closed");
		}

		void AMuteAskedForWhileJoiningIsNotLost()
		{
			voice->join("p-1");
			voice->toggleMute();
			QTRY_VERIFY(world->Calls().contains("mute"));
		}

		void SaysWhyItDidNotWork()
		{
			world->refusal = VoiceJoinRefusal::signed_out;
			voice->startParty();
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->Problem().contains("Sign in"));
			QCOMPARE(voice->Kind(), "new");
			QVERIFY(!world->Calls().contains("sound on"));
			world->refusal.reset();
			GoLive();
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::party_ended);
			QTRY_COMPARE(voice->Phase(), "ended");
			QCOMPARE(voice->Problem(), "The party ended.");
			voice->dismiss();
			QCOMPARE(voice->Phase(), "off");
		}

		void NeedsTheMicrophoneAndASignIn()
		{
			microphone = false;
			voice->join("p-1");
			QCOMPARE(voice->Phase(), "ended");
			QVERIFY(voice->Problem().contains("microphone"));
			microphone = true;
			signed_in.clear();
			voice->join("p-1");
			QCOMPARE(voice->Phase(), "ended");
			QVERIFY(voice->Problem().contains("Sign in"));
			QVERIFY(world->Calls().isEmpty());
		}

		void AnAnswerThatComesLateChangesNothing()
		{
			microphone.reset();
			voice->join("p-1");
			QCOMPARE(voice->Phase(), "asking");
			voice->leave();
			QCOMPARE(voice->Phase(), "off");
			microphone_asked(true);
			QCOMPARE(voice->Phase(), "off");
			// Nor when the app has quit meanwhile
			voice->join("p-1");
			voice = Make();
			microphone_asked(true);
			QVERIFY(world->Calls().isEmpty());
		}

		void TheNextOneWaitsUntilTheLastHasLeft()
		{
			GoLive();
			world->MayClose(false);
			voice->AccountLeaves("account-b");
			QCOMPARE(voice->Phase(), "live");
			// Whoever was signed in leaves, and another joins at once
			voice->AccountLeaves("account-a");
			QCOMPARE(voice->Phase(), "off");
			QVERIFY(!voice->CanRejoin());
			signed_in = "account-b";
			voice->join("p-2");
			QCOMPARE(voice->Phase(), "joining");
			QTest::qWait(50);
			QVERIFY(!world->Calls().contains("join p-2"));
			world->MayClose(true);
			QTRY_VERIFY(world->Calls().contains("join p-2"));
			QCOMPARE(voice->JoinedAs(), "account-b");
		}

		void FinishWaitsWithoutHoldingUpTheApp()
		{
			int finished = 0;
			voice->Finish([&finished] { finished++; });
			QCOMPARE(finished, 1);
			GoLive();
			world->MayClose(false);
			voice->Finish([&finished] { finished++; });
			QTest::qWait(50);
			QCOMPARE(finished, 1);
			voice->join("p-2");
			QVERIFY(!world->Calls().contains("join p-2"));
			world->MayClose(true);
			QTRY_COMPARE(finished, 2);
			QCOMPARE(world->open.load(), 0);
		}

		void QuittingLeaves()
		{
			GoLive();
			voice->FinishNow();
			QCOMPARE(world->open.load(), 0);
			QCOMPARE(world->Calls().last(), "closed");
		}

		void SaysHowItEndedOnlyWhenNobodyAskedForIt()
		{
			const auto lost = [this](VoiceChatProblem problem) {
				world->Say(VoiceChatStage::failed, "p-1", problem);
				QTRY_COMPARE(voice->Phase(), "ended");
				QTRY_VERIFY(!voice->StreamNotice().isEmpty());
			};
			GoLive();
			voice->leave();
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->StreamNotice().isEmpty() && !voice->EndedInStream() && !voice->KeepsStreamMuted());

			GoLive();
			lost(VoiceChatProblem::connection_lost);
			QCOMPARE(voice->StreamNotice(), "The voice chat connection was lost.");
			QVERIFY(voice->EndedInStream());
			voice->dismiss();
			QVERIFY(!voice->EndedInStream() && voice->Phase() == "off");
			voice->streamNoticeRead();
			QCOMPARE(voice->StreamNotice(), "");
			// What was read doesn't turn the microphone on
			QVERIFY(voice->KeepsStreamMuted());

			GoLive();
			voice->SetChannel("game");
			lost(VoiceChatProblem::party_ended);
			QCOMPARE(voice->StreamNotice(), "The party ended.");
			QVERIFY(voice->EndedInStream() && !voice->KeepsStreamMuted());

			GoLive();
			voice->ConsoleJoined("another");
			QCOMPARE(voice->StreamNotice(), "");
			voice->ConsoleJoined("p-1");
			QTRY_COMPARE(voice->Phase(), "ended");
			QCOMPARE(voice->StreamNotice(), "The voice chat is on your PS5 now.");
			QVERIFY(!voice->EndedInStream() && !voice->KeepsStreamMuted());
		}

		void KeepsStreamsMutedUntilTheUserDecides()
		{
			const auto lost = [this] {
				GoLive();
				QVERIFY(!voice->KeepsStreamMuted() && voice->StreamNotice().isEmpty());
				world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
				QTRY_COMPARE(voice->StreamNotice(), "The voice chat connection was lost.");
				QVERIFY(voice->KeepsStreamMuted());
			};
			lost();
			voice->StreamUnmuted();
			QVERIFY(!voice->KeepsStreamMuted() && voice->EndedInStream());
			QCOMPARE(voice->StreamNotice(), "The voice chat connection was lost.");

			// By joining again, but not by only trying to
			lost();
			microphone = false;
			voice->join("p-1");
			QCOMPARE(voice->Phase(), "ended");
			QVERIFY(voice->KeepsStreamMuted());
			microphone = true;
			lost();

			// A stream of the user's own goes by whether they saw that
			voice->NewStream();
			QVERIFY(voice->KeepsStreamMuted() && voice->EndedInStream());
			QCOMPARE(voice->StreamNotice(), "The voice chat connection was lost.");
			const auto forgotten = [this] {
				voice->NewStream();
				return !voice->KeepsStreamMuted() && !voice->EndedInStream() && voice->StreamNotice().isEmpty();
			};
			voice->streamNoticeRead();
			QVERIFY(voice->KeepsStreamMuted() && voice->EndedInStream());
			QVERIFY(forgotten());
			lost();
			QVERIFY(!forgotten());
			voice->dismiss();
			QVERIFY(voice->KeepsStreamMuted());
			QVERIFY(forgotten());
			lost();
			voice->reasonSeen();
			QVERIFY(voice->KeepsStreamMuted());
			QVERIFY(forgotten());
			lost();
			QVERIFY(!forgotten());
			// Not by another account either
			voice->AccountLeaves();
			QVERIFY(voice->KeepsStreamMuted());
			QCOMPARE(voice->StreamNotice(), "The voice chat connection was lost.");
			voice->reasonSeen();
			QVERIFY(forgotten());

			// Where a console has it, which is news again
			GoLive();
			voice->toggleMute();
			voice->ConsoleJoins("p-1");
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
			QTRY_COMPARE(voice->Phase(), "ended");
			voice->reasonSeen();
			voice->ConsoleJoined("p-1");
			QVERIFY(!forgotten());

			// It starts to end before it says why, and the stream can start again in between
			GoLive();
			world->Say(VoiceChatStage::leaving);
			QTRY_VERIFY(voice->KeepsStreamMuted());
		}

		// The console hears the stream's microphone
		void AMuteInThePartyGoesAlongToTheConsole()
		{
			const auto mute = [this] {
				voice->toggleMute();
				world->Say(VoiceChatStage::live, "p-1", {}, true);
				QTRY_VERIFY(world->Calls().contains("mute"));
				QCoreApplication::processEvents();
				QVERIFY(voice->Muted());
			};
			const QString there = "The voice chat is on your PS5 now.";
			GoLive();
			voice->ConsoleJoined("p-1");
			QVERIFY(voice->ForStream() == AfterVoice::Restore);
			QCOMPARE(voice->StreamNotice(), there);
			QTRY_COMPARE(voice->Phase(), "ended");

			GoLive();
			mute();
			voice->ConsoleJoined("p-1");
			QVERIFY(voice->ForStream() == AfterVoice::Mute);
			QTRY_COMPARE(voice->Phase(), "ended");
			QCOMPARE(voice->StreamNotice(), there);
			voice->StreamUnmuted();
			QVERIFY(voice->ForStream() == AfterVoice::Restore);

			// Also while the game had the microphone
			GoLive();
			mute();
			voice->SetChannel("game");
			voice->ConsoleJoined("p-1");
			QVERIFY(voice->ForStream() == AfterVoice::Mute);
			QTRY_COMPARE(voice->Phase(), "ended");

			// Over here before the console says that it has joined, by itself or by the user
			GoLive();
			mute();
			voice->SetChannel("game");
			voice->ConsoleJoins("p-1");
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->ForStream() == AfterVoice::Stay && voice->EndedInStream());
			voice->ConsoleJoined("p-1");
			QVERIFY(voice->ForStream() == AfterVoice::Mute && !voice->EndedInStream());
			QCOMPARE(voice->StreamNotice(), there);
			GoLive();
			mute();
			voice->ConsoleJoins("p-1");
			voice->leave();
			QVERIFY(voice->ForStream() == AfterVoice::Restore);
			voice->ConsoleJoined("p-1");
			QVERIFY(voice->ForStream() == AfterVoice::Mute);
			QTRY_COMPARE(voice->Phase(), "ended");
			QCOMPARE(voice->StreamNotice(), there);

			// While it ends by itself, whose reason then isn't said instead
			GoLive();
			voice->ConsoleJoins("p-1");
			world->Say(VoiceChatStage::leaving);
			QTRY_COMPARE(voice->Phase(), "leaving");
			voice->ConsoleJoined("p-1");
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::removed);
			QTRY_COMPARE(voice->Phase(), "ended");
			QCOMPARE(voice->StreamNotice(), there);

			// A console that joins a party the user was in earlier has nothing to do with the stream
			voice->streamNoticeRead();
			voice->NewStream();
			voice->ConsoleJoins("p-1");
			voice->ConsoleJoined("p-1");
			QVERIFY(voice->ForStream() != AfterVoice::Mute && voice->StreamNotice().isEmpty());

			// Asked for on the console, which takes the place of this computer
			GoLive();
			mute();
			voice->SetChannel("game");
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::removed);
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->ForStream() == AfterVoice::Mute);
			GoLive();
			voice->SetChannel("game");
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::removed);
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->ForStream() == AfterVoice::Stay);
		}

		void AnAccountThatEndsByItselfKeepsTheStreamMuted()
		{
			const QString why = "The voice chat ended because the account signed out.";
			const auto ends = [this] {
				bool finished = false;
				voice->Finish([this, &finished] {
					voice->AccountLeaves("account-a", false);
					finished = true;
				}, false);
				QTRY_VERIFY(finished);
			};
			GoLive();
			world->answers = false;
			voice->Finish([this] { voice->AccountLeaves("account-a", false); }, false);
			// At once, as the stream goes by it from now on
			QVERIFY(voice->ForStream() == AfterVoice::Mute && voice->EndedInStream());
			QCOMPARE(voice->StreamNotice(), why);
			voice->streamNoticeRead();
			world->answers = true;
			world->Say(VoiceChatStage::left);
			QTRY_VERIFY(voice->JoinedAs().isEmpty());
			// Not said a second time, and the tab still has it
			QCOMPARE(voice->StreamNotice(), "");
			QVERIFY(voice->EndedInStream() && voice->KeepsStreamMuted());
			QCOMPARE(voice->Problem(), why);
			QVERIFY(voice->PartyId().isEmpty() && voice->Members().isEmpty() && !voice->CanRejoin() && !voice->Busy());

			GoLive();
			QVERIFY(voice->Problem().isEmpty() && !voice->KeepsStreamMuted());
			ends();
			// Into the next stream, as nobody has seen it
			voice->NewStream();
			QVERIFY(voice->KeepsStreamMuted() && voice->EndedInStream());
			QCOMPARE(voice->StreamNotice(), why);
			voice->reasonSeen();
			voice->NewStream();
			QVERIFY(!voice->KeepsStreamMuted() && !voice->EndedInStream() && voice->Problem().isEmpty() && voice->StreamNotice().isEmpty());

			// With the game, whoever was muted in the party stays so
			GoLive();
			voice->SetChannel("game");
			ends();
			QVERIFY(!voice->KeepsStreamMuted() && voice->EndedInStream());
			GoLive();
			voice->toggleMute();
			voice->SetChannel("game");
			ends();
			QVERIFY(voice->KeepsStreamMuted());
			voice->dismiss();
			QVERIFY(voice->Problem().isEmpty());

			// What ended it before is still why
			GoLive();
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
			QTRY_COMPARE(voice->Phase(), "ended");
			ends();
			QCOMPARE(voice->Problem(), "The voice chat connection was lost.");
			QCOMPARE(voice->StreamNotice(), "The voice chat connection was lost.");
			QVERIFY(voice->KeepsStreamMuted());

			// Without Finish() before it
			GoLive();
			voice->AccountLeaves("account-a", false);
			QVERIFY(voice->KeepsStreamMuted() && voice->StreamNotice() == why && voice->Problem() == why);
			QTRY_COMPARE(world->open.load(), 0);

			// Left by the user just before, and signed out by the user
			GoLive();
			voice->leave();
			ends();
			QVERIFY(!voice->KeepsStreamMuted() && voice->StreamNotice().isEmpty());
			GoLive();
			bool finished = false;
			voice->Finish([&finished] { finished = true; });
			QVERIFY(voice->ForStream() == AfterVoice::Restore);
			QTRY_VERIFY(finished);
			voice->AccountLeaves("account-a");
			QVERIFY(!voice->KeepsStreamMuted() && voice->Problem().isEmpty() && voice->StreamNotice().isEmpty());
		}

		// A change of the account or the profile waits for it
		void APartyThatDoesNotAnswerHoldsNothingUp()
		{
			GoLive();
			world->answers = false;
			bool finished = false;
			QElapsedTimer since;
			since.start();
			voice->Finish([&finished] { finished = true; });
			QVERIFY(!finished && since.elapsed() < 1000);
			QTRY_VERIFY_WITH_TIMEOUT(finished, 20000);
			QVERIFY(since.elapsed() >= 1900);
			world->answers = true;
		}

		// A link for a console of another account changes it before its stream starts
		void ALossNobodySawOutlivesAChangeOfAccount()
		{
			const auto changes = [this] {
				voice->Finish([] {});
				voice->AccountLeaves();
				voice->NewStream();
			};
			const auto lost = [this] {
				GoLive();
				world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
				QTRY_COMPARE(voice->Phase(), "ended");
			};
			lost();
			changes();
			QVERIFY(voice->KeepsStreamMuted());
			QCOMPARE(voice->StreamNotice(), "The voice chat connection was lost.");
			QVERIFY(!voice->CanRejoin() && voice->JoinedAs().isEmpty());
			lost();
			voice->reasonSeen();
			changes();
			QVERIFY(!voice->KeepsStreamMuted() && voice->StreamNotice().isEmpty() && voice->Problem().isEmpty());
		}

		void AMuteThatMovedToTheConsoleOutlivesAChangeOfAccount()
		{
			const auto moves = [this] {
				GoLive();
				voice->toggleMute();
				QTRY_VERIFY(voice->Muted());
				voice->ConsoleJoined("p-1");
				QTRY_COMPARE(voice->Phase(), "ended");
				QVERIFY(voice->KeepsStreamMuted());
			};
			const auto changes = [this] {
				voice->Finish([] {});
				voice->AccountLeaves();
				voice->NewStream();
			};
			moves();
			changes();
			QVERIFY(voice->KeepsStreamMuted());
			QCOMPARE(voice->StreamNotice(), "The voice chat is on your PS5 now.");
			moves();
			voice->streamNoticeRead();
			changes();
			QVERIFY(!voice->KeepsStreamMuted() && voice->StreamNotice().isEmpty());
		}

		void AnOldReasonDoesNotHideWhyTheNextOneFails()
		{
			GoLive();
			voice->AccountLeaves("account-a", false);
			QCOMPARE(voice->Problem(), "The voice chat ended because the account signed out.");
			microphone = false;
			voice->join("p-2");
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY2(voice->Problem().startsWith("Allow chiaki-ng to use the microphone"), qPrintable(voice->Problem()));
			// Nobody has seen the first one yet, also when the account changes now
			QVERIFY(voice->KeepsStreamMuted());
			voice->Finish([] {});
			voice->AccountLeaves();
			voice->NewStream();
			QVERIFY(voice->KeepsStreamMuted() && !voice->StreamNotice().isEmpty());
		}

		void AnAccountThatEndsWhileTheMicrophoneIsAskedForStartsNothing()
		{
			microphone.reset();
			voice->join("p-1");
			QCOMPARE(voice->Phase(), "asking");
			bool finished = false;
			voice->Finish([this, &finished] {
				voice->AccountLeaves("account-a", false);
				finished = true;
			}, false);
			QVERIFY(finished);
			microphone_asked(true);
			QCoreApplication::processEvents();
			QVERIFY(world->Calls().isEmpty());
			QCOMPARE(voice->Phase(), "off");
			// The party never had the microphone
			QVERIFY(!voice->KeepsStreamMuted() && !voice->EndedInStream() && voice->StreamNotice().isEmpty() && voice->Problem().isEmpty());
		}

		void AReasonThatWasReadIsGone()
		{
			const auto ends = [this] {
				GoLive();
				world->Say(VoiceChatStage::leaving);
				QTRY_VERIFY(voice->EndedInStream());
			};
			const auto over = [this] {
				world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
				QTRY_COMPARE(voice->Phase(), "ended");
			};
			// While it still ended
			ends();
			voice->dismiss();
			over();
			QVERIFY(!voice->EndedInStream());

			ends();
			over();
			QVERIFY(voice->EndedInStream());
			GoLive("p-2");
			QVERIFY(!voice->EndedInStream() && voice->StreamNotice().isEmpty());
			voice->leave();
			QTRY_COMPARE(voice->Phase(), "ended");

			ends();
			over();
			QVERIFY(voice->EndedInStream() && !voice->StreamNotice().isEmpty());
			voice->reasonSeen();
			voice->AccountLeaves();
			QVERIFY(!voice->EndedInStream() && voice->StreamNotice().isEmpty());
		}

		void TheEndOfAnOlderOneIsNotThatOfTheNext()
		{
			GoLive();
			world->answers = false;
			voice->AccountLeaves();
			voice->join("p-2");
			QCOMPARE(voice->Phase(), "joining");
			world->answers = true;
			world->Say(VoiceChatStage::failed, "p-1", VoiceChatProblem::connection_lost);
			QTRY_VERIFY(world->Calls().contains("join p-2"));
			QCoreApplication::processEvents();
			QCOMPARE(voice->Phase(), "joining");
			QVERIFY(voice->StreamNotice().isEmpty() && !voice->EndedInStream());
		}

		void AStreamHasLessTimeToQuitWhileItLeaves()
		{
			QCOMPARE(voice->StreamLeaveWaitMs(), 5000);
			GoLive();
			world->answers = false;
			voice->leave();
			QCOMPARE(voice->StreamLeaveWaitMs(), 3000);
			world->Say(VoiceChatStage::left);
			QTRY_COMPARE(voice->StreamLeaveWaitMs(), 5000);
		}

		void QuittingDoesNotWaitForAnAnswerThatNeverComes()
		{
			GoLive();
			world->answers = false;
			// With one before it that doesn't answer either
			voice->AccountLeaves();
			voice->join("p-2");
			voice->FinishNow(std::chrono::milliseconds(50));
			QCOMPARE(world->open.load(), 0);
			QVERIFY(!world->Calls().contains("join p-2"));
		}

		// Counted from when it was asked to leave first
		void QuittingCountsWhatWasWaitedAlready()
		{
			using namespace std::chrono_literals;
			GoLive();
			world->answers = false;
			QElapsedTimer since;
			since.start();
			voice->leave();
			QTest::qWait(700);
			voice->Finish([] {});
			voice->FinishNow(1000ms);
			QVERIFY2(since.elapsed() >= 990 && since.elapsed() < 1600, qPrintable(QString::number(since.elapsed())));
			QCOMPARE(world->open.load(), 0);
		}

		void LeavingBeforeItIsThereNeverGoesThere()
		{
			GoLive();
			world->MayClose(false);
			voice->AccountLeaves();
			voice->join("p-2");
			QCOMPARE(voice->Phase(), "joining");
			voice->leave();
			world->MayClose(true);
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(!world->Calls().contains("join p-2"));
		}

		void LeavingWhileItGetsInLeavesAtOnce()
		{
			world->MayOpen(false);
			voice->join("p-1");
			QTRY_VERIFY(world->Calls().contains("join p-1"));
			voice->leave();
			QVERIFY(!world->Calls().contains("leave"));
			world->MayOpen(true);
			QTRY_VERIFY(world->Calls().contains("leave"));
			QTRY_COMPARE(voice->Phase(), "ended");
		}

		void NothingIsHeardFromTheMomentOfLeavingOrMuting()
		{
			GoLive();
			QTRY_VERIFY(world->Calls().contains("sound on"));
			world->answers = false;
			QCOMPARE(world->sent.load(), 1);
			world->Record();
			QCOMPARE(world->sent.load(), 2);
			// The core hasn't done either yet
			voice->toggleMute();
			world->Record();
			QCOMPARE(world->sent.load(), 2);
			voice->toggleMute();
			world->Record();
			QCOMPARE(world->sent.load(), 3);
			voice->SetChannel("game");
			world->Record();
			QCOMPARE(world->sent.load(), 3);
			voice->SetChannel("party");
			world->Record();
			QCOMPARE(world->sent.load(), 4);
			// A stream gets its microphone back at that moment, which the party must not hear
			connect(voice.get(), &PartyVoiceChat::StreamChannelChanged, this, [this] { world->Record(); });
			voice->leave();
			QCOMPARE(voice->Phase(), "leaving");
			QVERIFY(!voice->StreamChannel());
			world->Record();
			QCOMPARE(world->sent.load(), 4);
			world->Say(VoiceChatStage::left);
			QTRY_COMPARE(voice->Phase(), "ended");
		}

		void AJoinThatWaitsForTheMicrophoneOutlivesTheVisitBefore()
		{
			GoLive();
			world->MayClose(false);
			voice->AccountLeaves();
			microphone.reset();
			voice->join("p-2");
			QCOMPARE(voice->Phase(), "asking");
			world->MayClose(true);
			QTRY_COMPARE(world->open.load(), 0);
			QTest::qWait(20);
			microphone_asked(true);
			QTRY_VERIFY(world->Calls().contains("join p-2"));
		}

		void QuittingWhileItJoinsLeaves()
		{
			voice->join("p-1");
			voice->FinishNow();
			QCOMPARE(world->open.load(), 0);
		}

		void ANewPartyIsRemembered()
		{
			voice->startParty();
			QTRY_COMPARE(world->open.load(), 1);
			world->Say(VoiceChatStage::live, "p-new");
			QTRY_COMPARE(voice->PartyId(), "p-new");
			voice->leave();
			QTRY_COMPARE(voice->Phase(), "ended");
			QVERIFY(voice->CanRejoin());
			voice->rejoin();
			QTRY_VERIFY(world->Calls().contains("join p-new"));
			QCOMPARE(voice->Kind(), "rejoin");
		}

		void AConsoleTakesItsPartyOver()
		{
			GoLive();
			voice->ConsoleJoined("p-2");
			QCOMPARE(voice->Phase(), "live");
			voice->ConsoleJoined("p-1");
			QTRY_COMPARE(voice->Phase(), "ended");
		}

		void TellsWhoHasTheMicrophone()
		{
			QSignalSpy channel(voice.get(), &PartyVoiceChat::StreamChannelChanged);
			GoLive();
			QCOMPARE(channel.size(), 1);
			QVERIFY(voice->StreamChannel() == VoiceChannel::Party);
			voice->SetChannel("game");
			QCOMPARE(channel.size(), 2);
			QVERIFY(voice->StreamChannel() == VoiceChannel::Game);
			QVERIFY(world->Calls().contains("mute"));
			voice->leave();
			QCOMPARE(channel.size(), 3);
			QVERIFY(!voice->StreamChannel());
		}

		void PlayedSoundKeepsOnlyTheNewest()
		{
			PlayedSound sound;
			const std::vector<int16_t> ones(PlayedSound::most_samples, 1);
			const std::vector<int16_t> twos(10, 2);
			std::vector<int16_t> mixed(PlayedSound::most_samples, 5);
			sound.Put(ones);
			sound.MixInto(mixed);
			QCOMPARE(mixed[0], int16_t(5));
			sound.SetWanted(true);
			sound.Put(ones);
			sound.Put(twos);
			sound.MixInto(mixed);
			QCOMPARE(mixed.front(), int16_t(6));
			QCOMPARE(mixed.back(), int16_t(7));
			std::vector<int16_t> loud(4, INT16_MAX);
			sound.Put(ones);
			sound.MixInto(loud);
			QCOMPARE(loud[0], int16_t(INT16_MAX));
		}

		void PlayedSoundDoesNotStayBehindAfterAStall()
		{
			PlayedSound sound;
			sound.SetWanted(true);
			const std::vector<int16_t> frame(960, 1);
			std::vector<int16_t> mixed(960);
			// The microphone stood still for a moment
			for(int i = 0; i < 5; i++)
				sound.Put(frame);
			for(size_t i = 0; i <= PlayedSound::watched_samples / frame.size(); i++)
			{
				sound.Put(frame);
				sound.MixInto(mixed);
			}
			// Now what is put in is what comes out
			const std::vector<int16_t> marked(960, 7);
			sound.Put(marked);
			mixed.assign(960, 0);
			sound.MixInto(mixed);
			QCOMPARE(mixed[0], int16_t(7));
		}

		void RecordsAndPlaysOnAThreadOfItsOwn();
		void TheSoundOfBothReachesTheEchoCancellers();
		void VoicesDoNotPileUpAndAGoneDeviceIsReplaced();
		void TakesOutWhatComesInBursts();
		void FollowsTheBufferOfTheDevice();
		void TakesOutWhatWaitsInALargeBuffer();
		void TakesOutWhatThisComputerPlays();
};

void PartyVoiceTest::RecordsAndPlaysOnAThreadOfItsOwn()
{
	QVERIFY(SDL_InitSubSystem(SDL_INIT_AUDIO));
	{
		auto shared = std::make_shared<SharedSound>();
		VoiceAudio audio(shared);
		QSignalSpy found(&audio, &VoiceAudio::MicrophoneFound);
		std::atomic<int> frames = 0;
		std::atomic<bool> elsewhere = true;
		VoiceAudio::Options options;
		// Not there, so the default ones are used
		options.output = "Gone";
		options.input = "Gone too";
		for(int round = 0; round < 2; round++)
		{
			frames = 0;
			audio.Start(options, [&](auto) { frames++; elsewhere = elsewhere && QThread::currentThread() != qApp->thread(); });
			QVERIFY(shared->game.IsWanted());
			const std::array<int16_t, VoiceAudio::frame_samples> voices = {};
			for(int i = 0; i < 30; i++)
				audio.Play(voices);
			QTRY_VERIFY(frames > 5);
			QVERIFY(elsewhere);
			audio.Stop();
			const int stopped = frames;
			audio.Play(voices);
			QTest::qWait(60);
			QCOMPARE(frames.load(), stopped);
			QVERIFY(!shared->game.IsWanted());
		}
		QTRY_VERIFY(found.size() >= 1);
		QCOMPARE(found[0][0].toBool(), true);
	}
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void PartyVoiceTest::TheSoundOfBothReachesTheEchoCancellers()
{
	QVERIFY(SDL_InitSubSystem(SDL_INIT_AUDIO));
	{
		auto shared = std::make_shared<SharedSound>();
		VoiceAudio audio(shared);
		audio.Start({}, [](auto) {});
		shared->party.SetWanted(true);
		std::array<int16_t, VoiceAudio::frame_samples> sound;
		sound.fill(100);
		audio.Play(sound);
		// For the stream's microphone
		std::array<int16_t, VoiceAudio::frame_samples> mixed = {};
		shared->party.MixInto(mixed);
		QCOMPARE(mixed.back(), int16_t(100));
		// The party's own microphone uses up both
		shared->game.Put(sound);
		const auto left = [](PlayedSound &played) {
			const std::lock_guard lock(played.mutex);
			return played.samples.size();
		};
		QTRY_COMPARE(left(audio.voices), size_t(0));
		QTRY_COMPARE(left(shared->game), size_t(0));
		audio.Stop();
	}
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void PartyVoiceTest::VoicesDoNotPileUpAndAGoneDeviceIsReplaced()
{
	QVERIFY(SDL_InitSubSystem(SDL_INIT_AUDIO));
	{
		VoiceAudio audio(std::make_shared<SharedSound>());
		audio.Start({}, [](auto) {});
		// As one that stands still
		audio.output.SetPaused(true);
		const std::array<int16_t, VoiceAudio::frame_samples> voices = {};
		size_t most = 0;
		for(int i = 0; i < 100; i++)
		{
			audio.Play(voices);
			// Once it is full it stays so, as only what is too much goes
			QVERIFY2(audio.output.Queued() >= most, qPrintable(QString::number(audio.output.Queued())));
			most = std::min(audio.output.Queued(), audio.most_waiting * sizeof(int16_t));
		}
		// What the device takes at a time and 80 ms more wait, and the newest of it
		const size_t limit = audio.most_waiting * sizeof(int16_t);
		QCOMPARE(audio.most_waiting.load(), size_t(48 * (audio.buffer_ms + 80)));
		QVERIFY(audio.buffer_ms >= 10 && audio.buffer_ms == std::max(audio.output.BufferMs(), 10));
		QVERIFY2(audio.output.Queued() <= limit + sizeof(voices), qPrintable(QString::number(audio.output.Queued())));
		QVERIFY2(audio.output.Queued() >= limit, qPrintable(QString::number(audio.output.Queued())));

		const auto on_its_thread = [&audio](auto &&call) { QMetaObject::invokeMethod(&audio, call, Qt::BlockingQueuedConnection); };
		for(AudioDevice *device : {&audio.output, &audio.input})
		{
			quint32 gone = 0;
			for(quint32 id = 1; id < 10000 && !gone; id++)
				gone = device->Is(id) ? id : 0;
			QVERIFY(gone);
			on_its_thread([&] { audio.DeviceRemoved(gone); });
			QVERIFY(device->IsOpen());
			QVERIFY(!device->Is(gone));
		}
		// One that is there but needs a moment is tried again
		on_its_thread([&] {
			audio.retries = VoiceAudio::most_retries + 1;
			audio.DevicesAdded();
		});
		QCOMPARE(audio.retries, 0);
		audio.Stop();
	}
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void PartyVoiceTest::TakesOutWhatComesInBursts()
{
#if CHIAKI_GUI_ENABLE_SPEEX
	// The sound is put in up to three frames late, all at once, and the speaker plays it 60 ms after the first
	constexpr size_t samples = VoiceAudio::frame_samples;
	constexpr size_t frames = 400;
	EchoCanceller canceller(samples, VoiceAudio::rate, EchoCanceller::TailMs(10), 6, 30);
	PlayedSound reference;
	reference.SetWanted(true);
	std::vector<int16_t> played(samples * frames);
	uint32_t random = 1;
	double level = 0;
	for(int16_t &sample : played)
	{
		random = random * 1664525 + 1013904223;
		level = 0.8 * level + 0.2 * static_cast<int16_t>(random >> 16);
		sample = static_cast<int16_t>(level);
	}
	double heard = 0, left = 0;
	size_t put = 0;
	for(size_t frame = 0; frame < frames; frame++)
	{
		if(frame % 3 == 2)
		{
			reference.Put(std::span(played).subspan(put * samples, (frame + 1 - put) * samples));
			put = frame + 1;
		}
		std::array<int16_t, samples> recorded = {};
		if(frame >= 4)
			std::ranges::transform(std::span(played).subspan((frame - 4) * samples, samples), recorded.begin(), [](int16_t sample) { return static_cast<int16_t>(sample / 2); });
		const auto original = recorded;
		std::array<int16_t, samples> reached = {};
		reference.MixInto(reached);
		canceller.Run(recorded, reached);
		if(frame < 200)
			continue;
		for(size_t i = 0; i < samples; i++)
		{
			heard += original[i] * double(original[i]);
			left += recorded[i] * double(recorded[i]);
		}
	}
	QVERIFY2(left < heard / 100, qPrintable(QString::number(left / heard)));
#else
	QSKIP("Built without speexdsp");
#endif
}

// A stream that opened the output first decides how much it takes at a time
void PartyVoiceTest::FollowsTheBufferOfTheDevice()
{
	QVERIFY(SDL_InitSubSystem(SDL_INIT_AUDIO));
	{
		AudioDevice stream;
		AudioDevice::Options options;
		options.spec = {SDL_AUDIO_S16, 2, 48000};
		options.sample_frames = 4800;
		QVERIFY(stream.Open(options));
		auto shared = std::make_shared<SharedSound>();
		VoiceAudio audio(shared);
		audio.Start({}, [](auto) {});
		QCOMPARE(audio.buffer_ms, 100);
		QCOMPARE(audio.most_waiting.load(), size_t(48 * 180));
		QCOMPARE(shared->party_buffer_ms.load(), 100);
#if CHIAKI_GUI_ENABLE_SPEEX
		QCOMPARE(audio.canceller->Reach(), 48 * 380);
#endif
		// Seen without a word from SDL as well
		QMetaObject::invokeMethod(&audio, [&audio] { audio.buffer_ms = 10; audio.most_waiting = 0; }, Qt::BlockingQueuedConnection);
		QTRY_COMPARE(audio.most_waiting.load(), size_t(48 * 180));
		audio.Stop();
	}
	SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

// Voices that come up to 40 ms late, a device that takes much at a time and stands still now and then, and an echo
// that needs 60 ms more to the microphone
void PartyVoiceTest::TakesOutWhatWaitsInALargeBuffer()
{
#if CHIAKI_GUI_ENABLE_SPEEX
	constexpr size_t samples = VoiceAudio::frame_samples;
	constexpr size_t frames = 1000;
	constexpr size_t ms = VoiceAudio::rate / 1000;
	for(const size_t buffer : {10, 50, 100})
	{
		EchoCanceller canceller(samples, VoiceAudio::rate, EchoCanceller::TailMs(static_cast<int>(buffer)), 6, 30);
		PlayedSound reference;
		reference.SetWanted(true);
		const size_t most_waiting = (buffer + VoiceAudio::most_waiting_ms) * ms;
		std::deque<int16_t> queue;
		std::vector<int16_t> speaker((frames * 20 + 1000) * ms);
		std::array<int16_t, samples> voice, recorded;
		uint32_t random = 1;
		const auto next = [&random] { return random = random * 1664525 + 1013904223; };
		double level = 0, heard = 0, left = 0;
		size_t late = 0, dropped = 0, put = 0;
		for(size_t now = 0; now < frames * 20; now += 10)
		{
			// Those that are due, with what kept them
			if(now % 20 == 0)
				late = now % 100 == 0 ? next() % 5 * 10 : late;
			while(put * 20 + late <= now)
			{
				for(int16_t &sample : voice)
				{
					level = 0.8 * level + 0.2 * static_cast<int16_t>(next() >> 16);
					sample = static_cast<int16_t>(level);
				}
				if(queue.size() > most_waiting)
				{
					dropped += queue.size() - most_waiting;
					queue.erase(queue.begin(), queue.end() - static_cast<std::ptrdiff_t>(most_waiting));
				}
				queue.insert(queue.end(), voice.begin(), voice.end());
				reference.Put(voice);
				put++;
			}
			// Stands still for 60 ms after five seconds
			if(now % buffer == 0 && !(now >= 5000 && now < 5060))
			{
				const size_t count = std::min(queue.size(), buffer * ms);
				std::copy_n(queue.begin(), count, speaker.begin() + static_cast<std::ptrdiff_t>((now + buffer + 60) * ms));
				queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(count));
			}
			if(now % 20 != 10)
				continue;
			std::transform(speaker.begin() + static_cast<std::ptrdiff_t>((now - 10) * ms), speaker.begin() + static_cast<std::ptrdiff_t>((now + 10) * ms), recorded.begin(), [](int16_t sample) { return static_cast<int16_t>(sample / 2); });
			const auto original = recorded;
			std::array<int16_t, samples> played = {};
			reference.MixInto(played);
			canceller.Run(recorded, played);
			if(now < 12000)
				continue;
			for(size_t i = 0; i < samples; i++)
			{
				heard += original[i] * double(original[i]);
				left += recorded[i] * double(recorded[i]);
			}
		}
		const QByteArray what = QStringLiteral("%1 ms: %2 left, %3 ms dropped").arg(buffer).arg(left / heard).arg(dropped / ms).toUtf8();
		qInfo("%s", what.constData());
		QVERIFY2(heard > 0 && left < heard / 100, what.constData());
		QVERIFY2(dropped < 200 * ms, what.constData());
	}
#else
	QSKIP("Built without speexdsp");
#endif
}

void PartyVoiceTest::TakesOutWhatThisComputerPlays()
{
#if CHIAKI_GUI_ENABLE_SPEEX
	constexpr size_t samples = VoiceAudio::frame_samples;
	// Comes back this much later and half as loud
	constexpr size_t later = 1500;
	EchoCanceller canceller(samples, VoiceAudio::rate, EchoCanceller::TailMs(10), 6, 30);
	std::vector<int16_t> played(samples * 250);
	uint32_t random = 1;
	double level = 0;
	for(size_t i = 0; i < played.size(); i++)
	{
		random = random * 1664525 + 1013904223;
		level = 0.8 * level + 0.2 * static_cast<int16_t>(random >> 16);
		played[i] = static_cast<int16_t>(level * (0.6 + 0.4 * std::sin(static_cast<double>(i) / 9000)));
	}
	double heard = 0, left = 0;
	for(size_t frame = 2; frame < 250; frame++)
	{
		std::array<int16_t, samples> recorded;
		for(size_t i = 0; i < samples; i++)
			recorded[i] = static_cast<int16_t>(played[frame * samples + i - later] / 2);
		const auto original = recorded;
		canceller.Run(recorded, std::span(played).subspan(frame * samples, samples));
		// The first two seconds it learns
		if(frame < 100)
			continue;
		for(size_t i = 0; i < samples; i++)
		{
			heard += original[i] * double(original[i]);
			left += recorded[i] * double(recorded[i]);
		}
	}
	QVERIFY(heard > 0);
	QVERIFY2(left < heard / 100, qPrintable(QString::number(left / heard)));
#else
	QSKIP("Built without speexdsp");
#endif
}

QTEST_GUILESS_MAIN(PartyVoiceTest)
#include "partyvoice_test.moc"
