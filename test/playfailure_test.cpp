// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "playfailure.h"

#include <QSet>
#include <QTest>

namespace play = libchiaking::play;
using libchiaking::consoles::Unreachable;

class PlayFailureTest : public QObject
{
	Q_OBJECT

	private slots:
		void RefusedStartsSayWhatToTry()
		{
			const QString home = PlayFailureText(play::StartRefusal::console_unreachable(Unreachable::timed_out), false);
			const QString away = PlayFailureText(play::StartRefusal::console_unreachable(Unreachable::timed_out), true);
			const QString network = PlayFailureText(play::StartRefusal::console_unreachable(Unreachable::network), false);
			QVERIFY(home.contains("on your network"));
			QVERIFY(away.contains("over the internet"));
			QVERIFY(network.contains("Your network"));
			QVERIFY(PlayFailureText(play::StartRefusal::not_paired(), false).contains("Register"));
			QVERIFY(PlayFailureText(play::StartRefusal::not_paired(), true).contains("couldn't be registered"));
			QVERIFY(PlayFailureText(play::StartRefusal::needs_psn_sign_in(), true).contains("Sign in"));
			QVERIFY(PlayFailureText(play::StartRefusal::busy(), false).contains("Try again"));
			// Nobody needs telling what they did themselves
			QVERIFY(PlayFailureText(play::StartRefusal::cancelled(), false).isEmpty());
		}

		void TheCauseSaysMoreThanTheConsolesReason()
		{
			using Cause = play::EndReason::Cause;
			using Quit = play::ConsoleQuit::Reason;
			const auto text = [](Cause cause, Quit quit) {
				play::Outcome::Evidence evidence;
				evidence.phase = play::Outcome::Phase::start;
				evidence.phase_cause = cause;
				evidence.primary = play::EndReason(cause);
				evidence.quit = play::ConsoleQuit(quit);
				return PlayFailureText(play::Outcome(std::move(evidence)));
			};
			QVERIFY(text(Cause::pairing_rejected, Quit::session_request_unknown).contains("no longer accepts"));
			QVERIFY(text(Cause::unpaired_console, Quit::control_connect_failed).contains("PS4"));
			QVERIFY(text(Cause::connection_lost, Quit::console_disconnected).contains("lost"));
			// Otherwise the console knows best
			QVERIFY(text(Cause::control_timeout, Quit::console_in_use).contains("already using"));
		}

		void EveryStepHasItsOwnNameAndNeverGoesBack()
		{
			using Step = play::ConnectStep;
			QSet<QString> names;
			int stage = 0;
			for(const Step step : {Step::finding_console, Step::opening_account_session, Step::waking_console, Step::pairing, Step::reaching_console,
				Step::requesting_session, Step::opening_control, Step::opening_stream_route, Step::measuring_connection, Step::starting_stream})
			{
				QVERIFY(!ConnectStepText(step).isEmpty());
				names.insert(ConnectStepText(step));
				QVERIFY(ConnectStageOf(step) >= stage);
				stage = ConnectStageOf(step);
			}
			QCOMPARE(names.size(), 10);
			QCOMPARE(stage, connect_stages - 1);
		}
};

QTEST_GUILESS_MAIN(PlayFailureTest)
#include "playfailure_test.moc"
