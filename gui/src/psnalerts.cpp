// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnalerts.h"
#include "psnmessages.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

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

PsnAlertGate::Decision PsnAlertGate::Admit(const QString &sender, bool invitation, const PsnAlertSettings &settings, qint64 now_ms, const QString &conversation)
{
	if(!settings.Wants(sender, invitation))
		return {Answer::Unwanted};
	// Windows that are over say nothing any more
	recent.removeIf([now_ms](const auto &it) {
		return now_ms - it.value().shown_ms >= (it.key().startsWith(QLatin1Char('i')) ? InvitationWindowMs : MessageWindowMs);
	});
	const QString key = KeyOf(sender, invitation, conversation);
	if(const auto it = recent.find(key); it != recent.end())
		return {Answer::Repeated, ++it->count};
	if(!HasRoom(now_ms))
		return {Answer::Busy};
	recent.insert(key, {now_ms, 1, conversation});
	shown.append(now_ms);
	return {Answer::Show};
}

bool PsnAlertGate::AdmitSummary(const QString &sender, const PsnAlertSettings &settings, qint64 now_ms, const QString &conversation)
{
	if(!settings.Wants(sender, false) || !HasRoom(now_ms))
		return false;
	recent.insert(KeyOf(sender, false, conversation), {now_ms, 1, conversation});
	shown.append(now_ms);
	return true;
}

qint64 PsnAlertGate::Remaining(const QString &sender, qint64 now_ms, const QString &conversation) const
{
	const auto it = recent.find(KeyOf(sender, false, conversation));
	return it == recent.end() ? 0 : std::max<qint64>(0, MessageWindowMs - (now_ms - it->shown_ms));
}

void PsnAlertGate::CountAnew(const QString &conversation)
{
	for(auto &one : recent)
		if(conversation.isEmpty() || one.conversation == conversation)
			one.count = 0;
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

PsnAlerts::PsnAlerts(PsnMessages *conversations, Pace pace, std::shared_ptr<PsnPause> pause, QObject *parent)
	: QObject(parent), pace(pace), pause(std::move(pause)), conversations(conversations), call(this, &pool), again_ms(pace.again_ms), list_again_ms(pace.list_ms)
{
	// One listens, and the one before it may need a moment to end
	pool.setMaxThreadCount(2);
	clock.start();
	for(auto *timer : {&again_timer, &shown_timer, &list_timer})
		timer->setSingleShot(true);
	connect(&again_timer, &QTimer::timeout, this, [this] {
		hurried = false;
		Listen();
	});
	connect(conversations, &PsnMessages::openChanged, this, &PsnAlerts::Look);
	this->pause->WhenCutShort([self = QPointer(this)] {
		if(!self)
			return;
		if(self->again_timer.isActive())
			self->Listen();
		if(self->list_wanted)
		{
			self->list_timer.stop();
			self->WantInvitations();
		}
	});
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
	list_again_ms = pace.list_ms;
	list_failed = false;
	hurried = false;
	ForgetHeld();
	gate = {};
	known.clear();
	entries.clear();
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
	list_again_ms = pace.list_ms;
	hurried = false;
	if(list_wanted)
		list_timer.stop();
	Listen();
}

void PsnAlerts::SetStreaming(bool streaming)
{
	Look();
	this->streaming = streaming;
	// Invitations are listed for the library, so that waits until it is back
	if(!streaming && list_wanted && !list_timer.isActive())
		WantInvitations();
	Look();
}

void PsnAlerts::SetAway(bool away)
{
	Look();
	this->away = away;
	Look();
}

void PsnAlerts::Listen()
{
	again_timer.stop();
	if(!service)
		return;
	if(pause->IsOn())
	{
		again_timer.start(pause->Left() + 1);
		return;
	}
	began_ms = clock.elapsed();
	asked_ms = pause->Now();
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
	const auto trouble = why ? PsnTroubleOf(*why) : PsnTrouble::None;
	// Nothing to hear until the sign-in is renewed
	if(trouble == PsnTrouble::SignIn)
		return;
	// One that listened for long was refused only now
	static constexpr qint64 ANSWER_MS = 30000;
	if(trouble == PsnTrouble::SlowDown)
		pause->SlowDown(std::max(asked_ms, pause->Now() - ANSWER_MS));
	if(clock.elapsed() - began_ms >= pace.worked_ms)
	{
		again_ms = pace.again_ms;
		hurried = false;
	}
	again_timer.start(std::max(again_ms, pause->Left() + 1));
	again_ms = std::min(again_ms * 2, pace.longest_ms);
}

void PsnAlerts::WantInvitations()
{
	list_wanted = true;
	if(streaming || list_timer.isActive())
		return;
	if(pause->IsOn())
	{
		list_timer.start(pause->Left() + 1);
		return;
	}
	list_wanted = false;
	list_failed = false;
	list_timer.start(pace.list_ms);
	// Not from within the sign-in that is just being set
	QMetaObject::invokeMethod(this, [this] { if(service) emit invitationsWanted(); }, Qt::QueuedConnection);
}

bool PsnAlerts::BeginListing()
{
	if(!service)
		return true;
	if(pause->IsOn())
	{
		list_timer.stop();
		WantInvitations();
		return false;
	}
	list_wanted = false;
	list_failed = false;
	list_timer.start(pace.list_ms);
	return true;
}

void PsnAlerts::Listed(qint64 asked, PsnTrouble trouble)
{
	if(!service)
		return;
	if(trouble == PsnTrouble::None)
	{
		list_again_ms = pace.list_ms;
		pause->Worked(asked);
		return;
	}
	// Listed as soon as the sign-in is renewed
	if(trouble == PsnTrouble::SignIn)
		return;
	if(trouble == PsnTrouble::SlowDown)
		pause->SlowDown(asked);
	list_wanted = true;
	list_failed = true;
	list_again_ms = std::min(list_again_ms * 2, pace.longest_ms);
	list_timer.start(std::max(list_again_ms, pause->Left() + 1));
}

void PsnAlerts::Arrived(const Arrival &arrival)
{
	const bool message = arrival.kind == Arrival::Kind::Message;
	const QString sender = PsnName(arrival.sender);
	const QString id = QString::fromStdString(arrival.id);
	const QString thread = QString::fromStdString(arrival.thread);
	// Without a conversation to go by, messages belong together by the sender, and without one not at all
	const QString key = !message ? QString() : QStringLiteral("message:") + (!id.isEmpty() && !thread.isEmpty() ? id + QLatin1Char('\n') + thread
		: !sender.isEmpty() ? QLatin1Char('\n') + sender : QString::number(++last_key));
	if(message)
	{
		// The conversation on the screen shows it by itself
		if(conversations->Arrived(id, thread) && !streaming && !away)
			return;
	}
	else
	{
		// There is something to list now. After being asked to slow down it waits all the same.
		if(list_failed)
			list_timer.stop();
		WantInvitations();
		// Party invitations are both pushed and listed
		if(known.contains(id))
			return;
		known.insert(id);
	}

	const auto decision = gate.Admit(sender, !message, settings, Now(), key);
	if(message)
		Keep(key, sender, id, thread, decision.answer != PsnAlertGate::Answer::Unwanted);
	if(decision.answer == PsnAlertGate::Answer::Show)
		Raise(message ? QStringLiteral("message") : arrival.kind == Arrival::Kind::Party ? QStringLiteral("party") : QStringLiteral("game"),
			sender, PsnName(arrival.session_name), 1, key);
	else if(decision.answer == PsnAlertGate::Answer::Repeated && message)
		Hold(sender, key, decision.count);
}

// One row for a conversation, which keeps its key as more arrives
void PsnAlerts::Keep(const QString &key, const QString &sender, const QString &group, const QString &thread, bool wanted)
{
	Entry entry;
	if(const auto earlier = std::ranges::find(entries, key, &Entry::key); earlier != entries.end())
	{
		if(!earlier->read)
			entry = *earlier;
		entries.erase(earlier);
	}
	entry.key = key;
	entry.sender = sender;
	entry.group = group;
	entry.thread = thread;
	entry.sent = QDateTime::currentMSecsSinceEpoch();
	entry.count++;
	if(!entry.senders.contains(sender))
		entry.senders.append(sender);
	if(wanted && !IsListShown())
		entry.unseen++;
	entries.prepend(entry);
	if(entries.size() > EntryLimit)
	{
		// What nobody wants to be told of makes room first
		const auto unwanted = std::find_if(entries.crbegin(), entries.crend(), [this](const Entry &one) {
			return std::ranges::none_of(one.senders, [this](const QString &who) { return settings.Wants(who, false); });
		});
		entries.remove(unwanted == entries.crend() ? entries.size() - 1 : std::distance(unwanted, entries.crend()) - 1);
	}
	emit entriesChanged();
}

int PsnAlerts::Unseen() const
{
	int unseen = 0;
	for(const auto &entry : entries)
		unseen += entry.unseen;
	return unseen;
}

void PsnAlerts::Look()
{
	if(streaming || away)
		return;
	if(!conversations->OpenGroup().isEmpty())
		SeeConversation(QStringLiteral("message:%1\n%2").arg(conversations->OpenGroup(), conversations->OpenThread()));
	if(!list_shown)
		return;
	ForgetHeld();
	gate.CountAnew();
	Withdraw([](const QVariantMap &alert) { return alert["kind"] == QStringLiteral("message"); });
	if(Unseen() == 0)
		return;
	for(auto &entry : entries)
		entry.unseen = 0;
	emit entriesChanged();
}

void PsnAlerts::DropTold(const QString &key)
{
	held.removeIf([&key](const auto &waiting) {
		if(waiting.value().conversation != key)
			return false;
		delete waiting.value().timer;
		return true;
	});
	gate.CountAnew(key);
	Withdraw([&key](const QVariantMap &alert) { return alert["conversation"] == key; });
}

void PsnAlerts::SeeConversation(const QString &key)
{
	DropTold(key);
	const auto entry = std::ranges::find(entries, key, &Entry::key);
	if(entry == entries.end() || entry->read)
		return;
	entry->read = true;
	entry->unseen = 0;
	emit entriesChanged();
}

void PsnAlerts::Raise(const QString &kind, const QString &sender, const QString &session, int count, const QString &conversation)
{
	queue.append(QVariantMap{{"kind", kind}, {"sender", sender}, {"session", session}, {"count", count}, {"conversation", conversation}});
	if(queue.size() == 1)
	{
		shown_timer.start(pace.shown_ms);
		emit shownChanged();
	}
	emit raised();
}

void PsnAlerts::Hold(const QString &sender, const QString &conversation, int count)
{
	const QString key = sender + QLatin1Char('\n') + conversation;
	auto &waiting = held[key];
	// With the one that was shown, unless that was seen
	waiting.count = count;
	if(waiting.timer)
		return;
	waiting.conversation = conversation;
	waiting.timer = new QTimer(this);
	waiting.timer->setSingleShot(true);
	connect(waiting.timer, &QTimer::timeout, this, [this, sender, key] {
		const Held over = held.take(key);
		over.timer->deleteLater();
		if(!IsListShown() && gate.AdmitSummary(sender, settings, Now(), over.conversation))
			Raise(QStringLiteral("message"), sender, QString(), over.count, over.conversation);
	});
	waiting.timer->start(static_cast<int>(gate.Remaining(sender, Now(), conversation) / pace.speed) + 1);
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
		list.append(QVariantMap{{"key", entry.key}, {"sender", entry.sender}, {"others", entry.senders.size() > 1}, {"group", entry.group}, {"thread", entry.thread},
			{"sent", entry.sent}, {"count", entry.count}});
	return list;
}

void PsnAlerts::setListShown(bool shown)
{
	// What came while it was open was seen
	Look();
	list_shown = shown;
	if(!shown)
		return;
	Look();
	// Whoever looks doesn't wait for the next try, but looking again and again doesn't try each time
	if(again_timer.isActive() && !hurried && !pause->IsOn())
	{
		hurried = true;
		Listen();
	}
}

void PsnAlerts::clear()
{
	ForgetHeld();
	gate.CountAnew();
	if(entries.isEmpty())
		return;
	entries.clear();
	emit entriesChanged();
}

void PsnAlerts::remove(const QString &key)
{
	if(entries.removeIf([&key](const Entry &entry) { return entry.key == key; }) == 0)
		return;
	DropTold(key);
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
	Withdraw([this](const QVariantMap &alert) { return !settings.Wants(alert["sender"].toString(), alert["kind"] != QStringLiteral("message")); });
	emit settingsChanged();
}

void PsnAlerts::Withdraw(const std::function<bool(const QVariantMap &)> &unwanted)
{
	const bool first = !queue.isEmpty() && unwanted(queue.first());
	queue.removeIf(unwanted);
	if(!first)
		return;
	shown_timer.stop();
	if(!queue.isEmpty())
		shown_timer.start(pace.shown_ms);
	emit shownChanged();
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
