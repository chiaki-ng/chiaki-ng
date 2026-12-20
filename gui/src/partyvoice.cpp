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
		const bool was_this = machine.Visit() == visit;
		Carry(machine.End(visit, problem));
		if(was_this && machine.EndsByItself())
		{
			stream_notice = Problem().isEmpty() ? tr("The voice chat ended.") : Problem();
			emit Changed();
		}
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
	ended_in_stream = false;
	Update();
}

void PartyVoiceChat::ConsoleJoined(const QString &party)
{
	if(!HandsOver(party))
		return;
	leave();
	stream_notice = tr("The voice chat is on your PS5 now.");
	emit Changed();
}

QString PartyVoiceChat::StreamNotice() const
{
	return stream_notice.isEmpty() || !keeps_stream_muted ? stream_notice : stream_notice + " " + tr("The stream's microphone is muted.");
}

void PartyVoiceChat::streamNoticeRead()
{
	stream_notice.clear();
	emit Changed();
}

void PartyVoiceChat::NewStream()
{
	ended_in_stream = false;
	keeps_stream_muted = false;
	streamNoticeRead();
}

void PartyVoiceChat::StreamUnmuted()
{
	if(std::exchange(keeps_stream_muted, false))
		emit Changed();
}

void PartyVoiceChat::AccountLeaves(const QString &account)
{
	if(!account.isEmpty() && account != account_id)
		return;
	visits.Leave();
	// What the visit still says belongs to nobody now
	machine = {};
	ended_in_stream = false;
	this->account.reset();
	account_id.clear();
	Update();
}

void PartyVoiceChat::Finish(std::function<void()> finished)
{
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
	visits.Leave();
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
		keeps_stream_muted = stream_channel == VoiceChannel::Party;
	}
	if(machine.Running())
	{
		ended_in_stream = false;
		keeps_stream_muted = false;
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
