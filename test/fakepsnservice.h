// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_FAKEPSNSERVICE_H
#define CHIAKI_FAKEPSNSERVICE_H

#include "psnservice.h"

#include <QMutex>
#include <QRegularExpression>
#include <QStringList>
#include <QThread>

#include <algorithm>
#include <functional>

// Answers from what a test puts in, and remembers what was asked
class FakePsnService : public PsnService
{
	public:
		using Reason = libchiaking::users::Unanswered::Reason;
		using Conversation = libchiaking::messages::Conversation;
		using ChatThread = libchiaking::messages::ChatThread;
		using ChatMessage = libchiaking::messages::ChatMessage;

		static auto Refuse(Reason reason) { return libchiaking::unexpected(libchiaking::users::Unanswered{reason}); }

		static ChatMessage Message(const std::string &id, const std::string &text, qint64 sent, bool from_user = false, const std::string &sender = "friend_one")
		{
			return {.id = id, .kind = ChatMessage::Kind::text, .text = text, .sender = from_user ? "me" : sender,
				.sender_account_id = from_user ? "1" : "2", .from_user = from_user,
				.sent = libchiaking::messages::MessageTime(std::chrono::milliseconds(sent))};
		}

		std::function<Answer<std::vector<Conversation>>()> conversations = [] { return std::vector<Conversation>(); };
		std::function<Answer<ChatThread>(const std::string &before)> thread = [](const std::string &) { return ChatThread(); };
		std::function<Answer<ChatMessage>(const std::string &text)> send = [](const std::string &text) { return Message("sent", text, 5000, true); };

		std::function<Answer<void>()> mark = [] { return Answer<void>(); };

		Answer<std::vector<Conversation>> Conversations(const StopToken &stop) override
		{
			return Asked(QStringLiteral("conversations"), stop, [this] { return conversations(); });
		}
		Answer<ChatThread> Thread(const std::string &, const std::string &thread_id, const std::string &before, const StopToken &stop) override
		{
			return Asked(QStringLiteral("thread %1 %2").arg(QString::fromStdString(thread_id), QString::fromStdString(before)).trimmed(), stop,
				[this, &before] { return thread(before); });
		}
		Answer<ChatMessage> Send(const std::string &, const std::string &thread_id, const std::string &text, const StopToken &stop) override
		{
			return Asked(QStringLiteral("send %1 %2").arg(QString::fromStdString(thread_id), QString::fromStdString(text)), stop,
				[this, &text] { return send(text); });
		}
		Answer<void> MarkRead(const std::string &, const std::string &, const std::string &message, const StopToken &stop) override
		{
			return Asked(QStringLiteral("read %1").arg(QString::fromStdString(message)), stop, [this] { return mark(); });
		}

		std::function<Answer<std::vector<libchiaking::consoles::PsnFriend>>()> friends = [] { return std::vector<libchiaking::consoles::PsnFriend>(); };
		std::function<Answer<std::optional<libchiaking::consoles::OwnGameSession>>(const std::string &title)> session =
			[](const std::string &) { return std::optional<libchiaking::consoles::OwnGameSession>(); };
		std::function<Answer<libchiaking::consoles::SessionLink>()> link = [] { return libchiaking::consoles::SessionLink{"https://example.invalid/join", ""}; };
		std::function<Answer<void>()> invite = [] { return Answer<void>(); };

		static libchiaking::consoles::PsnFriend Friend(const std::string &account, const std::string &name, bool online = false,
				const std::string &playing = {}, const std::string &picture = {})
		{
			return {.account_id = *libchiaking::AccountId::parse(account), .online_id = name, .avatar_url = picture, .online = online, .playing = playing};
		}

		Answer<std::vector<libchiaking::consoles::PsnFriend>> Friends(const StopToken &stop) override
		{
			return Asked(QStringLiteral("friends"), stop, [this] { return friends(); });
		}
		Answer<std::optional<libchiaking::consoles::OwnGameSession>> OwnSession(const libchiaking::NpTitleId &title,
				libchiaking::consoles::GamePlatform platform, const StopToken &stop) override
		{
			return Asked(QStringLiteral("session %1 %2").arg(QString::fromStdString(std::string(title.text())),
				platform == libchiaking::consoles::GamePlatform::ps5 ? QStringLiteral("ps5") : QStringLiteral("ps4")), stop,
				[this, &title] { return session(std::string(title.text())); });
		}
		Answer<libchiaking::consoles::SessionLink> Share(const std::string &id, const StopToken &stop) override
		{
			return Asked(QStringLiteral("share %1").arg(QString::fromStdString(id)), stop, [this] { return link(); });
		}
		std::function<Answer<std::vector<std::string>>()> played = [] { return std::vector<std::string>(); };
		Answer<std::vector<std::string>> Played(const libchiaking::consoles::HardwareId &, const StopToken &stop) override
		{
			return Asked(QStringLiteral("played"), stop, [this] { return played(); });
		}
		Answer<void> Invite(const libchiaking::consoles::InvitationTarget &target, std::span<const libchiaking::AccountId> accounts, const StopToken &stop) override
		{
			QString call = QStringLiteral("invite %1%2").arg(target.kind == libchiaking::consoles::InvitationTarget::Kind::party ? QStringLiteral("party ") : QString(),
				QString::fromStdString(target.session_id));
			for(const auto &account : accounts)
				call += QLatin1Char(' ') + QString::fromStdString(account.decimal());
			return Asked(call, stop, [this] { return invite(); });
		}

		// Tells what arrives from a test, until told to stop or it ends
		std::optional<Reason> watch_fails;
		void FailWatch(std::optional<Reason> why) { QMutexLocker lock(&mutex); watch_fails = why; }
		void Arrive(std::function<void(libchiaking::consoles::AlertWatcher &)> news) { QMutexLocker lock(&mutex); arriving.append(std::move(news)); }
		// In the conversation with the sender, or in the one given
		void ArriveMessage(const std::string &sender, const std::string &group = {}, const std::string &thread = "t")
		{
			Arrive([=](auto &watcher) { watcher.on_message({sender, group.empty() ? "with " + sender : group, thread}); });
		}
		void ArriveInvitation(const std::string &sender, const std::string &session)
		{
			Arrive([=](auto &watcher) { watcher.on_invitation({.session_id = session, .inviter = sender, .session_name = "Squad"}); });
		}
		void ArriveParty(const std::string &sender, const std::string &session)
		{
			Arrive([=](auto &watcher) { watcher.on_party_invitation({sender, session}); });
		}
		// The connection is gone
		void EndWatch() { QMutexLocker lock(&mutex); watch_ends = true; }
		Answer<void> Watch(libchiaking::consoles::AlertWatcher &watcher, const StopToken &stop) override
		{
			{
				QMutexLocker lock(&mutex);
				calls.append(QStringLiteral("watch"));
				watch_ends = false;
				if(watch_fails)
					return Refuse(*watch_fails);
			}
			while(!stop.stop_requested())
			{
				QList<std::function<void(libchiaking::consoles::AlertWatcher &)>> news;
				{
					QMutexLocker lock(&mutex);
					if(watch_ends)
						return Refuse(Reason::unavailable);
					news.swap(arriving);
				}
				for(const auto &one : news)
					one(watcher);
				QThread::msleep(1);
			}
			return {};
		}

		// Told of every call, on the thread that makes it
		std::function<void(const QString &call)> noted;

		// While held, calls wait like on a slow connection until let go or told to stop
		void Hold(const QString &call) { QMutexLocker lock(&mutex); held.append(call); }
		// Held calls go on although told to stop, and answer once let go
		void IgnoreStops() { QMutexLocker lock(&mutex); deaf = true; }
		int Stopped(const QString &call) { QMutexLocker lock(&mutex); return static_cast<int>(stopped.count(call)); }
		void LetGo() { QMutexLocker lock(&mutex); held.clear(); }
		QStringList Calls() { QMutexLocker lock(&mutex); return calls; }
		int Count(const QString &start) { return static_cast<int>(Calls().filter(QRegularExpression(QStringLiteral("^") + QRegularExpression::escape(start))).size()); }

	protected:
		template<typename Reply>
		auto Asked(const QString &call, const StopToken &stop, Reply reply) -> decltype(reply())
		{
			{
				QMutexLocker lock(&mutex);
				calls.append(call);
			}
			if(noted)
				noted(call);
			while(true)
			{
				{
					QMutexLocker lock(&mutex);
					if(stop.stop_requested() && !deaf)
						break;
					if(!std::ranges::any_of(held, [&call](const QString &start) { return call.startsWith(start); }))
						return reply();
				}
				QThread::msleep(1);
			}
			QMutexLocker lock(&mutex);
			stopped.append(call);
			return Refuse(Reason::cancelled);
		}

	private:
		QMutex mutex;
		QStringList calls;
		QStringList held;
		QStringList stopped;
		bool deaf = false;
		bool watch_ends = false;
		QList<std::function<void(libchiaking::consoles::AlertWatcher &)>> arriving;
};

#endif // CHIAKI_FAKEPSNSERVICE_H
