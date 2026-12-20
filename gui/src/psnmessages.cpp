// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnmessages.h"

#include <QLocale>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace messages = libchiaking::messages;

namespace
{

constexpr qsizetype MOST_LINKS = 5;
// Pages read further back to find out whether a reply arrived
constexpr int MOST_OLDER = 5;

qint64 MillisecondsOf(messages::MessageTime time)
{
	return static_cast<qint64>(std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count());
}

bool Before(const messages::ChatMessage &a, const messages::ChatMessage &b)
{
	return a.sent != b.sent ? a.sent < b.sent : a.id < b.id;
}

QString TitleOf(const messages::Conversation &conversation)
{
	if(const QString name = PsnName(conversation.name); !name.isEmpty())
		return name;
	QStringList names;
	for(const auto &member : conversation.members)
	{
		if(const QString name = PsnName(member.online_id); !name.isEmpty())
			names.append(name);
	}
	return QLocale().createSeparatedList(names);
}

}

QStringList LinksIn(const QString &text)
{
	static const QRegularExpression address(QStringLiteral("\\bhttps?://[^\\s<>\"\\p{Cc}\\p{Cf}]+"),
			QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
	QStringList links;
	for(auto found = address.globalMatch(text); found.hasNext() && links.size() < MOST_LINKS;)
	{
		QString link = found.next().captured();
		// What ends the sentence around it
		while(!link.isEmpty() && QStringLiteral(".,;:!?'*").contains(link.back()))
			link.chop(1);
		if(link.endsWith(QLatin1Char(')')) && link.count(QLatin1Char('(')) < link.count(QLatin1Char(')')))
			link.chop(1);
		const QUrl url(link, QUrl::StrictMode);
		// A name before the host makes an address look like another site's
		if(!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty())
			continue;
		const QString full = url.toString(QUrl::FullyEncoded);
		if(!links.contains(full))
			links.append(full);
	}
	return links;
}

QVariant ChatMessagesModel::data(const QModelIndex &index, int role) const
{
	if(!checkIndex(index, CheckIndexOption::IndexIsValid))
		return QVariant();
	const auto &message = messages[static_cast<size_t>(index.row())];
	const bool is_text = message.kind == messages::ChatMessage::Kind::text;
	switch(role)
	{
		case MessageIdRole: return QString::fromStdString(message.id);
		case TextRole: return is_text ? QString::fromStdString(message.text) : QString();
		case IsTextRole: return is_text;
		case SenderRole: return PsnName(message.sender);
		case FromUserRole: return message.from_user;
		case SentRole: return MillisecondsOf(message.sent);
		case LinksRole: return is_text ? LinksIn(QString::fromStdString(message.text)) : QStringList();
		default: return QVariant();
	}
}

QHash<int, QByteArray> ChatMessagesModel::roleNames() const
{
	return {
		{MessageIdRole, "messageId"},
		{TextRole, "messageText"},
		{IsTextRole, "isText"},
		{SenderRole, "sender"},
		{FromUserRole, "fromUser"},
		{SentRole, "sent"},
		{LinksRole, "links"}
	};
}

void ChatMessagesModel::Merge(const std::vector<messages::ChatMessage> &more)
{
	const auto before = messages.size();
	emit merging();
	for(const auto &message : more)
	{
		// It couldn't be told from another
		if(message.id.empty())
			continue;
		const auto known = std::ranges::find(messages, message.id, &messages::ChatMessage::id);
		if(known != messages.end())
		{
			const int row = static_cast<int>(known - messages.begin());
			if(known->sent == message.sent)
			{
				*known = message;
				emit dataChanged(index(row), index(row));
				continue;
			}
			// One sent from here gets PlayStation Network's time, which may be another place
			beginRemoveRows({}, row, row);
			messages.erase(known);
			endRemoveRows();
		}
		const auto place = std::ranges::upper_bound(messages, message, Before);
		const int row = static_cast<int>(place - messages.begin());
		beginInsertRows({}, row, row);
		messages.insert(place, message);
		endInsertRows();
	}
	if(messages.size() != before)
		emit countChanged();
	emit merged();
}

int ChatMessagesModel::indexOf(const QString &id) const
{
	const auto found = std::ranges::find(messages, id.toStdString(), &messages::ChatMessage::id);
	return found == messages.end() ? -1 : static_cast<int>(found - messages.begin());
}

void ChatMessagesModel::Clear()
{
	if(messages.empty())
		return;
	beginResetModel();
	messages.clear();
	endResetModel();
	emit countChanged();
}

PsnMessages::PsnMessages(QThreadPool *pool, QObject *parent) : PsnMessages(pool, parent, Pace()) {}

PsnMessages::PsnMessages(QThreadPool *pool, QObject *parent, Pace pace, std::shared_ptr<PsnPause> pause)
	: QObject(parent),
	pool(pool),
	pace(pace),
	list_call(this, pool),
	chat(this),
	read_call(this, pool),
	older_call(this, pool),
	last_read_ms(-pace.apart_ms),
	reads_left(pace.burst),
	pause(pause ? std::move(pause) : std::make_shared<PsnPause>(pace.pause_ms, pace.longest_pause_ms))
{
	clock.start();
	arrival_timer.setSingleShot(true);
	// What waited for the pause to pass needn't any longer
	this->pause->WhenCutShort([this] {
		arrival_timer.stop();
		ScheduleArrivals();
	});
	again_timer.setSingleShot(true);
	connect(&again_timer, &QTimer::timeout, this, &PsnMessages::SendWaiting);
	connect(&arrival_timer, &QTimer::timeout, this, &PsnMessages::ReadArrivals);
	for(const auto changed : {&PsnMessages::draftChanged, &PsnMessages::unsentChanged, &PsnMessages::readingChanged, &PsnMessages::openChanged})
		connect(this, changed, this, &PsnMessages::readyChanged);
}

void PsnMessages::SetService(std::shared_ptr<PsnService> service)
{
	if(!service && !this->service)
		return;
	this->service = std::move(service);
	list_call.Cancel();
	talks.clear();
	seen.clear();
	conversations.clear();
	listed = false;
	list_failure.clear();
	close();
	arrival_timer.stop();
	open_arrived = false;
	list_arrived = false;
	pause->Reset();
	emit availableChanged();
	emit conversationsChanged();
	emit listingChanged();
}

void PsnMessages::SetAside()
{
	for(auto &[key, talk] : talks)
	{
		const auto reply = std::ranges::find(talk->unsent, talk->sending, &Outgoing::id);
		int looking = 0;
		if(talk->sending && reply != talk->unsent.end())
		{
			// Nobody hears any more what becomes of one that went out
			if(!talk->stage->compare_exchange_strong(looking, 2))
			{
				reply->unsure = true;
				reply->tried_ms = clock.elapsed();
			}
			reply->failure = reply->failed_before.isEmpty() ? NameOf(PsnTrouble::Unavailable) : reply->failed_before;
		}
		talk->sending = 0;
		talk->send.Cancel();
		talk->mark.Cancel();
	}
	aside = std::exchange(talks, {});
}

void PsnMessages::TakeBack()
{
	talks = std::exchange(aside, {});
	emit conversationsChanged();
}

QString PsnMessages::Failed(const libchiaking::users::Unanswered &why, qint64 asked)
{
	const auto trouble = PsnTroubleOf(why);
	if(trouble == PsnTrouble::SlowDown)
		pause->SlowDown(asked);
	return NameOf(trouble);
}

void PsnMessages::RenewService(std::shared_ptr<PsnService> service)
{
	this->service = std::move(service);
	// What only the old sign-in kept from being read
	const QString sign_in = NameOf(PsnTrouble::SignIn);
	// And what is on its way, as the old one would still answer it
	if(read_call.IsRunning() || (!open_key.isEmpty() && read_failure == sign_in))
		Read();
	if(older_call.IsRunning() || older_failure == sign_in)
	{
		older_call.Cancel();
		loadOlder();
	}
	if(list_call.IsRunning() || (list_shown && list_failure == sign_in))
	{
		list_call.Cancel();
		refresh();
	}
}

void PsnMessages::Worked(qint64 asked)
{
	pause->Worked(asked);
}

QString PsnMessages::KeyOf(const std::string &group, const std::string &thread)
{
	return QString::fromStdString(group) + QLatin1Char('/') + QString::fromStdString(thread);
}

QVariantList PsnMessages::Conversations() const
{
	QVariantList shown;
	for(const auto &conversation : conversations)
	{
		const QString key = KeyOf(conversation.group_id, conversation.thread_id);
		QStringList accounts;
		for(const auto &member : conversation.members)
			accounts.append(QString::fromStdString(member.account_id));
		const auto talk = talks.find(key);
		shown.append(QVariantMap{
			{"key", key},
			{"group", QString::fromStdString(conversation.group_id)},
			{"thread", QString::fromStdString(conversation.thread_id)},
			{"title", TitleOf(conversation)},
			{"isGroup", conversation.group},
			{"sender", conversation.latest ? PsnName(conversation.latest->sender) : QString()},
			{"fromUser", conversation.latest && conversation.latest->from_user},
			{"updated", MillisecondsOf(conversation.updated)},
			{"unread", conversation.unread},
			{"accounts", accounts},
			{"unsent", talk != talks.end() && std::ranges::any_of(talk->second->unsent, [](const auto &reply) { return !reply.failure.isEmpty(); })}});
	}
	return shown;
}

void PsnMessages::refresh()
{
	if(!service || list_call.IsRunning())
		return;
	list_arrived = false;
	list_failure.clear();
	list_call.Start([service = service](const auto &stop) { return service->Conversations(stop); }, [this, asked = pause->Now()](auto answer) {
		if(answer)
		{
			Worked(asked);
			conversations = std::move(*answer);
			// Read here, but not marked yet when the list was made
			for(auto &conversation : conversations)
			{
				const QString key = KeyOf(conversation.group_id, conversation.thread_id);
				if((key == open_key && loaded) || (conversation.latest && !conversation.latest->id.empty() && seen.value(key) == conversation.latest->id))
					conversation.unread = false;
			}
			listed = true;
			emit conversationsChanged();
		}
		else
		{
			list_failure = Failed(answer.error(), asked);
			// Read by itself once the pause has passed
			if(PsnTroubleOf(answer.error()) == PsnTrouble::SlowDown)
				list_arrived = true;
		}
		ScheduleArrivals();
		emit listingChanged();
	});
	emit listingChanged();
}

void PsnMessages::SetListShown(bool shown)
{
	if(shown == list_shown)
		return;
	list_shown = shown;
	emit listShownChanged();
	if(!shown)
		return;
	if(!listed || list_arrived)
		refresh();
	// One that is on its way already may miss what arrived since
	ScheduleArrivals();
}

void PsnMessages::SetStreaming(bool streaming)
{
	this->streaming = streaming;
	if(streaming)
		arrival_timer.stop();
	else
		ScheduleArrivals();
}

void PsnMessages::open(const QString &group, const QString &thread, const QString &title)
{
	if(!service || group.isEmpty() || thread.isEmpty())
		return;
	close();
	open_group = group.toStdString();
	open_thread = thread.toStdString();
	open_key = KeyOf(open_group, open_thread);
	this->title = title;
	emit openChanged();
	emit titleChanged();
	emit draftChanged();
	emit unsentChanged();
	Read();
}

void PsnMessages::close()
{
	if(open_key.isEmpty())
		return;
	// A reply or a read mark on its way goes on, and what wasn't sent is there when this is opened again
	StopLooking();
	read_call.Cancel();
	older_call.Cancel();
	open_key.clear();
	open_group.clear();
	open_thread.clear();
	open_arrived = false;
	title.clear();
	chat.Clear();
	only_here.clear();
	read_first = false;
	again.clear();
	again_timer.stop();
	loaded = false;
	complete = false;
	read_failure.clear();
	older_failure.clear();
	marked_read.clear();
	DropEmptyTalks();
	emit openChanged();
	emit titleChanged();
	emit readingChanged();
	emit draftChanged();
	emit unsentChanged();
	emit conversationsChanged();
	// What was written and read in it changed the list
	if(!listed)
		return;
	list_arrived = true;
	if(!pause->IsOn())
		refresh();
	ScheduleArrivals();
}

void PsnMessages::refreshOpen()
{
	if(service && !open_key.isEmpty())
		Read();
}

void PsnMessages::Read()
{
	open_arrived = false;
	read_failure.clear();
	read_call.Start([service = service, group = open_group, thread = open_thread](const auto &stop) {
		return service->Thread(group, thread, {}, stop);
	}, [this, asked_ms = clock.elapsed(), asked = pause->Now()](auto answer) {
		if(answer)
		{
			Worked(asked);
			thread_read_ms = asked_ms;
			read_first = false;
			TakeRead(*answer);
			SendWaiting();
			return;
		}
		read_failure = Failed(answer.error(), asked);
		if(auto *talk = OpenTalk())
		{
			// Those that wait for time to pass don't need this one
			std::erase_if(again, [&](const Wanted &wanted) {
				const auto reply = std::ranges::find(talk->unsent, wanted.id, &Outgoing::id);
				if(reply != talk->unsent.end() && WaitFor(wanted, *reply) > 0)
					return false;
				if(reply != talk->unsent.end())
					reply->failure = read_failure;
				return true;
			});
			SendWaiting();
		}
		emit unsentChanged();
		// Read by itself once the pause has passed
		if(PsnTroubleOf(answer.error()) == PsnTrouble::SlowDown)
		{
			open_arrived = true;
			ScheduleArrivals();
		}
		emit readingChanged();
	});
	emit readingChanged();
}

void PsnMessages::TakeRead(const messages::ChatThread &read)
{
	MergeRead(read);
	Settle(read);
	loaded = true;
	NameWriters();
	ShowAsRead(open_key);
	emit readingChanged();
	MarkRead();
}

void PsnMessages::MergeRead(const messages::ChatThread &read)
{
	const auto &shown = chat.Messages();
	const bool first = shown.empty();
	// A reply from here says nothing about what came between it and the messages before
	const bool joins = std::ranges::any_of(read.messages, [&](const auto &message) {
		return !only_here.contains(QString::fromStdString(message.id)) && std::ranges::contains(shown, message.id, &messages::ChatMessage::id);
	});
	if(!first && !joins && !read.messages.empty())
	{
		// More came than one answer holds: start over from the newest, so nothing is missing in between
		older_call.Cancel();
		older_failure.clear();
		std::vector<messages::ChatMessage> own;
		std::ranges::copy_if(shown, std::back_inserter(own), [&](const auto &message) {
			return only_here.contains(QString::fromStdString(message.id)) && message.sent >= read.messages.front().sent;
		});
		chat.Clear();
		chat.Merge(read.messages);
		chat.Merge(own);
		complete = read.complete;
	}
	else
	{
		chat.Merge(read.messages);
		complete = read.complete || (complete && !first);
	}
	for(const auto &message : read.messages)
		only_here.remove(QString::fromStdString(message.id));
}

namespace
{

// What the newest messages say about a reply without an answer
enum class Fate
{
	Arrived,
	// Certainly not there
	Missing,
	// It may be there, or it may be another reply with the same words
	Unclear,
	// They don't go back to before it was sent
	OutOfReach
};
struct Verdict
{
	Fate fate;
	const messages::ChatMessage *message = nullptr;
};
// Only what comes after the last message from before can be it, as the same words may have been written long ago.
// The other replies with the same words are told apart by nothing but their number: a question too many does no harm,
// a message that goes out twice does.
Verdict Look(const std::vector<messages::ChatMessage> &all, bool complete, const QString &text, const QSet<QString> &before,
		const QSet<QString> &known, int rivals)
{
	const auto last = std::find_if(all.rbegin(), all.rend(), [&](const auto &message) { return before.contains(QString::fromStdString(message.id)); }).base();
	if(last == all.begin() && !complete && !all.empty())
		return {Fate::OutOfReach};
	const auto fits = [&](const auto &message) {
		return message.from_user && !message.id.empty() && !known.contains(QString::fromStdString(message.id))
			&& QString::fromStdString(message.text).simplified() == text.simplified();
	};
	const auto count = std::count_if(last, all.end(), fits);
	if(count == 0)
		return {Fate::Missing};
	if(rivals > 0 && count <= rivals)
		return {Fate::Unclear};
	return {Fate::Arrived, &*std::find_if(last, all.end(), fits)};
}

}

int PsnMessages::Rivals(const Talk &talk, const Outgoing &reply)
{
	const auto same = [words = reply.text.simplified()](const Outgoing &other) { return other.text.simplified() == words; };
	return static_cast<int>(std::ranges::count_if(talk.loose, [&](const auto &other) { return other.id != reply.id && same(other); })
		+ std::ranges::count_if(talk.unsent, [&](const auto &other) { return other.id != reply.id && other.unsure && same(other); }));
}

// Replies without an answer that have arrived after all
void PsnMessages::Settle(const messages::ChatThread &read)
{
	auto *talk = OpenTalk();
	if(!talk)
		return;
	// What has the same words as the one being sent waits until that is through
	const auto sending = std::ranges::find(talk->unsent, talk->sending, &Outgoing::id);
	const QString words = sending == talk->unsent.end() ? QString() : sending->text.simplified();
	const auto look = [&](const Outgoing &reply) {
		if(reply.text.simplified() == words)
			return Fate::Unclear;
		const auto verdict = Look(read.messages, read.complete, reply.text, reply.before, reply.known | talk->claimed, Rivals(*talk, reply));
		if(verdict.message)
			talk->claimed.insert(QString::fromStdString(verdict.message->id));
		return verdict.fate;
	};
	bool settled = false;
	// Each one that is settled may make another certain
	for(bool more = true; more;)
	{
		more = false;
		for(auto it = talk->loose.begin(); it != talk->loose.end();)
		{
			// Not for one that is missing, as the read may have been asked for before it arrived
			const bool done = look(*it) == Fate::Arrived;
			it = done ? talk->loose.erase(it) : it + 1;
			more |= done;
		}
		for(auto it = talk->unsent.begin(); it != talk->unsent.end();)
		{
			const bool done = it->unsure && look(*it) == Fate::Arrived;
			it = done ? talk->unsent.erase(it) : it + 1;
			more |= done;
			settled |= done;
		}
	}
	if(settled)
		emit unsentChanged();
}

void PsnMessages::ShowAsRead(const QString &key)
{
	if(!chat.Messages().empty())
		seen[key] = chat.Messages().back().id;
	for(auto &conversation : conversations)
	{
		if(!conversation.unread || KeyOf(conversation.group_id, conversation.thread_id) != key)
			continue;
		conversation.unread = false;
		emit conversationsChanged();
	}
}

std::string PsnMessages::OldestRead() const
{
	// A reply from here may stand before what was read, where the clocks differ
	const auto oldest = std::ranges::find_if(chat.Messages(), [this](const auto &message) {
		return !only_here.contains(QString::fromStdString(message.id));
	});
	return oldest == chat.Messages().end() ? std::string() : oldest->id;
}

void PsnMessages::loadOlder()
{
	if(!service || !loaded || complete || older_call.IsRunning())
		return;
	const std::string before = OldestRead();
	if(before.empty())
		return;
	older_failure.clear();
	older_call.Start([service = service, group = open_group, thread = open_thread, before](const auto &stop) {
		return service->Thread(group, thread, before, stop);
	}, [this, before, asked = pause->Now()](auto answer) {
		if(answer)
		{
			Worked(asked);
			chat.Merge(answer->messages);
			for(const auto &message : answer->messages)
				only_here.remove(QString::fromStdString(message.id));
			// An answer that goes no further back would be asked for again and again
			complete = answer->complete || OldestRead() == before;
			NameWriters();
		}
		else
			older_failure = Failed(answer.error(), asked);
		emit readingChanged();
	});
	emit readingChanged();
}

void PsnMessages::MarkRead()
{
	const auto &all = chat.Messages();
	const auto newest = std::find_if(all.rbegin(), all.rend(), [](const auto &message) { return !message.from_user; });
	if(newest == all.rend() || newest->id == marked_read)
		return;
	auto &talk = TalkOf(open_key);
	if(talk.mark.IsRunning() && talk.marking == newest->id)
		return;
	talk.marking = newest->id;
	talk.mark.Start([service = service, group = open_group, thread = open_thread, id = newest->id](const auto &stop) {
		return service->MarkRead(group, thread, id, stop);
	}, [this, key = open_key, id = newest->id, asked = pause->Now()](const auto &answer) {
		if(!answer)
		{
			// The list says what PlayStation Network knows again
			seen.remove(key);
			Failed(answer.error(), asked);
		}
		else if(key == open_key)
			marked_read = id;
		if(key != open_key)
			DropEmptyTalks();
	});
}

// A conversation several people write in is called after them
void PsnMessages::NameWriters()
{
	QStringList writers;
	for(const auto &message : chat.Messages())
	{
		const QString name = PsnName(message.sender);
		if(!message.from_user && !name.isEmpty() && !writers.contains(name))
			writers.append(name);
	}
	const QString named = writers.size() > 1 ? QLocale().createSeparatedList(writers) : title;
	if(named == title)
		return;
	title = named;
	emit titleChanged();
}

PsnMessages::Talk *PsnMessages::OpenTalk() const
{
	const auto found = talks.find(open_key);
	return found == talks.end() ? nullptr : found->second.get();
}

PsnMessages::Talk &PsnMessages::TalkOf(const QString &key)
{
	auto &talk = talks[key];
	if(!talk)
		talk = std::make_unique<Talk>(this, pool);
	return *talk;
}

void PsnMessages::DropEmptyTalks()
{
	std::erase_if(talks, [this](const auto &entry) {
		const Talk &talk = *entry.second;
		return entry.first != open_key && talk.draft.trimmed().isEmpty() && talk.unsent.empty() && !talk.mark.IsRunning()
			// A later reply could be taken for one that isn't seen yet
			&& talk.loose.empty() && talk.claimed.isEmpty();
	});
}

QString PsnMessages::Draft() const
{
	const auto *talk = OpenTalk();
	return talk ? talk->draft : QString();
}

void PsnMessages::SetDraft(const QString &text)
{
	if(open_key.isEmpty() || text == Draft())
		return;
	TalkOf(open_key).draft = text;
	emit draftChanged();
}

QVariantList PsnMessages::Unsent() const
{
	QVariantList shown;
	if(const auto *talk = OpenTalk())
	{
		for(const auto &reply : talk->unsent)
			shown.append(QVariantMap{{"id", reply.id}, {"text", reply.text}, {"sending", reply.id == talk->sending || IsWanted(reply.id)},
				{"failure", IsWanted(reply.id) ? QString() : reply.failure}});
	}
	return shown;
}

bool PsnMessages::IsSending() const
{
	const auto *talk = OpenTalk();
	return talk && talk->sending != 0;
}

bool PsnMessages::IsReady() const
{
	// Without what is there already, a reply that got no answer couldn't be told from an older one
	return service && loaded && !read_first && !IsSending();
}

bool PsnMessages::CanSend() const
{
	const auto length = Draft().trimmed().size();
	return IsReady() && length > 0 && length <= LongestText();
}

int PsnMessages::LongestText()
{
	return static_cast<int>(messages::Messages::longest_text);
}

void PsnMessages::send()
{
	if(!CanSend())
		return;
	auto &talk = TalkOf(open_key);
	Outgoing reply;
	reply.id = ++last_id;
	reply.text = talk.draft.trimmed();
	talk.unsent.push_back(reply);
	talk.draft.clear();
	StartSending(talk.unsent.back());
	emit draftChanged();
}

void PsnMessages::sendAgain(int id)
{
	SendOnceMore(id, false);
}

void PsnMessages::SendOnceMore(int id, bool anyway)
{
	auto *talk = OpenTalk();
	if(!service || !talk || talk->sending == id || !std::ranges::contains(talk->unsent, id, &Outgoing::id))
		return;
	if(const auto wanted = std::ranges::find(again, id, &Wanted::id); wanted != again.end())
		wanted->anyway = anyway;
	else
		again.push_back({id, anyway});
	SendWaiting();
	emit unsentChanged();
}

void PsnMessages::sendAnyway(int id)
{
	SendOnceMore(id, true);
}

qint64 PsnMessages::WaitFor(const Wanted &wanted, const Outgoing &reply) const
{
	return wanted.anyway || !reply.unsure ? 0 : reply.tried_ms + pace.settle_ms - clock.elapsed();
}

void PsnMessages::SendWaiting()
{
	again_timer.stop();
	auto *talk = OpenTalk();
	if(!talk || IsSending())
		return;
	qint64 shortest = -1;
	for(auto it = again.begin(); it != again.end();)
	{
		const auto reply = std::ranges::find(talk->unsent, it->id, &Outgoing::id);
		if(reply == talk->unsent.end())
		{
			it = again.erase(it);
			continue;
		}
		if(const qint64 wait = WaitFor(*it, *reply); wait > 0)
		{
			shortest = shortest < 0 ? wait : std::min(shortest, wait);
			++it;
			continue;
		}
		if(!IsReady())
		{
			if(!read_call.IsRunning())
				Read();
			return;
		}
		const bool anyway = it->anyway;
		again.erase(it);
		SendNow(*talk, *reply, anyway);
		return;
	}
	if(shortest >= 0)
		again_timer.start(static_cast<int>(shortest));
}

void PsnMessages::SendNow(Talk &talk, Outgoing &reply, bool anyway)
{
	if(anyway && reply.unsure)
	{
		// From here on it is a message like a new one, and the one from before may still be there
		talk.loose.push_back(reply);
		talk.loose.back().id = ++last_id;
		reply.unsure = false;
	}
	StartSending(reply);
}

// Somebody leaves while a reply is looked for: as long as it hasn't gone out again, it doesn't. A new one does.
void PsnMessages::StopLooking()
{
	auto *talk = OpenTalk();
	if(!talk || !talk->sending)
		return;
	const auto reply = std::ranges::find(talk->unsent, talk->sending, &Outgoing::id);
	int looking = 0;
	if(reply == talk->unsent.end() || reply->failed_before.isEmpty() || !talk->stage->compare_exchange_strong(looking, 2))
		return;
	talk->send.Cancel();
	talk->sending = 0;
	reply->failure = reply->failed_before;
}

void PsnMessages::discard(int id)
{
	auto *talk = OpenTalk();
	if(!talk || talk->sending == id)
		return;
	std::erase_if(again, [id](const Wanted &wanted) { return wanted.id == id; });
	const auto reply = std::ranges::find(talk->unsent, id, &Outgoing::id);
	if(reply == talk->unsent.end())
		return;
	// It may be there, and isn't another one with the same words then
	if(reply->unsure)
		talk->loose.push_back(*reply);
	talk->unsent.erase(reply);
	emit unsentChanged();
}

void PsnMessages::StartSending(Outgoing &reply)
{
	auto &talk = TalkOf(open_key);
	if(!reply.unsure)
	{
		reply.known = talk.claimed;
		for(const auto &message : chat.Messages())
			reply.known.insert(QString::fromStdString(message.id));
		reply.before = reply.known;
	}
	reply.failed_before = std::exchange(reply.failure, QString());
	talk.sending = reply.id;
	talk.stage = std::make_shared<std::atomic_int>(0);
	// The same words sent from a phone since the last read would later pass for a reply that never arrived. What
	// remains of that is what is sent elsewhere between a read and this reply.
	const bool stale = !reply.unsure && clock.elapsed() - thread_read_ms > pace.trust_ms;
	talk.send.Start([service = service, group = open_group, thread = open_thread, text = reply.text, unsure = reply.unsure, stale, clock = pause->Clock(),
			stage = talk.stage, rivals = Rivals(talk, reply),
			before = reply.before, known = reply.known | talk.claimed](const auto &stop) mutable -> Sent {
		Sent result{.answer = libchiaking::unexpected(libchiaking::users::Unanswered{})};
		result.asked = clock.elapsed();
		if(stale)
		{
			auto newest = service->Thread(group, thread, {}, stop);
			if(!newest)
			{
				result.answer = libchiaking::unexpected(newest.error());
				result.held_back = true;
				return result;
			}
			for(const auto &message : newest->messages)
			{
				before.insert(QString::fromStdString(message.id));
				known.insert(QString::fromStdString(message.id));
			}
			result.read = std::move(*newest);
		}
		if(unsure)
		{
			messages::ChatThread read;
			Verdict verdict{Fate::OutOfReach};
			for(int older = 0; verdict.fate == Fate::OutOfReach && older <= MOST_OLDER; older++)
			{
				const std::string page = read.messages.empty() ? std::string() : read.messages.front().id;
				result.asked = clock.elapsed();
				auto earlier = service->Thread(group, thread, page, stop);
				if(!earlier)
				{
					result.answer = libchiaking::unexpected(earlier.error());
					return result;
				}
				// Nothing further back, whatever the answer says
				read.complete = earlier->complete || earlier->messages.empty() || earlier->messages.front().id.empty() || earlier->messages.front().id == page;
				read.messages.insert(read.messages.begin(), earlier->messages.begin(), earlier->messages.end());
				verdict = Look(read.messages, read.complete, text, before, known, rivals);
			}
			if(verdict.message)
			{
				result.answer = *verdict.message;
				return result;
			}
			if(verdict.fate != Fate::Missing)
			{
				result.unknown = true;
				return result;
			}
		}
		// Nobody left meanwhile
		if(int looking = 0; stop.stop_requested() || !stage->compare_exchange_strong(looking, 1))
			return result;
		result.tried = true;
		result.asked = clock.elapsed();
		result.answer = service->Send(group, thread, text.toStdString(), stop);
		if(!result.answer && PsnTroubleOf(result.answer.error()) == PsnTrouble::Unavailable && !stop.stop_requested())
		{
			// Often there all the same. Where it isn't seen now, it is looked for before it goes out again.
			const auto newest = service->Thread(group, thread, {}, stop);
			if(const auto *arrived = newest ? Look(newest->messages, newest->complete, text, before, known, rivals).message : nullptr)
				result.answer = *arrived;
		}
		return result;
	}, [this, key = open_key, asked_ms = clock.elapsed()](Sent sent) {
		sent.read_ms = asked_ms;
		FinishSending(key, std::move(sent));
	});
	emit unsentChanged();
}

void PsnMessages::FinishSending(const QString &key, Sent sent)
{
	auto &talk = TalkOf(key);
	const auto reply = std::ranges::find(talk.unsent, std::exchange(talk.sending, 0), &Outgoing::id);
	if(reply == talk.unsent.end())
		return;
	const bool is_open = key == open_key;
	const QString id = sent.answer ? QString::fromStdString(sent.answer->id) : QString();
	if(sent.read)
	{
		for(const auto &message : sent.read->messages)
		{
			reply->before.insert(QString::fromStdString(message.id));
			reply->known.insert(QString::fromStdString(message.id));
		}
	}
	if(sent.answer)
	{
		if(!id.isEmpty())
			talk.claimed.insert(id);
		else
			talk.loose.push_back(*reply);
		talk.unsent.erase(reply);
	}
	else
	{
		reply->failure = sent.unknown ? QStringLiteral("unknown") : Failed(sent.answer.error(), sent.asked);
		// One that was sent before without an answer stays unsure, whatever came of looking for it
		const auto trouble = PsnTroubleOf(sent.answer.error());
		if(sent.tried && trouble == PsnTrouble::Unavailable)
		{
			reply->unsure = true;
			reply->tried_ms = clock.elapsed();
		}
		// The others would only be refused too
		if(is_open && (trouble == PsnTrouble::SlowDown || trouble == PsnTrouble::SignIn))
			again.clear();
	}
	// Unless a newer read came meanwhile
	if(sent.read && is_open && sent.read_ms >= thread_read_ms)
	{
		thread_read_ms = sent.read_ms;
		TakeRead(*sent.read);
	}
	if(sent.answer)
	{
		Worked(sent.asked);
		if(is_open && !id.isEmpty())
		{
			if(!std::ranges::contains(chat.Messages(), sent.answer->id, &messages::ChatMessage::id))
				only_here.insert(id);
			chat.Merge({*sent.answer});
		}
		else if(is_open)
		{
			read_first = true;
			Read();
		}
	}
	DropEmptyTalks();
	if(is_open)
		SendWaiting();
	emit unsentChanged();
	emit conversationsChanged();
}

bool PsnMessages::Arrived(const QString &group, const QString &thread)
{
	const bool is_open = !open_key.isEmpty() && open_key == KeyOf(group.toStdString(), thread.toStdString());
	(is_open ? open_arrived : list_arrived) = true;
	ScheduleArrivals();
	return is_open;
}

void PsnMessages::ScheduleArrivals()
{
	if(streaming || arrival_timer.isActive() || !service || !(open_arrived || (list_arrived && list_shown)))
		return;
	Refill();
	const qint64 now = clock.elapsed();
	const qint64 at = std::max({last_read_ms + pace.apart_ms, now + pause->Left(), reads_left > 0 ? now : refilled_ms + pace.refill_ms});
	arrival_timer.start(static_cast<int>(std::max<qint64>(0, at - now)));
}

void PsnMessages::Refill()
{
	const qint64 refills = (clock.elapsed() - refilled_ms) / pace.refill_ms;
	refilled_ms += refills * pace.refill_ms;
	reads_left = static_cast<int>(std::min<qint64>(pace.burst, reads_left + refills));
}

void PsnMessages::ReadArrivals()
{
	// What is on its way may have been asked before this arrived
	if(list_call.IsRunning() || read_call.IsRunning())
	{
		arrival_timer.start(pace.apart_ms);
		return;
	}
	Refill();
	// Asked to slow down since, or the timer is a little early
	if(pause->IsOn() || reads_left == 0)
	{
		ScheduleArrivals();
		return;
	}
	last_read_ms = clock.elapsed();
	reads_left--;
	if(open_arrived && !open_key.isEmpty())
		Read();
	else if(list_arrived && list_shown)
		refresh();
	open_arrived = false;
	ScheduleArrivals();
}
