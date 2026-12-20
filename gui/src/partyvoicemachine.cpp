// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyvoicemachine.h"

#include <algorithm>
#include <utility>

using libchiaking::party::VoiceChatStage;

std::string PartyVoiceMachine::PartyId() const
{
	return party.kind == Party::Kind::New ? status.party_id : party.id;
}

std::optional<VoiceChannel> PartyVoiceMachine::StreamChannel() const
{
	return Running() ? std::optional(channel) : std::nullopt;
}

bool PartyVoiceMachine::MicrophoneMuted() const
{
	return channel == VoiceChannel::Game ? party_muted : Running() && (status.microphone_muted || asked_muted == true);
}

PartyVoiceMachine::Commands PartyVoiceMachine::Ask(uint64_t visit, Party party)
{
	if(Busy())
		return {};
	phase = Phase::AskingPermission;
	this->visit = visit;
	this->party = std::move(party);
	status = {};
	problem.reset();
	was_running = false;
	asked_to_leave = false;
	channel = VoiceChannel::Party;
	party_muted = false;
	asked_muted.reset();
	asked_members.clear();
	return {{.kind = Command::Kind::AskPermission, .visit = visit}};
}

PartyVoiceMachine::Commands PartyVoiceMachine::Join(uint64_t visit, const std::string &party)
{
	return party.empty() ? Commands{} : Ask(visit, {Party::Kind::Existing, party});
}

PartyVoiceMachine::Commands PartyVoiceMachine::StartParty(uint64_t visit)
{
	return Ask(visit, {Party::Kind::New, {}});
}

PartyVoiceMachine::Commands PartyVoiceMachine::Rejoin(uint64_t visit)
{
	return started_party.empty() ? Commands{} : Ask(visit, {Party::Kind::Rejoin, started_party});
}

PartyVoiceMachine::Commands PartyVoiceMachine::Permission(uint64_t visit, bool granted)
{
	if(phase != Phase::AskingPermission || visit != this->visit)
		return {};
	if(!granted)
	{
		phase = Phase::Ended;
		problem = VoiceProblem::MicrophoneDenied;
		return {};
	}
	phase = Phase::Joining;
	was_running = true;
	return {{.kind = Command::Kind::Start, .visit = visit, .party = party.id}};
}

PartyVoiceMachine::Commands PartyVoiceMachine::Report(uint64_t visit, const Status &reported)
{
	if(!Running() || visit != this->visit)
		return {};
	if(party.kind == Party::Kind::New && !reported.party_id.empty())
		started_party = reported.party_id;
	if(asked_muted == reported.microphone_muted)
		asked_muted.reset();
	std::erase_if(asked_members, [&reported](const auto &asked) {
		return std::ranges::none_of(reported.members, [&asked](const auto &member) {
			return member.account_id == asked.first && member.muted_by_you != asked.second;
		});
	});
	switch(reported.stage)
	{
		case VoiceChatStage::joining:
		case VoiceChatStage::connecting:
			phase = Phase::Joining;
			status = reported;
			break;
		case VoiceChatStage::live:
			phase = Phase::Live;
			status = reported;
			break;
		case VoiceChatStage::leaving:
			phase = Phase::Leaving;
			break;
		case VoiceChatStage::left:
		case VoiceChatStage::failed:
			// The visit's end says it
			break;
	}
	return HoldForGame();
}

// The game has the microphone, so the party must not hear it, also when a visit says it is on again
PartyVoiceMachine::Commands PartyVoiceMachine::HoldForGame()
{
	if(StreamChannel() != VoiceChannel::Game || asked_muted.value_or(status.microphone_muted))
		return {};
	asked_muted = true;
	return {{.kind = Command::Kind::SetMuted, .visit = visit, .muted = true}};
}

PartyVoiceMachine::Commands PartyVoiceMachine::End(uint64_t visit, std::optional<VoiceProblem> problem)
{
	if(!Busy() || visit != this->visit)
		return {};
	if(party.kind == Party::Kind::Rejoin && problem == VoiceProblem::JoinRefused)
		started_party.clear();
	phase = Phase::Ended;
	this->problem = problem;
	channel = VoiceChannel::Party;
	return {};
}

PartyVoiceMachine::Commands PartyVoiceMachine::Leave(bool asked)
{
	if(phase == Phase::AskingPermission)
	{
		phase = Phase::Off;
		return {};
	}
	if(!Running())
		return {};
	phase = Phase::Leaving;
	asked_to_leave = asked;
	return {{.kind = Command::Kind::Stop, .visit = visit}};
}

PartyVoiceMachine::Commands PartyVoiceMachine::SetMuted(bool muted)
{
	asked_muted = muted;
	return {{.kind = Command::Kind::SetMuted, .visit = visit, .muted = muted}};
}

PartyVoiceMachine::Commands PartyVoiceMachine::ToggleMute()
{
	if(!Running())
		return {};
	if(channel == VoiceChannel::Game)
	{
		party_muted = !party_muted;
		return {};
	}
	return SetMuted(!asked_muted.value_or(status.microphone_muted));
}

PartyVoiceMachine::Commands PartyVoiceMachine::ToggleMemberMute(uint64_t member)
{
	if(phase != Phase::Live)
		return {};
	const auto listed = std::ranges::find_if(status.members, [member](const auto &listed) {
		return listed.account_id == member && !listed.you;
	});
	if(listed == status.members.end())
		return {};
	const auto asked = asked_members.find(member);
	const bool muted = !(asked != asked_members.end() ? asked->second : listed->muted_by_you);
	asked_members[member] = muted;
	return {{.kind = Command::Kind::SetMemberMuted, .visit = visit, .member = member, .muted = muted}};
}

PartyVoiceMachine::Commands PartyVoiceMachine::Choose(VoiceChannel picked)
{
	if(!Running() || picked == channel)
		return {};
	const bool muted = asked_muted.value_or(status.microphone_muted);
	channel = picked;
	if(picked == VoiceChannel::Game)
	{
		party_muted = muted;
		return HoldForGame();
	}
	return muted == party_muted ? Commands{} : SetMuted(party_muted);
}

void PartyVoiceMachine::Dismiss()
{
	if(phase == Phase::Ended)
		phase = Phase::Off;
}
