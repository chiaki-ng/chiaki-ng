// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnalerts.h"
#include "psnmessages.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace consoles = libchiaking::consoles;

static QStringList Normalized(QStringList senders)
{
	senders.removeAll(QString());
	senders.removeDuplicates();
	senders.sort();
	return senders.mid(0, PsnAlertSettings::MutedLimit);
}

void PsnAlertSettings::SetMuted(const QString &sender, bool mute)
{
	if(mute)
		muted.append(sender);
	else
		muted.removeAll(sender);
	muted = Normalized(muted);
}

PsnAlertSettings PsnAlertSettings::FromJson(const QByteArray &json)
{
	const QJsonObject saved = QJsonDocument::fromJson(json).object();
	PsnAlertSettings settings;
	settings.invitations = saved.value("invitations").toBool(true);
	settings.messages = saved.value("messages").toBool(true);
	for(const auto &sender : saved.value("muted").toArray())
		settings.muted.append(sender.toString());
	settings.muted = Normalized(settings.muted);
	return settings;
}

QByteArray PsnAlertSettings::ToJson() const
{
	return QJsonDocument(QJsonObject{{"invitations", invitations}, {"messages", messages}, {"muted", QJsonArray::fromStringList(muted)}}).toJson(QJsonDocument::Compact);
}

bool PsnAlertGate::HasRoom(qint64 now_ms)
{
	shown.removeIf([now_ms](qint64 at) { return now_ms - at >= AllWindowMs; });
	return shown.size() < AllLimit;
}

PsnAlertGate::Decision PsnAlertGate::Admit(const QString &sender, bool invitation, const PsnAlertSettings &settings, qint64 now_ms)
{
	if(!settings.Wants(sender, invitation))
		return {Answer::Unwanted};
	// Windows that are over say nothing any more
	recent.removeIf([now_ms](const auto &it) {
		return now_ms - it.value().shown_ms >= (it.key().startsWith(QLatin1Char('i')) ? InvitationWindowMs : MessageWindowMs);
	});
	const QString key = KeyOf(sender, invitation);
	if(const auto it = recent.find(key); it != recent.end())
		return {Answer::Repeated, ++it->count};
	if(!HasRoom(now_ms))
		return {Answer::Busy};
	recent.insert(key, {now_ms, 1});
	shown.append(now_ms);
	return {Answer::Show};
}

bool PsnAlertGate::AdmitSummary(const QString &sender, const PsnAlertSettings &settings, qint64 now_ms)
{
	if(!settings.Wants(sender, false) || !HasRoom(now_ms))
		return false;
	recent.insert(KeyOf(sender, false), {now_ms, 1});
	shown.append(now_ms);
	return true;
}

qint64 PsnAlertGate::Remaining(const QString &sender, qint64 now_ms) const
{
	const auto it = recent.find(KeyOf(sender, false));
	return it == recent.end() ? 0 : std::max<qint64>(0, MessageWindowMs - (now_ms - it->shown_ms));
}

// Hands on what the core tells on its watching thread
class PsnAlerts::Watcher : public consoles::AlertWatcher
{
	public:
		explicit Watcher(std::function<void(Arrival)> tell) : tell(std::move(tell)) {}
		void on_invitation(const consoles::GameInvitation &invitation) override
		{
			const bool party = invitation.kind == consoles::GameInvitation::Kind::party;
			tell({party ? Arrival::Kind::Party : Arrival::Kind::Game, invitation.inviter, invitation.session_id, {}, invitation.session_name});
		}
		void on_message(const consoles::MessageAlert &message) override
		{
			tell({Arrival::Kind::Message, message.sender, message.group_id, message.thread_id, {}});
		}
		void on_party_invitation(const consoles::PartyInvitationAlert &party) override
		{
			tell({Arrival::Kind::Party, party.sender, party.session_id, {}, {}});
		}

	private:
		std::function<void(Arrival)> tell;
};

PsnAlerts::PsnAlerts(PsnMessages *conversations, Pace pace, QObject *parent)
	: QObject(parent), pace(pace), conversations(conversations), call(this, &pool), again_ms(pace.again_ms)
{
	// One listens, and the one before it may need a moment to end
	pool.setMaxThreadCount(2);
	clock.start();
	for(auto *timer : {&again_timer, &shown_timer, &list_timer})
		timer->setSingleShot(true);
	connect(&again_timer, &QTimer::timeout, this, &PsnAlerts::Listen);
	connect(&list_timer, &QTimer::timeout, this, [this] {
		if(list_wanted)
			WantInvitations();
	});
	connect(&shown_timer, &QTimer::timeout, this, [this] {
		queue.removeFirst();
		if(!queue.isEmpty())
			shown_timer.start(this->pace.shown_ms);
		emit shownChanged();
	});
}

PsnAlerts::~PsnAlerts()
{
	call.Cancel();
	pool.waitForDone();
}

void PsnAlerts::SetService(std::shared_ptr<PsnService> service)
{
	if(!service && !this->service)
		return;
	call.Cancel();
	this->service = std::move(service);
	again_timer.stop();
	shown_timer.stop();
	list_timer.stop();
	list_wanted = false;
	again_ms = pace.again_ms;
	ForgetHeld();
	gate = {};
	known.clear();
	entries.clear();
	unseen = 0;
	queue.clear();
	emit entriesChanged();
	emit shownChanged();
	if(this->service)
		Listen();
}

void PsnAlerts::RenewService(std::shared_ptr<PsnService> service)
{
	this->service = std::move(service);
	again_ms = pace.again_ms;
	Listen();
}

void PsnAlerts::SetStreaming(bool streaming)
{
	this->streaming = streaming;
	// Invitations are listed for the library, so that waits until it is back
	if(!streaming && list_wanted && !list_timer.isActive())
		WantInvitations();
}

void PsnAlerts::Listen()
{
	again_timer.stop();
	if(!service)
		return;
	began_ms = clock.elapsed();
	call.StartTelling<Arrival>([service = service](const PsnService::StopToken &stop, std::function<void(Arrival)> tell) {
		Watcher watcher(std::move(tell));
		return service->Watch(watcher, stop);
	}, [this](const Arrival &arrival) { Arrived(arrival); }, [this](const PsnService::Answer<void> &answer) {
		Ended(answer ? nullptr : &answer.error());
	});
	// Those that came while nobody listened
	WantInvitations();
}

void PsnAlerts::Ended(const libchiaking::users::Unanswered *why)
{
	// Nothing to hear until the sign-in is renewed
	if(why && PsnTroubleOf(*why) == PsnTrouble::SignIn)
		return;
	if(clock.elapsed() - began_ms >= pace.worked_ms)
		again_ms = pace.again_ms;
	again_timer.start(again_ms);
	again_ms = std::min(again_ms * 2, pace.longest_ms);
}

void PsnAlerts::WantInvitations()
{
	list_wanted = true;
	if(streaming || list_timer.isActive())
		return;
	list_wanted = false;
	list_timer.start(pace.list_ms);
	// Not from within the sign-in that is just being set
	QMetaObject::invokeMethod(this, [this] { if(service) emit invitationsWanted(); }, Qt::QueuedConnection);
}

void PsnAlerts::Arrived(const Arrival &arrival)
{
	const bool message = arrival.kind == Arrival::Kind::Message;
	const QString sender = PsnName(arrival.sender);
	const QString id = QString::fromStdString(arrival.id);
	const QString thread = QString::fromStdString(arrival.thread);
	if(message)
	{
		// The conversation on the screen shows it by itself
		if(conversations->Arrived(id, thread) && !streaming)
			return;
	}
	else
	{
		WantInvitations();
		// Party invitations are both pushed and listed
		if(known.contains(id))
			return;
		known.insert(id);
	}

	const auto decision = gate.Admit(sender, !message, settings, Now());
	const bool repeated = decision.answer == PsnAlertGate::Answer::Repeated;
	if(message)
	{
		if(repeated)
		{
			const auto earlier = std::ranges::find_if(entries, [&sender](const Entry &entry) { return entry.sender == sender; });
			if(earlier != entries.end())
				entries.erase(earlier);
		}
		entries.prepend({QStringLiteral("message:%1").arg(++last_key), sender, id, thread, QDateTime::currentMSecsSinceEpoch(), decision.count});
		if(entries.size() > EntryLimit)
			entries.resize(EntryLimit);
		if(!IsListShown() && decision.answer != PsnAlertGate::Answer::Unwanted)
			unseen++;
		emit entriesChanged();
	}
	if(decision.answer == PsnAlertGate::Answer::Show)
		Raise(message ? QStringLiteral("message") : arrival.kind == Arrival::Kind::Party ? QStringLiteral("party") : QStringLiteral("game"),
			sender, PsnName(arrival.session_name), 1);
	else if(repeated && message)
		Hold(sender);
}

void PsnAlerts::Raise(const QString &kind, const QString &sender, const QString &session, int count)
{
	queue.append(QVariantMap{{"kind", kind}, {"sender", sender}, {"session", session}, {"count", count}});
	if(queue.size() == 1)
	{
		shown_timer.start(pace.shown_ms);
		emit shownChanged();
	}
	emit raised();
}

void PsnAlerts::Hold(const QString &sender)
{
	auto &waiting = held[sender];
	if(waiting.count++ > 0)
		return;
	waiting.timer = new QTimer(this);
	waiting.timer->setSingleShot(true);
	connect(waiting.timer, &QTimer::timeout, this, [this, sender] {
		const Held over = held.take(sender);
		over.timer->deleteLater();
		// With the one that was shown
		if(!IsListShown() && gate.AdmitSummary(sender, settings, Now()))
			Raise(QStringLiteral("message"), sender, QString(), over.count + 1);
	});
	waiting.timer->start(static_cast<int>(gate.Remaining(sender, Now()) / pace.speed) + 1);
}

void PsnAlerts::ForgetHeld()
{
	for(const auto &waiting : held)
		delete waiting.timer;
	held.clear();
}

QVariantList PsnAlerts::Entries() const
{
	QVariantList list;
	for(const auto &entry : entries)
		list.append(QVariantMap{{"key", entry.key}, {"sender", entry.sender}, {"group", entry.group}, {"thread", entry.thread},
			{"sent", entry.sent}, {"count", entry.count}});
	return list;
}

void PsnAlerts::setListShown(bool shown)
{
	list_shown = shown;
	if(!shown)
		return;
	ForgetHeld();
	if(unseen > 0)
	{
		unseen = 0;
		emit entriesChanged();
	}
	// Whoever looks doesn't wait for the next try
	if(again_timer.isActive())
		Listen();
}

void PsnAlerts::clear()
{
	ForgetHeld();
	if(entries.isEmpty() && unseen == 0)
		return;
	entries.clear();
	unseen = 0;
	emit entriesChanged();
}

void PsnAlerts::remove(const QString &key)
{
	if(entries.removeIf([&key](const Entry &entry) { return entry.key == key; }) > 0)
		emit entriesChanged();
}

void PsnAlerts::SetSettings(const PsnAlertSettings &settings)
{
	this->settings = settings;
	emit settingsChanged();
}

void PsnAlerts::Change(const PsnAlertSettings &changed)
{
	if(changed.invitations == settings.invitations && changed.messages == settings.messages && changed.muted == settings.muted)
		return;
	settings = changed;
	// What nobody wants any more doesn't come up after that
	const auto first = Shown();
	queue.removeIf([this](const QVariantMap &alert) { return !settings.Wants(alert["sender"].toString(), alert["kind"] != QStringLiteral("message")); });
	if(Shown() != first)
	{
		shown_timer.stop();
		if(!queue.isEmpty())
			shown_timer.start(pace.shown_ms);
		emit shownChanged();
	}
	emit settingsChanged();
}

void PsnAlerts::SetInvitations(bool wanted)
{
	auto changed = settings;
	changed.invitations = wanted;
	Change(changed);
}

void PsnAlerts::SetMessages(bool wanted)
{
	auto changed = settings;
	changed.messages = wanted;
	Change(changed);
}

void PsnAlerts::setMuted(const QString &sender, bool mute)
{
	auto changed = settings;
	changed.SetMuted(sender, mute);
	Change(changed);
}
