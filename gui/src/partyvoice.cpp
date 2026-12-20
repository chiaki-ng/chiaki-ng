// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "partyvoice.h"

#include <QLoggingCategory>
#include <QPointer>
#include <QVariantMap>

#include <algorithm>
#include <utility>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

using libchiaking::party::VoiceChatStage;

PartyVoiceChat::PartyVoiceChat(std::shared_ptr<VoiceSound> sound, SignedIn signed_in, AskMicrophone ask_microphone, QObject *parent)
	: QObject(parent),
	signed_in(std::move(signed_in)),
	ask_microphone(std::move(ask_microphone)),
	visits(std::move(sound))
{
	connect(&visits, &PartyVisits::Reported, this, [this](quint64 visit, const PartyVisits::Status &status) {
		Carry(machine.Report(visit, status));
	});
	connect(&visits, &PartyVisits::Ended, this, [this](quint64 visit, std::optional<VoiceProblem> problem) {
		if(problem)
			qCWarning(chiakiGui) << "Party voice ended with problem" << static_cast<int>(*problem);
		else
			qCInfo(chiakiGui) << "Party voice ended";
		Carry(machine.End(visit, problem));
		// What is said already stays
		if(!machine.EndsByItself() || moved || !kept_reason.isEmpty())
			return;
		stream_notice = Problem().isEmpty() ? tr("The voice chat ended.") : Problem();
		// A console that joined the party by itself can be why, and then hears the stream's microphone
		if(machine.Problem() == VoiceProblem::Removed && muted_in_party)
			keeps_stream_muted = true;
		emit Changed();
	});
	connect(&visits, &PartyVisits::Idle, this, [this] {
		// It knows the core, which can close now, unless the next one already waits for the microphone
		if(!machine.Busy())
			account.reset();
		for(const auto &finished : std::exchange(when_finished, {}))
			finished();
	});
}

void PartyVoiceChat::SetAvailable(bool available)
{
	if(std::exchange(this->available, available) != available)
		emit AvailableChanged();
}

void PartyVoiceChat::SetHasMicrophone(bool has)
{
	if(std::exchange(has_microphone, has) != has)
		emit Changed();
}

QString PartyVoiceChat::Phase() const
{
	switch(machine.GetPhase())
	{
		case PartyVoiceMachine::Phase::AskingPermission: return QStringLiteral("asking");
		case PartyVoiceMachine::Phase::Joining:
			return machine.GetStatus().stage == VoiceChatStage::connecting ? QStringLiteral("connecting") : QStringLiteral("joining");
		case PartyVoiceMachine::Phase::Live: return QStringLiteral("live");
		case PartyVoiceMachine::Phase::Leaving: return QStringLiteral("leaving");
		case PartyVoiceMachine::Phase::Ended: return QStringLiteral("ended");
		case PartyVoiceMachine::Phase::Off: break;
	}
	return QStringLiteral("off");
}

QString PartyVoiceChat::Kind() const
{
	switch(machine.GetParty().kind)
	{
		case PartyVoiceMachine::Party::Kind::Existing: return QStringLiteral("existing");
		case PartyVoiceMachine::Party::Kind::Rejoin: return QStringLiteral("rejoin");
		case PartyVoiceMachine::Party::Kind::New: break;
	}
	return QStringLiteral("new");
}

QString PartyVoiceChat::Problem() const
{
	if(!kept_reason.isEmpty())
		return kept_reason;
	const auto problem = machine.Problem();
	if(!problem)
		return {};
	switch(*problem)
	{
		case VoiceProblem::Unavailable: return tr("Voice chat isn't available on this device.");
		case VoiceProblem::SignedOut: return tr("Sign in to PlayStation Network again to join voice chat.");
		case VoiceProblem::MicrophoneDenied:
#ifdef Q_OS_MACOS
			return tr("Allow chiaki-ng to use the microphone in System Settings to use voice chat.");
#else
			return tr("Allow chiaki-ng to use the microphone to use voice chat.");
#endif
		case VoiceProblem::JoinRefused: return tr("PlayStation Network didn't let you join this party.");
		case VoiceProblem::StartRefused: return tr("PlayStation Network didn't start the party. Try again.");
		case VoiceProblem::PartyUnreadable:
		case VoiceProblem::BridgeRefused:
		case VoiceProblem::ConnectionFailed: return tr("Couldn't connect to the party's voice chat. Try again.");
		case VoiceProblem::ConnectionLost: return tr("The voice chat connection was lost.");
		case VoiceProblem::Timeout: return tr("The voice chat didn't answer in time. Try again.");
		case VoiceProblem::PartyEnded: return tr("The party ended.");
		case VoiceProblem::Removed: return tr("PlayStation Network took you out of the party and didn't let you back in.");
		case VoiceProblem::LeaveIncomplete: return tr("You left the voice chat, but PlayStation Network may show you in the party for a while.");
	}
	return {};
}

QString PartyVoiceChat::Channel() const
{
	return machine.Channel() == VoiceChannel::Game ? QStringLiteral("game") : QStringLiteral("party");
}

void PartyVoiceChat::SetChannel(const QString &channel)
{
	Carry(machine.Choose(channel == QStringLiteral("game") ? VoiceChannel::Game : VoiceChannel::Party));
}

void PartyVoiceChat::join(const QString &party)
{
	if(when_finished.empty())
		Carry(machine.Join(++next_visit, party.toStdString()));
}

void PartyVoiceChat::startParty()
{
	if(when_finished.empty())
		Carry(machine.StartParty(++next_visit));
}

void PartyVoiceChat::rejoin()
{
	if(when_finished.empty())
		Carry(machine.Rejoin(++next_visit));
}

void PartyVoiceChat::leave()
{
	Carry(machine.Leave());
}

void PartyVoiceChat::toggleMute()
{
	Carry(machine.ToggleMute());
}

void PartyVoiceChat::toggleMemberMute(const QString &member)
{
	Carry(machine.ToggleMemberMute(member.toULongLong()));
}

void PartyVoiceChat::dismiss()
{
	machine.Dismiss();
	kept_reason.clear();
	ended_in_stream = false;
	reasonSeen();
	Update();
}

void PartyVoiceChat::ConsoleJoined(const QString &party)
{
	// It can be over here already, as an account's other device may take its place
	const bool was_here = !party.isEmpty() && std::exchange(moving, {}) == party && PartyId() == party
		&& !Running() && machine.GetPhase() != PartyVoiceMachine::Phase::AskingPermission;
	if(!HandsOver(party) && !was_here)
		return;
	machine.Leave();
	visits.Leave();
	moved = true;
	ended_in_stream = false;
	reason_seen = false;
	keeps_stream_muted = keeps_stream_muted || muted_in_party;
	stream_notice = tr("The voice chat is on your PS5 now.");
	Update();
}

void PartyVoiceChat::ConsoleJoins(const QString &party)
{
	moving = HandsOver(party) ? party : QString();
}

AfterVoice PartyVoiceChat::ForStream() const
{
	return keeps_stream_muted ? AfterVoice::Mute : machine.EndsByItself() ? AfterVoice::Stay : AfterVoice::Restore;
}

void PartyVoiceChat::streamNoticeRead()
{
	stream_notice.clear();
	reasonSeen();
	emit Changed();
}

void PartyVoiceChat::NewStream()
{
	if(!reason_seen)
		return;
	kept_reason.clear();
	ended_in_stream = false;
	keeps_stream_muted = false;
	streamNoticeRead();
}

void PartyVoiceChat::StreamUnmuted()
{
	keeps_stream_muted = false;
}

// Nobody here asked for it, so somebody may still talk to the party
void PartyVoiceChat::EndWithAccount()
{
	if(!machine.Running())
		return;
	kept_reason = tr("The voice chat ended because the account signed out.");
	stream_notice = kept_reason;
	machine.Leave(false);
	visits.Leave();
	Update();
}

void PartyVoiceChat::AccountLeaves(const QString &account, bool asked)
{
	if(!account.isEmpty() && account != account_id)
		return;
	// It ended by itself before or took the user's mute to the console, and nobody has seen that yet
	const bool unseen = !reason_seen && !machine.Running() && (machine.EndsByItself() || !kept_reason.isEmpty() || keeps_stream_muted);
	if(!asked)
		EndWithAccount();
	const bool stays = !asked || unseen;
	if(stays)
		kept_reason = Problem();
	visits.Leave();
	// What the visit still says belongs to nobody now
	machine = {};
	muted_in_party = false;
	moving.clear();
	if(!stays)
	{
		ended_in_stream = false;
		keeps_stream_muted = false;
		stream_notice.clear();
		kept_reason.clear();
	}
	this->account.reset();
	account_id.clear();
	Update();
}

void PartyVoiceChat::Finish(std::function<void()> finished, bool asked)
{
	if(!asked)
		EndWithAccount();
	if(!visits.Busy())
	{
		// One that still asks for the microphone must not start later
		leave();
		account.reset();
		finished();
		return;
	}
	when_finished.push_back(std::move(finished));
	leave();
	// A party that doesn't answer isn't waited for long, though the core can take some seconds more to close its connection
	visits.FinishSoon();
}

void PartyVoiceChat::FinishNow(std::chrono::milliseconds patience)
{
	leave();
	visits.Finish(patience);
}

void PartyVoiceChat::Carry(const PartyVoiceMachine::Commands &commands)
{
	using CommandKind = PartyVoiceMachine::Command::Kind;
	for(const auto &command : commands)
	{
		switch(command.kind)
		{
			case CommandKind::AskPermission:
				// From here on only what becomes of this one is said
				kept_reason.clear();
				account = signed_in();
				if(!account)
				{
					machine.End(command.visit, VoiceProblem::SignedOut);
					break;
				}
				account_id = account->id;
				has_microphone = true;
				// Seen as asking, also when the answer is there at once
				Update();
				ask_microphone([self = QPointer(this), visit = command.visit](bool granted) {
					if(self)
						self->Carry(self->machine.Permission(visit, granted));
				});
				break;
			case CommandKind::Start:
				if(account)
					visits.Start(command.visit, account->open(command.party));
				else
					machine.End(command.visit, VoiceProblem::SignedOut);
				break;
			case CommandKind::Stop:
				visits.Leave();
				break;
			case CommandKind::SetMuted:
				visits.SetMuted(command.muted);
				break;
			case CommandKind::SetMemberMuted:
				visits.SetMemberMuted(command.member, command.muted);
				break;
		}
	}
	Update();
}

void PartyVoiceChat::Update()
{
	// Not again for one whose reason was seen while it still ended
	if(const bool ends = machine.EndsByItself(); std::exchange(ends_by_itself, ends) != ends && ends)
	{
		ended_in_stream = true;
		// Who had the microphone until now
		keeps_stream_muted = stream_channel == VoiceChannel::Party || (!kept_reason.isEmpty() && muted_in_party);
	}
	if(machine.Running())
	{
		ended_in_stream = false;
		keeps_stream_muted = false;
		kept_reason.clear();
		muted_in_party = machine.MicrophoneMuted();
		moved = false;
		reason_seen = false;
		stream_notice.clear();
	}
	QVariantList listed;
	if(machine.Running())
	{
		for(const auto &member : machine.GetStatus().members)
		{
			listed.append(QVariantMap{
				{"id", QString::number(member.account_id)},
				{"name", QString::fromStdString(member.online_id)},
				{"you", member.you},
				{"heard", member.heard},
				{"talking", member.talking},
				{"muted", member.muted},
				{"mutedByYou", member.muted_by_you},
				{"mutedYou", member.muted_you}});
		}
	}
	if(listed != members)
	{
		members = listed;
		emit MembersChanged();
	}
	emit Changed();
	const auto now = machine.StreamChannel();
	if(std::exchange(stream_channel, now) != now)
		emit StreamChannelChanged();
}
