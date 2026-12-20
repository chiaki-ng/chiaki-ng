// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "couchseats.h"

#include <QtTest>

using State = CouchSeat::State;
using Notice = CouchNotice::Kind;
using Failure = CouchNotice::Failure;
using Command = CouchCommand::Kind;
using Account = CouchSeats::Account;

static const QString dualsense = "054c:0ce6", ds4 = "054c:09cc", xbox = "045e:02fd";

static CouchPad Pad(int id, const QString &key = dualsense)
{
	if(key == dualsense)
		return {id, key, "DualSense", CouchPad::Kind::DualSense};
	if(key == ds4)
		return {id, key, "DualShock 4", CouchPad::Kind::DualShock4};
	return {id, key, "Xbox", CouchPad::Kind::Other};
}

static CouchSeats Couch(bool ps5, int pads)
{
	CouchSeats couch(ps5, "host");
	QList<CouchPad> list;
	for(int id = 1; id <= pads; id++)
		list.append(Pad(id));
	couch.SetKeyboard(true, "Keyboard");
	couch.SetPads(list);
	return couch;
}

static void Seat(CouchSeats &couch, int seat, int device, const QString &account)
{
	couch.Choose(seat, device);
	couch.ChooseAccount(seat, account);
	couch.Confirmed(seat, 0xff0000);
	QCOMPARE(couch.Seat(seat).state, State::Ready);
}

class CouchSeatsTest : public QObject
{
	Q_OBJECT

	private slots:
		void everyoneIsPlayerOneUntilASeatIsTaken()
		{
			CouchSeats couch = Couch(true, 2);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
			QVERIFY(!couch.InUse());
			QCOMPARE(couch.Navigators(true), QSet<int>({1, 2}));
			// One that comes later too, and nobody is asked about it
			couch.SetPads({Pad(1), Pad(2), Pad(3)});
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2, 3}));
			QCOMPARE(couch.Asking(), -1);
			QVERIFY(!couch.MayClaim(3));
		}

		void thePlayerOneSettingStillDecides()
		{
			CouchSeats couch(true, "host");
			couch.SetPlayerOneKey(ds4);
			couch.SetPads({Pad(1), Pad(2, ds4)});
			QCOMPARE(couch.PlayerOne(), QList<int>({2}));
			QVERIFY(!couch.InUse());
			QVERIFY(!couch.MayClaim(1));
			couch.SetPads({Pad(1)});
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.SetPads({Pad(1), Pad(2, ds4)});
			// Told otherwise for this stream
			const CouchOutcome outcome = couch.Choose(0, 1);
			QCOMPARE(outcome.notices.size(), 1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
		}

		void ps4JoinsAtOnceAndPicksOnTheTv()
		{
			CouchSeats couch = Couch(false, 1);
			couch.SetPads({Pad(1), Pad(2, ds4)});
			const CouchOutcome taken = couch.Choose(1, 2);
			QCOMPARE(taken.commands, QList<CouchCommand>({{Command::Join, 1, {}, CouchPad::Kind::DualShock4}}));
			QCOMPARE(couch.Seat(1).state, State::Joining);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			// The user is picked with it
			QCOMPARE(couch.Routed(1), 2);
			couch.Announced(1);
			QCOMPARE(couch.Seat(1).state, State::PickingOnConsole);
			QCOMPARE(couch.Routed(1), 2);
			const CouchOutcome ready = couch.Confirmed(1, 0xff);
			QCOMPARE(ready.notices.size(), 1);
			QCOMPARE(ready.notices[0].kind, Notice::Joined);
			QCOMPARE(couch.Seat(1).color, 0xff);
		}

		void ps4BackingOutOnTheTvFreesTheSeat()
		{
			CouchSeats couch = Couch(false, 2);
			couch.Choose(1, 2);
			couch.Announced(1);
			const CouchOutcome left = couch.Dropped(1);
			QVERIFY(left.commands.isEmpty());
			QCOMPARE(left.notices, QList<CouchNotice>({{Notice::Left, 1}}));
			QCOMPARE(couch.Seat(1).state, State::Open);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
			QVERIFY(couch.Dropped(1).notices.isEmpty());
		}

		void ps5AsksForTheAccountFirst()
		{
			CouchSeats couch = Couch(true, 2);
			QVERIFY(couch.Choose(1, 2).commands.isEmpty());
			QCOMPARE(couch.Seat(1).state, State::ChoosingAccount);
			QCOMPARE(couch.Navigators(true), QSet<int>({2}));
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			QCOMPARE(couch.Routed(1), -1);
			const CouchOutcome chosen = couch.ChooseAccount(1, "rin");
			QCOMPARE(chosen.commands, QList<CouchCommand>({{Command::Join, 1, "rin", CouchPad::Kind::DualSense}}));
			QCOMPARE(couch.Routed(1), -1);
			QCOMPARE(couch.Navigators(true), QSet<int>({1}));
			couch.Announced(1);
			QCOMPARE(couch.Seat(1).state, State::Joining);
			QCOMPARE(couch.Confirmed(1, 0xff00).notices[0].account, "rin");
			QCOMPARE(couch.Routed(1), 2);
			// A later colour isn't another join
			QVERIFY(couch.Confirmed(1, 0xff).notices.isEmpty());
			QCOMPARE(couch.Seat(1).color, 0xff);
		}

		void oneAccountOneSeat()
		{
			CouchSeats couch = Couch(true, 3);
			couch.Choose(1, 2);
			QCOMPARE(couch.Availability("host", 1), Account::Host);
			QVERIFY(couch.ChooseAccount(1, "host").commands.isEmpty());
			QVERIFY(couch.ChooseAccount(1, "").commands.isEmpty());
			couch.ChooseAccount(1, "mika");
			couch.Choose(2, 3);
			QCOMPARE(couch.Availability("mika", 2), Account::Seated);
			QCOMPARE(couch.SeatOf("mika"), 1);
			QVERIFY(couch.ChooseAccount(2, "mika").commands.isEmpty());
			QCOMPARE(couch.Seat(2).state, State::ChoosingAccount);
		}

		void passcodeKeepsTheSeatUntilTheConsoleDecides()
		{
			CouchSeats couch = Couch(true, 2);
			couch.Choose(1, 2);
			couch.ChooseAccount(1, "rin");
			couch.PasscodeNeeded(1, false);
			QCOMPARE(couch.Seat(1).state, State::Passcode);
			QCOMPARE(couch.Navigators(true), QSet<int>({2}));
			couch.PasscodeSent(1);
			QCOMPARE(couch.Seat(1).state, State::Joining);
			couch.PasscodeNeeded(1, true);
			QVERIFY(couch.Seat(1).retry);
			const CouchOutcome failed = couch.Failed(1, Failure::Passcodes);
			QCOMPARE(failed.notices[0].failure, Failure::Passcodes);
			QCOMPARE(couch.Seat(1).state, State::Open);
			// Nobody is in it anymore
			couch.PasscodeNeeded(1, false);
			QCOMPARE(couch.Seat(1).state, State::Open);
		}

		void anUnknownAccountIsntOfferedAgain()
		{
			CouchSeats couch = Couch(true, 2);
			couch.Choose(1, 2);
			couch.ChooseAccount(1, "sora");
			couch.Failed(1, Failure::UnknownAccount);
			couch.Choose(1, 2);
			QCOMPARE(couch.Availability("sora", 1), Account::Unrecognised);
			QVERIFY(couch.ChooseAccount(1, "sora").commands.isEmpty());
		}

		void cancellingOnlyTellsAConsoleThatKnows()
		{
			CouchSeats couch = Couch(true, 2);
			couch.Choose(1, 2);
			QVERIFY(couch.Cancel(1).commands.isEmpty());
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
			couch.Choose(1, 2);
			couch.ChooseAccount(1, "rin");
			const CouchOutcome cancelled = couch.Cancel(1);
			QCOMPARE(cancelled.commands.size(), 1);
			QCOMPARE(cancelled.commands[0].kind, Command::Remove);
			QVERIFY(cancelled.notices.isEmpty());
			QVERIFY(couch.Cancel(1).commands.isEmpty());
			QVERIFY(couch.Cancel(0).commands.isEmpty());
			QVERIFY(couch.Cancel(7).commands.isEmpty());
		}

		void seatsFillLowestFirstAndStopAtThree()
		{
			CouchSeats couch = Couch(true, 5);
			Seat(couch, 1, 2, "a");
			QVERIFY(!couch.CanPick(3));
			Seat(couch, 2, 3, "b");
			Seat(couch, 3, 4, "c");
			QCOMPARE(couch.Taken(), 3);
			QCOMPARE(couch.LowestOpen(), -1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 5}));
			couch.Cancel(2);
			QCOMPARE(couch.LowestOpen(), 2);
			// Someone who leaves doesn't play on as player one while others still share
			QCOMPARE(couch.Holder(3), CouchSeats::nobody);
			QVERIFY(couch.MayClaim(3));
			couch.Claim(3);
			QCOMPARE(couch.Holder(3), 2);
		}

		void oneControllerOneSeat()
		{
			CouchSeats couch = Couch(true, 3);
			Seat(couch, 1, 2, "a");
			QVERIFY(couch.Claim(2).commands.isEmpty());
			couch.Choose(2, 2);
			QCOMPARE(couch.Seat(2).state, State::Open);
			for(const CouchSeats::Option &option : couch.Options(2))
				QCOMPARE(option.available, option.pad.id != 2);
		}

		void readySeatsTradeControllers()
		{
			CouchSeats couch = Couch(true, 3);
			Seat(couch, 1, 2, "a");
			Seat(couch, 2, 3, "b");
			const CouchOutcome outcome = couch.Choose(1, 3);
			QVERIFY(outcome.commands.isEmpty());
			QCOMPARE(outcome.notices.size(), 2);
			QCOMPARE(outcome.notices[0].controller, "DualSense (3)");
			QCOMPARE(couch.Routed(1), 3);
			QCOMPARE(couch.Routed(2), 2);
			QCOMPARE(couch.Seat(1).account, "a");
			couch.Choose(1, 1);
			QCOMPARE(couch.PlayerOne(), QList<int>({3}));
			QCOMPARE(couch.Routed(1), 1);
			couch.Choose(0, 1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			QCOMPARE(couch.Routed(1), 3);
		}

		void aSeatThatIsStillJoiningKeepsItsController()
		{
			CouchSeats couch = Couch(true, 3);
			Seat(couch, 1, 2, "a");
			couch.Choose(2, 3);
			couch.ChooseAccount(2, "b");
			couch.Choose(1, 3);
			QCOMPARE(couch.Routed(1), 2);
			QCOMPARE(couch.Seat(2).device, 3);
			QVERIFY(!couch.CanPick(2));
		}

		// Someone else's question or settings wait while something lies over them
		void playerOneAnswersWhatIsOnTop()
		{
			CouchSeats couch = Couch(true, 3);
			couch.Choose(1, 2);
			QCOMPARE(couch.Navigators(false), QSet<int>({2}));
			QCOMPARE(couch.Navigators(false, CouchSeats::nobody, true), QSet<int>({1, 3}));
			couch.ChooseAccount(1, "b");
			couch.PasscodeNeeded(1, false);
			QCOMPARE(couch.Navigators(false), QSet<int>({2}));
			QCOMPARE(couch.Navigators(false, CouchSeats::nobody, true), QSet<int>({1, 3}));
			couch.Confirmed(1, 0);
			QCOMPARE(couch.Navigators(false, 1), QSet<int>({2}));
			QCOMPARE(couch.Navigators(false, 1, true), QSet<int>({1, 3}));
			couch.SetPads({Pad(1), Pad(2), Pad(3), Pad(4)});
			QCOMPARE(couch.Navigators(true), QSet<int>({4}));
			QCOMPARE(couch.Navigators(true, CouchSeats::nobody, true), QSet<int>({1, 3}));
			// Someone has to
			CouchSeats alone = Couch(true, 1);
			Seat(alone, 1, 1, "a");
			QCOMPARE(alone.Navigators(false, CouchSeats::nobody, true), QSet<int>({1}));
		}

		void aSeatTakesPlayerOnesOnlyController()
		{
			CouchSeats couch = Couch(true, 1);
			Seat(couch, 1, 1, "a");
			QVERIFY(couch.PlayerOne().isEmpty());
			// Or nobody could open the menu again without a keyboard
			QCOMPARE(couch.Navigators(true), QSet<int>({1}));
			couch.SetPads({Pad(1), Pad(2)});
			QCOMPARE(couch.Asking(), 2);
			QCOMPARE(couch.Navigators(true), QSet<int>({2}));
			QVERIFY(couch.PlayerOne().isEmpty());
			couch.AnswerPlayerOne();
			QCOMPARE(couch.PlayerOne(), QList<int>({2}));
			QCOMPARE(couch.Navigators(true), QSet<int>({2}));
		}

		void unpluggingLeavesTheSeat()
		{
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			const CouchOutcome gone = couch.SetPads({Pad(1)});
			QCOMPARE(gone.commands, QList<CouchCommand>({{Command::Remove, 1}}));
			QCOMPARE(gone.notices, QList<CouchNotice>({{Notice::Disconnected, 1}}));
			// It's back as another device, and doesn't become player one's without asking
			couch.SetPads({Pad(1), Pad(9)});
			QCOMPARE(couch.Asking(), 9);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.AnswerNewPlayer();
			QCOMPARE(couch.Asking(), -1);
			QCOMPARE(couch.Seat(1).state, State::ChoosingAccount);
			QCOMPARE(couch.Seat(1).device, 9);
		}

		void unpluggingTheOneThatIsAskedAbout()
		{
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			couch.SetPads({Pad(1), Pad(2), Pad(3), Pad(4)});
			QCOMPARE(couch.Asking(), 3);
			couch.SetPads({Pad(1), Pad(2), Pad(4)});
			QCOMPARE(couch.Asking(), 4);
			couch.AnswerNotNow();
			QCOMPARE(couch.Asking(), -1);
			QCOMPARE(couch.Holder(4), CouchSeats::nobody);
			QVERIFY(couch.MayClaim(4));
		}

		void playerOnesControllerGoes()
		{
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			couch.SetPads({Pad(2)});
			QVERIFY(couch.PlayerOne().isEmpty());
			QCOMPARE(couch.Routed(1), 2);
			// The next one takes over without asking
			couch.SetPads({Pad(2), Pad(5)});
			QCOMPARE(couch.Asking(), -1);
			QCOMPARE(couch.PlayerOne(), QList<int>({5}));
			// One that plays for nobody takes over at once
			couch.SetPads({Pad(2), Pad(5), Pad(6)});
			couch.AnswerNotNow();
			couch.SetPads({Pad(2), Pad(6)});
			QCOMPARE(couch.PlayerOne(), QList<int>({6}));
		}

		void theStreamIsLostAndBack()
		{
			CouchSeats couch = Couch(true, 4);
			Seat(couch, 1, 2, "a");
			Seat(couch, 2, 3, "b");
			couch.Choose(3, 4);
			couch.ChooseAccount(3, "c");
			couch.ConnectionLost();
			// The core says everyone left
			QVERIFY(couch.Dropped(1).notices.isEmpty());
			QVERIFY(couch.Dropped(2).notices.isEmpty());
			QCOMPARE(couch.Dropped(3).notices.size(), 1);
			QCOMPARE(couch.Routed(1), -1);
			// Their controllers don't play for someone else meanwhile
			QCOMPARE(couch.Holder(2), 1);
			// Gone meanwhile, and nobody to tell on the console
			QVERIFY(couch.SetPads({Pad(1), Pad(2), Pad(4)}).commands.isEmpty());
			const CouchOutcome back = couch.ConnectionBack();
			QCOMPARE(back.commands, QList<CouchCommand>({{Command::Join, 1, "a", CouchPad::Kind::DualSense}}));
			QCOMPARE(couch.Confirmed(1, 0).notices.size(), 1);
			QCOMPARE(couch.Routed(1), 2);
			QVERIFY(couch.ConnectionBack().commands.isEmpty());
		}

		void reservedControllers()
		{
			CouchSeats couch(true, "host");
			couch.SetReserved({{2, xbox}, {0, ds4}, {1, ""}});
			couch.SetPads({Pad(1), Pad(2, xbox), Pad(3)});
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 3}));
			QVERIFY(couch.MayClaim(2));
			couch.Claim(2);
			QCOMPARE(couch.Seat(2).device, 2);
			couch.Cancel(2);
			// Still kept for player three
			QCOMPARE(couch.Holder(2), CouchSeats::nobody);
			// Player one never ends up without one
			couch.SetPads({Pad(2, xbox)});
			QCOMPARE(couch.PlayerOne(), QList<int>({2}));
		}

		void twoOfTheSameKind()
		{
			CouchSeats couch(true, "host");
			couch.SetReserved({{1, dualsense}});
			couch.SetPads({Pad(1), Pad(2)});
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			QCOMPARE(couch.Name(2), "DualSense (2)");
			CouchSeats alone(true, "host");
			alone.SetReserved({{1, dualsense}});
			alone.SetPads({Pad(1)});
			QCOMPARE(alone.PlayerOne(), QList<int>({1}));
			QCOMPARE(alone.Name(1), "DualSense");
			QCOMPARE(alone.Name(5), "");
		}

		void claimsLeaveReservedSeatsAlone()
		{
			CouchSeats couch(true, "host");
			couch.SetReserved({{1, xbox}});
			couch.SetPads({Pad(1), Pad(2, xbox)});
			couch.SetPads({Pad(1), Pad(2, xbox), Pad(3, ds4)});
			QCOMPARE(couch.Asking(), 3);
			couch.AnswerNewPlayer();
			QCOMPARE(couch.Seat(1).state, State::Open);
			QCOMPARE(couch.Seat(2).device, 3);
		}

		// The setting keeps the others from playing, and they don't start to because the chosen one changes hands
		void idleControllersStayIdle()
		{
			const QList<CouchPad> pads = {Pad(1), Pad(2, ds4), Pad(3)};
			const auto couch_with = [&pads] {
				CouchSeats couch(false, "host");
				couch.SetKeyboard(true, "Keyboard");
				couch.SetPlayerOneKey(ds4);
				couch.SetPads(pads);
				return couch;
			};
			CouchSeats traded = couch_with();
			traded.Choose(1, 1);
			traded.Confirmed(1, 0);
			QCOMPARE(traded.PlayerOne(), QList<int>({2}));
			traded.Choose(0, 1);
			QCOMPARE(traded.PlayerOne(), QList<int>({1}));
			QCOMPARE(traded.Routed(1), 2);
			QCOMPARE(traded.Holder(3), CouchSeats::nobody);

			CouchSeats taken = couch_with();
			taken.Choose(1, 2);
			QVERIFY(taken.PlayerOne().isEmpty());
			// They may join now, and are back to how it was when the seat empties
			QVERIFY(taken.MayClaim(1));
			taken.Cancel(1);
			QCOMPARE(taken.PlayerOne(), QList<int>({2}));
			QCOMPARE(taken.Holder(1), CouchSeats::nobody);
			taken.SetPads({Pad(1), Pad(3)});
			QCOMPARE(taken.PlayerOne(), QList<int>({1, 3}));

			CouchSeats unplugged = couch_with();
			unplugged.Choose(1, 1);
			unplugged.Confirmed(1, 0);
			unplugged.SetPads({Pad(1), Pad(3)});
			QCOMPARE(unplugged.PlayerOne(), QList<int>({3}));
			unplugged.SetPads({Pad(1), Pad(3), Pad(4)});
			QCOMPARE(unplugged.PlayerOne(), QList<int>({3}));
			QCOMPARE(unplugged.Asking(), 4);
		}

		void lostAgainWhileComingBack()
		{
			CouchSeats couch = Couch(true, 4);
			Seat(couch, 1, 2, "a");
			Seat(couch, 2, 3, "b");
			const CouchOutcome lost = couch.ConnectionLost();
			QCOMPARE(lost.inputs, QSet<int>({1, 2}));
			QCOMPARE(couch.ConnectionBack().commands.size(), 2);
			couch.PasscodeNeeded(2, true);
			couch.ConnectionLost();
			QVERIFY(couch.Dropped(1).notices.isEmpty());
			QVERIFY(couch.Failed(2, Failure::TimedOut).notices.isEmpty());
			QVERIFY(couch.Confirmed(1, 0).notices.isEmpty());
			QCOMPARE(couch.Seat(1).state, State::Rejoining);
			QVERIFY(!couch.Seat(2).retry);
			QCOMPARE(couch.ConnectionBack().commands.size(), 2);
			couch.Confirmed(1, 0);
			// This one has an answer, so it isn't coming back anymore
			couch.Failed(2, Failure::Refused);
			couch.Choose(2, 3);
			couch.ChooseAccount(2, "b");
			couch.ConnectionLost();
			QCOMPARE(couch.Seat(2).state, State::Joining);
			QCOMPARE(couch.Dropped(2).notices.size(), 1);
			// Leaving meanwhile is between them and the app
			const CouchOutcome left = couch.Cancel(1);
			QVERIFY(left.commands.isEmpty());
			QCOMPARE(left.notices, QList<CouchNotice>({{Notice::Left, 1}}));
			QVERIFY(couch.ConnectionBack().commands.isEmpty());
		}

		void noControllerStaysWithoutAPlayer()
		{
			CouchSeats couch(true, "host");
			couch.SetReserved({{1, xbox}});
			couch.SetPads({Pad(1), Pad(2, xbox)});
			QCOMPARE(couch.Holder(2), CouchSeats::nobody);
			QCOMPARE(couch.SetReserved({}).inputs, QSet<int>({0}));
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
			couch.SetReserved({{1, xbox}});
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));

			CouchSeats joining = Couch(true, 2);
			joining.Choose(1, 2);
			joining.SetPads({Pad(1), Pad(2), Pad(3)});
			joining.Cancel(1);
			// Still asked about, though nobody is there anymore
			QCOMPARE(joining.Asking(), 3);
			QCOMPARE(joining.Holder(3), CouchSeats::nobody);
			QCOMPARE(joining.PlayerOne(), QList<int>({1, 2}));
			joining.AnswerNotNow();
			QCOMPARE(joining.PlayerOne(), QList<int>({1, 2, 3}));
		}

		void aNewPlayerGetsTheOnlySeatLeft()
		{
			CouchSeats couch(false, "host");
			couch.SetReserved({{1, xbox}});
			couch.SetPads({Pad(1), Pad(2, xbox), Pad(3), Pad(4)});
			couch.Claim(2);
			couch.Choose(2, 3);
			couch.Cancel(1);
			couch.SetPads({Pad(1), Pad(2, xbox), Pad(3), Pad(4), Pad(5, ds4)});
			couch.Choose(1, 4);
			QCOMPARE(couch.LowestOpen(), 3);
			couch.SetReserved({{3, xbox}});
			QCOMPARE(couch.Asking(), 5);
			couch.AnswerNewPlayer();
			QCOMPARE(couch.Seat(3).device, 5);
			QCOMPARE(couch.Asking(), -1);
		}

		void aPs4ThatNeverAnswers()
		{
			CouchSeats couch = Couch(false, 3);
			couch.Choose(1, 2);
			QVERIFY(couch.AwaitsPs4(1));
			couch.Announced(1);
			QVERIFY(!couch.AwaitsPs4(1));
			QVERIFY(couch.JoinTimedOut(1).commands.isEmpty());
			couch.Choose(2, 3);
			const CouchOutcome outcome = couch.JoinTimedOut(2);
			QCOMPARE(outcome.commands, QList<CouchCommand>({{Command::Remove, 2}}));
			QCOMPARE(outcome.notices, QList<CouchNotice>({{Notice::JoinFailed, 2, Failure::TimedOut}}));
			QCOMPARE(outcome.inputs, QSet<int>({2}));
			QCOMPARE(couch.Seat(2).state, State::Open);
			CouchSeats ps5 = Couch(true, 2);
			ps5.Choose(1, 2);
			ps5.ChooseAccount(1, "a");
			QVERIFY(!ps5.AwaitsPs4(1));
		}

		// The console keeps what a seat pressed last
		void saysWhoseInputMoved()
		{
			CouchSeats couch = Couch(true, 3);
			QCOMPARE(couch.Choose(1, 2).inputs, QSet<int>({0}));
			QVERIFY(couch.ChooseAccount(1, "a").inputs.isEmpty());
			QCOMPARE(couch.Confirmed(1, 5).inputs, QSet<int>({1}));
			QVERIFY(couch.Confirmed(1, 6).inputs.isEmpty());
			QCOMPARE(couch.Choose(0, 2).inputs, QSet<int>({0, 1}));
			QCOMPARE(couch.SetPads({Pad(2), Pad(3)}).inputs, QSet<int>({1}));
			couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			QCOMPARE(couch.SetPads({Pad(2)}).inputs, QSet<int>({0}));
			QCOMPARE(couch.Dropped(1).inputs, QSet<int>({0, 1}));
			couch = Couch(true, 2);
			QCOMPARE(couch.SetPads({Pad(2), Pad(3, ds4)}).inputs, QSet<int>({0}));
			QCOMPARE(couch.SetPlayerOneKey(ds4).inputs, QSet<int>({0}));
			QVERIFY(couch.SetPlayerOneKey(xbox).inputs.contains(0));
		}

		void cancellingAReadySeatSaysSo()
		{
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			couch.ColorChanged(1, 0x123456);
			QCOMPARE(couch.Seat(1).color, 0x123456);
			couch.ColorChanged(2, 5);
			QCOMPARE(couch.Seat(2).color, -1);
			const CouchOutcome left = couch.Cancel(1);
			QCOMPARE(left.commands.size(), 1);
			QCOMPARE(left.notices, QList<CouchNotice>({{Notice::Left, 1}}));
			// Someone played together, so it isn't a secret where a new one belongs
			couch.SetPads({Pad(1), Pad(2), Pad(3)});
			QCOMPARE(couch.Asking(), 3);
		}

		void aTradedControllerPlaysForNobody()
		{
			CouchSeats couch = Couch(true, 3);
			Seat(couch, 1, 2, "a");
			couch.SetPads({Pad(1), Pad(2), Pad(3), Pad(4)});
			QCOMPARE(couch.Asking(), 4);
			couch.Choose(1, 4);
			// Taken from the list, so there is nothing left to ask
			QCOMPARE(couch.Asking(), -1);
			QCOMPARE(couch.Routed(1), 4);
			QCOMPARE(couch.Holder(2), CouchSeats::nobody);
			QVERIFY(!couch.PlayerOne().contains(2));
		}

		void theNextOneAskedAboutTakesOver()
		{
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			couch.SetPads({Pad(1), Pad(2), Pad(3)});
			QCOMPARE(couch.Asking(), 3);
			couch.SetPads({Pad(2), Pad(3)});
			QCOMPARE(couch.PlayerOne(), QList<int>({3}));
			QCOMPARE(couch.Asking(), -1);
		}

		void theKeyboardTakesASeat()
		{
			const int keyboard = CouchSeats::keyboard;
			CouchSeats couch = Couch(true, 2);
			QCOMPARE(couch.Holder(keyboard), 0);
			QCOMPARE(couch.Name(keyboard), "Keyboard");
			const QList<CouchSeats::Option> options = couch.Options(1);
			QCOMPARE(options.size(), 3);
			QCOMPARE(options[0].pad.id, keyboard);
			QVERIFY(options[0].available);
			QCOMPARE(couch.Choose(1, keyboard).inputs, QSet<int>({0}));
			QCOMPARE(couch.KeyboardSeat(), 1);
			// It needs nobody's permission for the menus
			QCOMPARE(couch.Navigators(true), QSet<int>({1, 2}));
			QCOMPARE(couch.ChooseAccount(1, "a").commands[0].controller, CouchPad::Kind::Other);
			couch.Confirmed(1, 0);
			QCOMPARE(couch.Routed(1), keyboard);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
			// Now player one's last controller can't go as well
			couch.Choose(2, 2);
			QCOMPARE(couch.Seat(2).device, 2);
			for(const CouchSeats::Option &option : couch.Options(3))
				QVERIFY(!option.available);
			// Player one takes it back and gives a controller for it
			const CouchOutcome back = couch.Choose(0, keyboard);
			QCOMPARE(back.inputs, QSet<int>({0, 1}));
			QCOMPARE(back.notices.size(), 2);
			QCOMPARE(back.notices[1].controller, "DualSense (1)");
			QCOMPARE(couch.KeyboardSeat(), 0);
			QCOMPARE(couch.Routed(1), 1);
			QVERIFY(couch.PlayerOne().isEmpty());
			// And the other way round
			couch.Choose(0, 1);
			QCOMPARE(couch.Routed(1), keyboard);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.Cancel(1);
			QCOMPARE(couch.KeyboardSeat(), 0);
		}

		void aReadySeatTradesForTheKeyboard()
		{
			const int keyboard = CouchSeats::keyboard;
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			// Player one still has a controller, so nothing is owed for it
			const CouchOutcome outcome = couch.Choose(1, keyboard);
			QCOMPARE(outcome.notices.size(), 1);
			QCOMPARE(couch.Routed(1), keyboard);
			QCOMPARE(couch.Holder(2), CouchSeats::nobody);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.Choose(1, 1);
			QCOMPARE(couch.Routed(1), 1);
			QCOMPARE(couch.Holder(keyboard), 0);
			QVERIFY(couch.PlayerOne().isEmpty());
			// On the keyboard alone, player one gets the seat's controller for it
			couch.Choose(1, keyboard);
			QCOMPARE(couch.Routed(1), keyboard);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
		}

		void playerOneOnTheKeyboardAlone()
		{
			const int keyboard = CouchSeats::keyboard;
			CouchSeats couch = Couch(true, 2);
			QVERIFY(couch.Choose(0, keyboard).commands.isEmpty());
			QVERIFY(couch.PlayerOne().isEmpty());
			QCOMPARE(couch.Navigators(false), QSet<int>({1, 2}));
			// Chosen on purpose, so the next controller doesn't end it
			couch.SetPads({Pad(1), Pad(2), Pad(3)});
			QVERIFY(couch.PlayerOne().isEmpty());
			QCOMPARE(couch.Asking(), 3);
			couch.AnswerPlayerOne();
			QCOMPARE(couch.PlayerOne(), QList<int>({3}));
			// From here it's theirs to lose again
			Seat(couch, 1, 1, "a");
			couch.SetPads({Pad(1)});
			couch.SetPads({Pad(1), Pad(5)});
			QCOMPARE(couch.Asking(), -1);
			QCOMPARE(couch.PlayerOne(), QList<int>({5}));
		}

		void withoutAKeyboard()
		{
			CouchSeats couch(true, "host");
			couch.SetPads({Pad(1)});
			QVERIFY(couch.Options(0).isEmpty());
			// Player one would have nothing left
			couch.Choose(1, 1);
			QCOMPARE(couch.Seat(1).state, State::Open);
			couch.Choose(1, CouchSeats::keyboard);
			QCOMPARE(couch.Seat(1).state, State::Open);
			QVERIFY(couch.Claim(CouchSeats::keyboard).commands.isEmpty());
		}

		void playerOneGetsTheLastControllerBack()
		{
			CouchSeats couch = Couch(true, 1);
			Seat(couch, 1, 1, "a");
			// The keyboard is all player one has left
			couch.Choose(2, CouchSeats::keyboard);
			QCOMPARE(couch.Seat(2).state, State::Open);
			couch.Cancel(1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.SetPads({});
			couch.SetPads({Pad(5)});
			QCOMPARE(couch.Asking(), -1);
			QCOMPARE(couch.PlayerOne(), QList<int>({5}));
		}

		void nothingToTradeFor()
		{
			CouchSeats couch(true, "host");
			couch.SetPads({Pad(1), Pad(2)});
			Seat(couch, 1, 2, "a");
			couch.SetPads({Pad(2)});
			QVERIFY(couch.Choose(0, 2).notices.isEmpty());
			QCOMPARE(couch.Routed(1), 2);
		}

		void aTradedControllerCountsBesideTheChosenOne()
		{
			CouchSeats couch(true, "host");
			couch.SetPlayerOneKey(ds4);
			couch.SetPads({Pad(1), Pad(2, ds4), Pad(3, ds4)});
			Seat(couch, 1, 1, "a");
			couch.Choose(1, 2);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 3}));
		}

		void joiningClearsWhatWentBefore()
		{
			CouchSeats couch = Couch(true, 2);
			Seat(couch, 1, 2, "a");
			couch.ConnectionLost();
			couch.ConnectionBack();
			couch.PasscodeNeeded(1, true);
			couch.Confirmed(1, 0);
			QVERIFY(!couch.Seat(1).retry);
			QVERIFY(!couch.Seat(1).rejoin);
		}

		// However player one's controller changes, the ones that only lie there don't start to play
		void nothingWakesAnIdleController()
		{
			const int keyboard = CouchSeats::keyboard, nobody = CouchSeats::nobody;
			CouchSeats alone(true, "host");
			alone.SetKeyboard(true, "Keyboard");
			alone.SetPlayerOneKey(ds4);
			alone.SetPads({Pad(1), Pad(2, ds4), Pad(3)});
			alone.Choose(0, keyboard);
			QVERIFY(alone.PlayerOne().isEmpty());
			// Neither do the settings end it
			alone.SetReserved({{1, xbox}});
			alone.SetPlayerOneKey({});
			QVERIFY(alone.PlayerOne().isEmpty());

			const auto sharing = [](const QList<CouchPad> &list) {
				CouchSeats couch(false, "host");
				couch.SetKeyboard(true, "Keyboard");
				couch.SetPads(list);
				couch.Choose(1, 1);
				couch.Confirmed(1, 0);
				return couch;
			};
			CouchSeats unplugged = sharing({Pad(1), Pad(2, ds4), Pad(3), Pad(4)});
			unplugged.SetPlayerOneKey(ds4);
			QCOMPARE(unplugged.PlayerOne(), QList<int>({2}));
			unplugged.SetPads({Pad(1), Pad(3), Pad(4)});
			QCOMPARE(unplugged.PlayerOne(), QList<int>({3}));
			CouchSeats traded = sharing({Pad(1), Pad(2, ds4), Pad(3), Pad(4)});
			traded.SetPlayerOneKey(ds4);
			traded.Choose(1, 2);
			QCOMPARE(traded.PlayerOne(), QList<int>({1}));
			QCOMPARE(traded.Holder(3), nobody);

			CouchSeats answered = sharing({Pad(1), Pad(2), Pad(3)});
			answered.SetPlayerOneKey(ds4);
			answered.SetPads({Pad(1), Pad(2), Pad(3), Pad(4, ds4)});
			answered.AnswerPlayerOne();
			QCOMPARE(answered.PlayerOne(), QList<int>({4}));
			answered.Choose(0, 1);
			QCOMPARE(answered.PlayerOne(), QList<int>({1}));
			QCOMPARE(answered.Routed(1), 4);
		}

		void theKeyboardAloneOutlivesTheSeats()
		{
			const int keyboard = CouchSeats::keyboard;
			CouchSeats couch = Couch(false, 2);
			couch.Choose(0, keyboard);
			couch.Choose(1, 2);
			couch.Confirmed(1, 0);
			QCOMPARE(couch.Cancel(1).inputs, QSet<int>({1}));
			QVERIFY(couch.PlayerOne().isEmpty());
			QVERIFY(couch.MayClaim(2));
			// Until player one takes one up
			couch.Choose(0, 1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.Choose(1, 2);
			couch.Cancel(1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
			// Or is given one for it
			couch.Choose(0, keyboard);
			couch.Choose(1, 2);
			couch.Confirmed(1, 0);
			couch.Choose(1, keyboard);
			QCOMPARE(couch.PlayerOne(), QList<int>({2}));
			couch.Cancel(1);
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 2}));
		}

		void theReservedControllerGoesAway()
		{
			CouchSeats couch(false, "host");
			couch.SetReserved({{1, xbox}});
			couch.SetPads({Pad(1), Pad(2, xbox)});
			couch.SetPads({Pad(1), Pad(2, xbox), Pad(4)});
			QCOMPARE(couch.Asking(), 4);
			couch.AnswerNotNow();
			QCOMPARE(couch.Holder(4), CouchSeats::nobody);
			QCOMPARE(couch.SetPads({Pad(1), Pad(4)}).inputs, QSet<int>({0}));
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 4}));
		}

		void playerOneIsntLeftWithNothing()
		{
			CouchSeats couch(false, "host");
			couch.SetPads({Pad(1), Pad(2), Pad(3)});
			for(const int seat : {1, 2})
			{
				couch.Choose(seat, seat + 1);
				couch.Confirmed(seat, 0);
			}
			couch.SetPads({Pad(2), Pad(3)});
			QVERIFY(couch.PlayerOne().isEmpty());
			QCOMPARE(couch.Cancel(1).inputs, QSet<int>({0, 1}));
			QCOMPARE(couch.PlayerOne(), QList<int>({2}));

			// Better one nobody is asked about
			CouchSeats asked = Couch(false, 2);
			asked.Choose(1, 2);
			asked.SetPads({Pad(1), Pad(2), Pad(3), Pad(4)});
			asked.Choose(2, 4);
			asked.Cancel(2);
			QCOMPARE(asked.Asking(), 3);
			asked.SetPads({Pad(2), Pad(3), Pad(4)});
			QCOMPARE(asked.PlayerOne(), QList<int>({4}));
			QCOMPARE(asked.Asking(), 3);

			// With the keyboard in a seat it's the same
			CouchSeats seated = Couch(false, 3);
			seated.Choose(1, CouchSeats::keyboard);
			seated.Confirmed(1, 0);
			seated.Choose(2, 2);
			seated.Confirmed(2, 0);
			seated.Choose(3, 3);
			seated.Confirmed(3, 0);
			seated.SetPads({Pad(2), Pad(3)});
			QVERIFY(seated.PlayerOne().isEmpty());
			seated.Cancel(3);
			QCOMPARE(seated.PlayerOne(), QList<int>({3}));
		}

		void reservingWhileOthersPlay()
		{
			CouchSeats couch = Couch(false, 3);
			couch.Choose(1, 1);
			couch.Confirmed(1, 0);
			couch.SetPads({Pad(1), Pad(2), Pad(3), Pad(4)});
			couch.AnswerNotNow();
			couch.SetPads({Pad(1), Pad(2), Pad(3), Pad(4), Pad(5)});
			couch.SetReserved({{2, xbox}});
			QCOMPARE(couch.PlayerOne(), QList<int>({2, 3}));
			QCOMPARE(couch.Asking(), 5);

			// Nobody shares anymore, but the question about 5 is still open
			couch.Cancel(1);
			QCOMPARE(couch.Holder(5), CouchSeats::nobody);
			couch.SetReserved({});
			QCOMPARE(couch.Asking(), 5);
			QCOMPARE(couch.Holder(5), CouchSeats::nobody);
		}

		void theKeyboardIsSettledBeforeTheStream()
		{
			CouchSeats couch = Couch(false, 1);
			couch.Choose(1, CouchSeats::keyboard);
			couch.SetKeyboard(false, {});
			QCOMPARE(couch.Routed(1), CouchSeats::keyboard);
			QVERIFY(couch.Pad(CouchSeats::keyboard));
		}

		void theMenusAreForTheFirstWhoWaits()
		{
			CouchSeats couch = Couch(true, 3);
			couch.Choose(1, CouchSeats::keyboard);
			couch.Choose(2, 2);
			QCOMPARE(couch.Navigators(false), QSet<int>({1, 3}));
			// A passcode comes after it too
			couch.ChooseAccount(2, "b");
			couch.PasscodeNeeded(2, false);
			QCOMPARE(couch.Navigators(false), QSet<int>({1, 3}));
			couch.Cancel(1);
			QCOMPARE(couch.Navigators(false), QSet<int>({2}));
		}

		void playerOneGetsTheBestFreeController()
		{
			const auto next = [](const QString &chosen, const QMap<int, QString> &kept, const QList<CouchPad> &free) {
				CouchSeats couch(true, "host");
				couch.SetPlayerOneKey(chosen);
				couch.SetReserved(kept);
				QList<CouchPad> pads = {Pad(1, xbox), Pad(2, xbox)};
				couch.SetPads(pads);
				Seat(couch, 1, 2, "b");
				for(const CouchPad &pad : free)
				{
					pads.append(pad);
					couch.SetPads(pads);
					couch.AnswerNotNow();
				}
				pads.removeFirst();
				couch.SetPads(pads);
				return couch.PlayerOne();
			};
			const QList<CouchPad> free = {Pad(3), Pad(4, ds4)};
			QCOMPARE(next({}, {}, free), QList<int>({3}));
			QCOMPARE(next({}, {{2, dualsense}}, free), QList<int>({4}));
			QCOMPARE(next(ds4, {}, free), QList<int>({4}));
			QCOMPARE(next(dualsense, {{2, dualsense}}, free), QList<int>({4}));
			QCOMPARE(next(dualsense, {{2, dualsense}, {3, ds4}}, free), QList<int>({3}));
			QCOMPARE(next({}, {{2, dualsense}}, {Pad(3)}), QList<int>({3}));
		}

		// One that is kept for someone comes last, even when only that one isn't asked about
		void playerOneLeavesKeptControllersAlone()
		{
			CouchSeats couch(true, "host");
			couch.SetReserved({{3, dualsense}});
			couch.SetPads({Pad(1, xbox), Pad(2, xbox)});
			Seat(couch, 1, 2, "b");
			couch.SetPads({Pad(1, xbox), Pad(2, xbox), Pad(3)});
			couch.AnswerNotNow();
			couch.SetPads({Pad(1, xbox), Pad(2, xbox), Pad(3), Pad(4, ds4)});
			QCOMPARE(couch.Asking(), 4);
			couch.SetPads({Pad(2, xbox), Pad(3), Pad(4, ds4)});
			QCOMPARE(couch.PlayerOne(), QList<int>({4}));
		}

		void aPlayerGoesOnWithTheCopy()
		{
			CouchSeats couch = Couch(true, 4);
			Seat(couch, 1, 2, "b");
			couch.SetCopies({{3, 2}, {4, 2}});
			const CouchOutcome outcome = couch.SetPads({Pad(1), Pad(3), Pad(4)});
			QCOMPARE(couch.Seat(1).state, State::Ready);
			QCOMPARE(couch.Routed(1), 3);
			QCOMPARE(outcome.inputs, QSet<int>({1}));
			QVERIFY(outcome.commands.isEmpty() && outcome.notices.isEmpty());
			QCOMPARE(couch.Copies().keys(), QList<int>({4}));
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			// Both at once
			couch.SetCopies({{4, 3}});
			couch.SetPads({Pad(1)});
			QCOMPARE(couch.Seat(1).state, State::Open);
		}

		// The setting keeps another one, as this one can't play
		void aCopyIsntKeptForAPlayer()
		{
			CouchSeats couch(true, "host");
			couch.SetPads({Pad(1, xbox), Pad(2), Pad(3), Pad(4)});
			Seat(couch, 1, 2, "b");
			couch.SetCopies({{4, 2}});
			couch.SetReserved({{2, dualsense}});
			QCOMPARE(couch.Holder(3), CouchSeats::nobody);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
		}

		void copiesPlayForNobody()
		{
			CouchSeats couch = Couch(true, 3);
			Seat(couch, 1, 2, "b");
			QCOMPARE(couch.PlayerOne(), QList<int>({1, 3}));
			const CouchOutcome outcome = couch.SetCopies({{3, 2}});
			QVERIFY(outcome.inputs.contains(0));
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			QCOMPARE(couch.Holder(3), CouchSeats::nobody);
			QVERIFY(!couch.MayClaim(3) && !couch.Navigators(false).contains(3));
			QVERIFY(couch.Claim(3).commands.isEmpty());
			QCOMPARE(couch.Seat(2).state, State::Open);
			for(const CouchSeats::Option &option : couch.Options(2))
				QVERIFY(option.pad.id != 3);
			// Not even when player one's own is gone
			couch.SetPads({Pad(2), Pad(3)});
			QVERIFY(!couch.PlayerOne().contains(3));
			couch.SetCopies({});
			QCOMPARE(couch.PlayerOne(), QList<int>({3}));
		}

		void twins()
		{
			const uint64_t w = ControllerTwins::window_us, same = ControllerTwins::same_us;
			const uint32_t all = 0xffff;
			uint64_t now = 1000000;
			ControllerTwins twins;
			const auto press = [&](int id, uint32_t buttons, uint64_t at) {
				twins.Changed(id, id == 3 ? xbox : dualsense, all, buttons, at);
				twins.Changed(id, id == 3 ? xbox : dualsense, all, 0, at);
			};
			for(const int id : {1, 2, 3})
				press(id, 0, 0);
			// Several buttons at once are one press, and all of the one can come before those of the other
			for(int count = 1; count <= ControllerTwins::needed; count++)
			{
				now += 1000000;
				QVERIFY(!twins.Twins(1, 2));
				QCOMPARE(twins.Alike(1, 2), count > 1);
				for(const int id : {1, 3, 2})
					press(id, 7, id == 2 ? now + same : now);
			}
			QVERIFY(twins.Twins(1, 2) && twins.Twins(2, 1) && !twins.Waiting());
			QVERIFY(!twins.Alike(1, 3));
			// Too far apart for a copy, but no proof against it either
			press(1, 1, now += 1000000);
			press(2, 1, now += w);
			twins.Tick(now += 1000000);
			QVERIFY(twins.Twins(1, 2));
			// A button only one of them has tells nothing
			twins.Changed(1, dualsense, 0xff, 0, now);
			press(2, 0x100, now);
			QVERIFY(!twins.Waiting());
			// A tap of only one tells them apart for good
			press(1, 8, now);
			twins.Tick(now + w);
			QVERIFY(twins.Twins(1, 2) && twins.Waiting());
			QVERIFY(!twins.Distinct(1, 2) && twins.TakeLone().isEmpty());
			twins.Tick(now + w + 1);
			QVERIFY(!twins.Alike(1, 2) && !twins.Waiting() && twins.Distinct(2, 1));
			QCOMPARE(twins.TakeLone(), (QHash<int, uint32_t>{{1, 8}}));
			QVERIFY(twins.TakeLone().isEmpty());
			for(int i = 0; i < 9; i++)
				for(const int id : {1, 2})
					press(id, 1, now + 1000000 * (i + 1));
			QVERIFY(!twins.Alike(1, 2));
			// Connected again, with a button held
			twins.Forget(2);
			twins.Changed(2, dualsense, all, 1, now);
			QVERIFY(!twins.Waiting());
		}

		// Two players who press at almost the same time now and then stay two
		void twinsThatAreTwo()
		{
			const uint64_t same = ControllerTwins::same_us;
			ControllerTwins twins;
			for(const int id : {1, 2})
				twins.Changed(id, dualsense, 0xffff, 0, 0);
			for(int i = 1; i < 20; i++)
			{
				twins.Changed(1, dualsense, 0xffff, i % 2, i * 1000000);
				twins.Changed(2, dualsense, 0xffff, i % 2, i * 1000000 + same + 1);
			}
			QVERIFY(!twins.Alike(1, 2));
		}

		// Who gave their only controller away keeps the keyboard, and only who lost it gets the next one unasked
		void playerOneWithoutAController()
		{
			const auto next = [](CouchSeats &couch, QList<CouchPad> others) {
				couch.SetPads(others);
				QVERIFY(couch.PlayerOne().isEmpty());
				others.append(Pad(9));
				couch.SetPads(others);
			};
			CouchSeats couch = Couch(true, 1);
			couch.Choose(0, CouchSeats::keyboard);
			next(couch, {});
			QCOMPARE(couch.Asking(), 9);
			couch = Couch(true, 1);
			couch.Choose(0, CouchSeats::keyboard);
			couch.Choose(0, 1);
			next(couch, {});
			QCOMPARE(couch.PlayerOne(), QList<int>({9}));
			QCOMPARE(couch.Asking(), -1);

			// Traded for the keyboard
			couch = Couch(true, 1);
			Seat(couch, 1, CouchSeats::keyboard, "b");
			couch.Choose(1, 1);
			next(couch, {Pad(1)});
			QCOMPARE(couch.Asking(), 9);

			// Got one for the keyboard
			couch = Couch(true, 2);
			Seat(couch, 1, 1, "b");
			Seat(couch, 2, 2, "c");
			couch.Choose(1, CouchSeats::keyboard);
			QCOMPARE(couch.PlayerOne(), QList<int>({1}));
			couch.Cancel(1);
			next(couch, {Pad(2)});
			QCOMPARE(couch.PlayerOne(), QList<int>({9}));
		}

		void mirroredClaims()
		{
			const uint64_t w = MirroredClaims::window_us;
			MirroredClaims claims;
			claims.Hold(2, 1000000);
			claims.Hold(2, 1100000);
			QVERIFY(claims.Release(1000000 + w - 1).isEmpty());
			QCOMPARE(claims.Release(1000000 + w), QList<int>({2}));
			QVERIFY(!claims.Waiting());
			// A press of someone who plays comes after it, or before
			claims.Hold(2, 2000000);
			claims.SeatedPressed(2000000 + w);
			QVERIFY(claims.Release(2000000 + w).isEmpty());
			claims.SeatedPressed(3000000);
			claims.Hold(2, 3000000 + w);
			QVERIFY(claims.Release(5000000).isEmpty());
			claims.Hold(2, 6000000);
			claims.Hold(3, 6000000);
			claims.Forget(2);
			QCOMPARE(claims.Release(7000000), QList<int>({3}));
		}
};

QTEST_GUILESS_MAIN(CouchSeatsTest)

#include "couchseats_test.moc"
