// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "microphoneclaim.h"
#include "partyvoicemachine.h"

#include <QTest>

using libchiaking::party::VoiceChatStage;
using Machine = PartyVoiceMachine;
using Phase = Machine::Phase;
using Kind = Machine::Command::Kind;
using Party = Machine::Party;
using Mic = MicrophoneChoice;

static Machine::Status Live(bool muted = false, const std::string &party = {})
{
	Machine::Status status;
	status.stage = VoiceChatStage::live;
	status.party_id = party;
	status.microphone_muted = muted;
	status.members = {{.account_id = 1, .online_id = "me", .you = true, .heard = true}, {.account_id = 42, .online_id = "host", .heard = true}};
	return status;
}

static Machine::Status At(VoiceChatStage stage, const std::string &party = {})
{
	Machine::Status status;
	status.stage = stage;
	status.party_id = party;
	return status;
}

static Machine InParty(bool muted = false)
{
	Machine machine;
	machine.Join(1, "p-1");
	machine.Permission(1, true);
	machine.Report(1, Live(muted));
	return machine;
}

static Machine::Commands Muted(bool muted, uint64_t visit = 1)
{
	return {{.kind = Kind::SetMuted, .visit = visit, .muted = muted}};
}

static Machine::Commands MemberMuted(bool muted)
{
	return {{.kind = Kind::SetMemberMuted, .visit = 1, .member = 42, .muted = muted}};
}

class PartyVoiceMachineTest : public QObject
{
	Q_OBJECT

	private slots:
		void JoinsAfterThePermissionAndLeaves()
		{
			Machine machine;
			QVERIFY(machine.Join(1, "p-1") == (Machine::Commands{{.kind = Kind::AskPermission, .visit = 1}}));
			QCOMPARE(machine.GetPhase(), Phase::AskingPermission);
			QVERIFY(machine.Permission(1, true) == (Machine::Commands{{.kind = Kind::Start, .visit = 1, .party = "p-1"}}));
			QCOMPARE(machine.GetPhase(), Phase::Joining);
			QVERIFY(machine.Report(1, At(VoiceChatStage::connecting)).empty());
			QCOMPARE(machine.GetPhase(), Phase::Joining);
			QVERIFY(machine.Report(1, Live()).empty());
			QCOMPARE(machine.GetPhase(), Phase::Live);
			QCOMPARE(machine.GetStatus().members.size(), size_t(2));
			QVERIFY(machine.Leave() == (Machine::Commands{{.kind = Kind::Stop, .visit = 1}}));
			QCOMPARE(machine.GetPhase(), Phase::Leaving);
			// What was still on its way doesn't bring it back
			QVERIFY(machine.Report(1, Live()).empty());
			QCOMPARE(machine.GetPhase(), Phase::Leaving);
			QVERIFY(machine.Leave().empty());
			machine.End(1, {});
			QCOMPARE(machine.GetPhase(), Phase::Ended);
			QVERIFY(!machine.Problem());
			machine.Dismiss();
			QCOMPARE(machine.GetPhase(), Phase::Off);
			QVERIFY(machine.Join(2, "").empty());
		}

		void EndsWhenTheMicrophoneIsRefused()
		{
			Machine machine;
			machine.Join(1, "p-1");
			QVERIFY(machine.Permission(1, false).empty());
			QCOMPARE(machine.GetPhase(), Phase::Ended);
			QVERIFY(machine.Problem() == VoiceProblem::MicrophoneDenied);
			QCOMPARE(machine.Join(2, "p-2").size(), size_t(1));
			QVERIFY(!machine.Problem());
		}

		void IgnoresWhatBelongsToAnotherVisit()
		{
			Machine machine;
			machine.Join(1, "p-1");
			QVERIFY(machine.Permission(2, true).empty());
			machine.Permission(1, true);
			machine.Report(2, Live());
			machine.End(2, VoiceProblem::Timeout);
			QCOMPARE(machine.GetPhase(), Phase::Joining);
			QCOMPARE(machine.Visit(), uint64_t(1));
			QVERIFY(machine.Join(2, "p-2").empty());
			QCOMPARE(machine.PartyId(), std::string("p-1"));
		}

		void LeavingBeforeThePermissionStartsNothing()
		{
			Machine machine;
			machine.Join(1, "p-1");
			QVERIFY(machine.Leave().empty());
			QCOMPARE(machine.GetPhase(), Phase::Off);
			QVERIFY(machine.Permission(1, true).empty());
			QCOMPARE(machine.GetPhase(), Phase::Off);
		}

		void KeepsWhyItEnded()
		{
			Machine machine = InParty();
			machine.End(1, VoiceProblem::ConnectionLost);
			QVERIFY(machine.Problem() == VoiceProblem::ConnectionLost);
			QVERIFY(machine.GetParty() == (Party{Party::Kind::Existing, "p-1"}));
			QVERIFY(machine.ToggleMute().empty());
			QVERIFY(machine.Leave().empty());
			QVERIFY(!machine.StreamChannel());
		}

		void ANewPartyCanBeJoinedAgainOnceItHasAnId()
		{
			Machine machine;
			QVERIFY(machine.Rejoin(9).empty());
			machine.StartParty(1);
			QVERIFY(machine.Join(2, "p-2").empty());
			QVERIFY(machine.Permission(1, true) == (Machine::Commands{{.kind = Kind::Start, .visit = 1}}));
			QVERIFY(machine.PartyId().empty());
			QVERIFY(machine.StartedParty().empty());
			machine.Report(1, At(VoiceChatStage::connecting, "p-new"));
			QCOMPARE(machine.PartyId(), std::string("p-new"));
			machine.Report(1, Live(false, "p-new"));
			machine.Leave();
			machine.End(1, {});
			QCOMPARE(machine.StartedParty(), std::string("p-new"));
			QCOMPARE(machine.Rejoin(2).size(), size_t(1));
			QVERIFY(machine.Permission(2, true) == (Machine::Commands{{.kind = Kind::Start, .visit = 2, .party = "p-new"}}));
			// It stays through anything but being refused
			machine.End(2, VoiceProblem::ConnectionLost);
			QCOMPARE(machine.StartedParty(), std::string("p-new"));
			machine.Rejoin(3);
			machine.Permission(3, true);
			machine.End(3, VoiceProblem::JoinRefused);
			QVERIFY(machine.StartedParty().empty());
			QVERIFY(machine.Rejoin(4).empty());
		}

		void APartyOfSomeoneElseIsNotTheUsersOwn()
		{
			Machine machine;
			machine.Join(1, "p-1");
			machine.Permission(1, true);
			machine.Report(1, Live(false, "p-1"));
			QVERIFY(machine.StartedParty().empty());
		}

		void MutesAMemberOnlyWhileLive()
		{
			Machine machine = InParty();
			QVERIFY(machine.ToggleMemberMute(42) == MemberMuted(true));
			QVERIFY(machine.ToggleMemberMute(42) == MemberMuted(false));
			QVERIFY(machine.ToggleMemberMute(42) == MemberMuted(true));
			auto reported = Live();
			reported.members[1].muted_by_you = true;
			machine.Report(1, reported);
			QVERIFY(machine.ToggleMemberMute(42) == MemberMuted(false));
			// Oneself, and someone who isn't there
			QVERIFY(machine.ToggleMemberMute(1).empty());
			QVERIFY(machine.ToggleMemberMute(7).empty());

			Machine joining;
			joining.Join(1, "p-1");
			joining.Permission(1, true);
			auto early = Live();
			early.stage = VoiceChatStage::connecting;
			joining.Report(1, early);
			QVERIFY(joining.ToggleMemberMute(42).empty());
		}

		void AQuickSecondPressFlipsTheMuteBack()
		{
			Machine machine = InParty();
			QVERIFY(machine.ToggleMute() == Muted(true));
			QVERIFY(machine.ToggleMute() == Muted(false));
			QVERIFY(machine.ToggleMute() == Muted(true));
			machine.Report(1, Live(true));
			QVERIFY(machine.MicrophoneMuted());
			QVERIFY(machine.ToggleMute() == Muted(false));
			QVERIFY(Machine().ToggleMute().empty());
		}

		void TheGameMutesThePartyAndThePartyGetsTheUsersMuteBack()
		{
			Machine machine = InParty();
			QVERIFY(machine.StreamChannel() == VoiceChannel::Party);
			QVERIFY(machine.Choose(VoiceChannel::Game) == Muted(true));
			QVERIFY(machine.StreamChannel() == VoiceChannel::Game);
			QVERIFY(machine.Choose(VoiceChannel::Game).empty());
			// Still on its way, so it isn't asked twice
			QVERIFY(machine.Report(1, Live(false)).empty());
			machine.Report(1, Live(true));
			QVERIFY(!machine.MicrophoneMuted());
			// It came back on by itself
			QVERIFY(machine.Report(1, Live(false)) == Muted(true));
			machine.Report(1, Live(true));
			QVERIFY(machine.Choose(VoiceChannel::Party) == Muted(false));
		}

		void MuteWithTheGameIsKeptForTheParty()
		{
			Machine machine = InParty(true);
			QVERIFY(machine.Choose(VoiceChannel::Game).empty());
			QVERIFY(machine.MicrophoneMuted());
			QVERIFY(machine.ToggleMute().empty());
			QVERIFY(!machine.MicrophoneMuted());
			QVERIFY(machine.Choose(VoiceChannel::Party) == Muted(false));
		}

		void EveryVisitStartsWithTheParty()
		{
			Machine machine;
			QVERIFY(machine.Choose(VoiceChannel::Game).empty());
			machine.Join(1, "p-1");
			QVERIFY(!machine.StreamChannel());
			QVERIFY(machine.Choose(VoiceChannel::Game).empty());
			machine.Permission(1, true);
			QVERIFY(machine.StreamChannel() == VoiceChannel::Party);
			QVERIFY(machine.Choose(VoiceChannel::Game) == Muted(true));
			machine.Leave();
			QVERIFY(!machine.StreamChannel());
			machine.End(1, {});
			machine.Join(2, "p-2");
			QCOMPARE(machine.Channel(), VoiceChannel::Party);
		}

		void HandsThisPartyOverToAConsole()
		{
			Machine machine = InParty();
			QVERIFY(machine.HandsOver("p-1"));
			QVERIFY(!machine.HandsOver("p-2"));
			QVERIFY(!machine.HandsOver(""));
			machine.Leave();
			QVERIFY(!machine.HandsOver("p-1"));
		}

		void ThePartySilencesTheStreamAndGivesItBack()
		{
			MicrophoneClaim claim;
			QVERIFY(claim.Claim(VoiceChannel::Party, Mic::On) == std::optional(false));
			QCOMPARE(claim.Own(Mic::Muted), Mic::On);
			QVERIFY(!claim.Claim(VoiceChannel::Party, Mic::Muted));
			QVERIFY(claim.Claim({}, Mic::Muted) == std::optional(true));
			QVERIFY(!claim.Channel());
		}

		void AnEndByItselfNeverTurnsTheStreamsMicrophoneOn()
		{
			MicrophoneClaim party;
			party.Claim(VoiceChannel::Party, Mic::On);
			QVERIFY(!party.Claim({}, Mic::Muted, true));
			QVERIFY(party.Press(Mic::Muted) == std::optional(true));

			// Also not by the setting that starts a stream with it
			MicrophoneClaim early;
			early.Claim(VoiceChannel::Party, Mic::Off);
			QVERIFY(!early.Claim({}, Mic::Off, true));
			QVERIFY(!early.Start(true, Mic::Off));
			early.Claim(VoiceChannel::Party, Mic::Off);
			QVERIFY(!early.Start(true, Mic::Off));
			QVERIFY(early.Claim({}, Mic::Off) == std::optional(true));

			// The game hears the user already, who chose that
			MicrophoneClaim game;
			game.Claim(VoiceChannel::Party, Mic::Off);
			game.Claim(VoiceChannel::Game, Mic::Off);
			QVERIFY(!game.Claim({}, Mic::On, true));
		}

		void KnowsWhetherItsEndWasAskedFor()
		{
			const libchiaking::party::VoiceChatStatus live{.stage = libchiaking::party::VoiceChatStage::live, .party_id = "p"};
			auto leaving = live;
			leaving.stage = libchiaking::party::VoiceChatStage::leaving;
			PartyVoiceMachine machine;
			const auto go = [&](uint64_t visit) {
				machine.Join(visit, "p");
				QVERIFY(!machine.EndsByItself());
				machine.Permission(visit, true);
				machine.Report(visit, live);
				QVERIFY(!machine.EndsByItself());
			};
			go(1);
			machine.End(1, VoiceProblem::ConnectionLost);
			QVERIFY(machine.EndsByItself());
			// From the moment the stream gets its microphone back
			go(2);
			machine.Report(2, leaving);
			QVERIFY(!machine.StreamChannel() && machine.EndsByItself());
			machine.End(2, {});
			go(3);
			machine.Leave();
			QVERIFY(!machine.EndsByItself());
			machine.End(3, VoiceProblem::LeaveIncomplete);
			QVERIFY(!machine.EndsByItself());
			// It never had the microphone
			machine.Join(4, "p");
			machine.Permission(4, false);
			QVERIFY(!machine.EndsByItself());
		}

		void PressesUnderThePartyChangeOnlyWhatComesBack()
		{
			MicrophoneClaim claim;
			QVERIFY(!claim.Claim(VoiceChannel::Party, Mic::Off));
			QVERIFY(!claim.Press(Mic::Off));
			QCOMPARE(claim.Own(Mic::Off), Mic::On);
			QVERIFY(!claim.Press(Mic::Off));
			QCOMPARE(claim.Own(Mic::Off), Mic::Muted);
			QVERIFY(!claim.Press(Mic::Off));
			QVERIFY(claim.Claim({}, Mic::Off) == std::optional(true));
		}

		void TheGameTurnsTheMicrophoneOnAndLeavingRestoresIt()
		{
			MicrophoneClaim claim;
			claim.Claim(VoiceChannel::Party, Mic::Off);
			QVERIFY(claim.Claim(VoiceChannel::Game, Mic::Off) == std::optional(true));
			QCOMPARE(claim.Own(Mic::On), Mic::Off);
			QVERIFY(claim.Claim(VoiceChannel::Party, Mic::On) == std::optional(false));
			QVERIFY(claim.Claim(VoiceChannel::Game, Mic::Muted) == std::optional(true));
			QVERIFY(claim.Claim({}, Mic::On) == std::optional(false));
		}

		void AMuteWithTheGameIsWhatStays()
		{
			MicrophoneClaim claim;
			claim.Claim(VoiceChannel::Game, Mic::On);
			QVERIFY(claim.Press(Mic::On) == std::optional(false));
			claim.Pressed(Mic::Muted);
			QVERIFY(!claim.Claim(VoiceChannel::Party, Mic::Muted));
			QVERIFY(!claim.Claim({}, Mic::Muted));
		}

		void TheStartSettingWaitsForTheParty()
		{
			MicrophoneClaim plain;
			QVERIFY(!plain.Start(false, Mic::Off));
			QVERIFY(plain.Start(true, Mic::Off) == std::optional(true));

			MicrophoneClaim party;
			party.Claim(VoiceChannel::Party, Mic::Off);
			QVERIFY(!party.Start(true, Mic::Off));
			QVERIFY(party.Claim({}, Mic::Off) == std::optional(true));

			MicrophoneClaim game;
			game.Claim(VoiceChannel::Game, Mic::Off);
			QVERIFY(game.Start(false, Mic::Off) == std::optional(true));
			QVERIFY(game.Claim({}, Mic::On) == std::optional(false));
		}

		void StartingLeavesAMutedMicrophoneAlone()
		{
			MicrophoneClaim plain;
			QVERIFY(!plain.Start(true, Mic::Muted));
			MicrophoneClaim game;
			game.Claim(VoiceChannel::Game, Mic::On);
			game.Pressed(Mic::Muted);
			QVERIFY(!game.Start(true, Mic::Muted));
			QCOMPARE(game.Own(Mic::Muted), Mic::Muted);
		}

		void WhatWasAskedOfOneVisitIsForgottenInTheNext()
		{
			const libchiaking::party::VoiceChatStatus live{.stage = libchiaking::party::VoiceChatStage::live, .party_id = "p",
				.members = {{.account_id = 1, .you = true}, {.account_id = 2}}};
			PartyVoiceMachine machine;
			for(uint64_t visit : {1, 2})
			{
				machine.Join(visit, "p");
				machine.Permission(visit, true);
				machine.Report(visit, live);
				// Never answered, so one that was kept would turn the next into its opposite
				const auto own = machine.ToggleMute();
				QCOMPARE(own.size(), size_t(1));
				QVERIFY(own[0].muted);
				const auto other = machine.ToggleMemberMute(2);
				QCOMPARE(other.size(), size_t(1));
				QVERIFY(other[0].muted);
				machine.Leave();
				machine.End(visit, {});
			}
		}

		void WithoutAVoiceChatTheButtonSwitchesTheMicrophone()
		{
			MicrophoneClaim claim;
			QVERIFY(claim.Press(Mic::Off) == std::optional(true));
			claim.Pressed(Mic::On);
			QVERIFY(claim.Press(Mic::On) == std::optional(false));
			claim.Pressed(Mic::Muted);
			QCOMPARE(claim.Own(Mic::Muted), Mic::Muted);
		}
};

QTEST_GUILESS_MAIN(PartyVoiceMachineTest)
#include "partyvoicemachine_test.moc"
