// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNMESSAGES_H
#define CHIAKI_PSNMESSAGES_H

#include "psnservice.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QElapsedTimer>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

// The web addresses in a message, spelled out in full so a lookalike shows as what it is
QStringList LinksIn(const QString &text);

// The messages of the conversation that is open, oldest first. Rows stay where they are as others are read,
// so a list keeps its place and its focus.
class ChatMessagesModel : public QAbstractListModel
{
	Q_OBJECT
	Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

	public:
		enum Role
		{
			MessageIdRole = Qt::UserRole + 1,
			// Empty for what can't be shown here, such as a picture or a voice message
			TextRole,
			IsTextRole,
			SenderRole,
			FromUserRole,
			SentRole,
			LinksRole
		};

		using QAbstractListModel::QAbstractListModel;

		int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(messages.size()); }
		QVariant data(const QModelIndex &index, int role) const override;
		QHash<int, QByteArray> roleNames() const override;

		const std::vector<libchiaking::messages::ChatMessage> &Messages() const { return messages; }
		// Adds what is new and updates what is there, by id
		void Merge(const std::vector<libchiaking::messages::ChatMessage> &more);
		void Clear();
		Q_INVOKABLE int indexOf(const QString &id) const;
		Q_INVOKABLE QString idAt(int row) const { return data(index(row), MessageIdRole).toString(); }

	signals:
		void countChanged();
		// Around every change of Merge, so a view can keep its place
		void merging();
		void merged();

	private:
		std::vector<libchiaking::messages::ChatMessage> messages;
};

// The signed-in account's conversations, the one that is open, and the replies to them. A reply stays until
// PlayStation Network has it or it is discarded, also while its conversation is closed. One that got no answer
// may have arrived all the same, so it is looked for before it is sent again.
class PsnMessages : public QObject
{
	Q_OBJECT
	// Whether there is an account that can read messages
	Q_PROPERTY(bool available READ IsAvailable NOTIFY availableChanged)
	// {key, group, thread, title, sender, fromUser, isGroup, updated, unread, accounts, unsent}, newest first
	Q_PROPERTY(QVariantList conversations READ Conversations NOTIFY conversationsChanged)
	Q_PROPERTY(bool listing READ IsListing NOTIFY listingChanged)
	// Whether the list has been read since the account signed in
	Q_PROPERTY(bool listed READ IsListed NOTIFY listingChanged)
	// Each failure is "", signIn, refused, slowDown or unavailable
	Q_PROPERTY(QString listFailure READ ListFailure NOTIFY listingChanged)

	Q_PROPERTY(QString openKey READ OpenKey NOTIFY openChanged)
	Q_PROPERTY(QString title READ Title NOTIFY titleChanged)
	Q_PROPERTY(ChatMessagesModel *messages READ Messages CONSTANT)
	Q_PROPERTY(bool reading READ IsReading NOTIFY readingChanged)
	Q_PROPERTY(bool loaded READ IsLoaded NOTIFY readingChanged)
	Q_PROPERTY(QString readFailure READ ReadFailure NOTIFY readingChanged)
	// Whether the messages reach back to the start of the conversation
	Q_PROPERTY(bool complete READ IsComplete NOTIFY readingChanged)
	Q_PROPERTY(bool readingOlder READ IsReadingOlder NOTIFY readingChanged)
	Q_PROPERTY(QString olderFailure READ OlderFailure NOTIFY readingChanged)
	Q_PROPERTY(QString draft READ Draft WRITE SetDraft NOTIFY draftChanged)
	// Replies on their way or that couldn't be sent, {id, text, sending, failure}, oldest first. The failure
	// unknown says that one may have arrived and can't be found: sendAnyway or discard
	Q_PROPERTY(QVariantList unsent READ Unsent NOTIFY unsentChanged)
	Q_PROPERTY(bool sending READ IsSending NOTIFY unsentChanged)
	// Whether a reply could go out now, and whether the draft could be one
	Q_PROPERTY(bool ready READ IsReady NOTIFY readyChanged)
	Q_PROPERTY(bool canSend READ CanSend NOTIFY readyChanged)
	// Whether the list is on the screen, so it is kept up to date
	Q_PROPERTY(bool listShown MEMBER list_shown WRITE SetListShown NOTIFY listShownChanged)
	Q_PROPERTY(int longestText READ LongestText CONSTANT)

	public:
		// How often what arrives is read without being asked for. PlayStation Network answers 300 requests in 15
		// minutes, for everything the app does.
		struct Pace
		{
			int apart_ms = 3000;
			// So many in a row, then one each time this passes
			int burst = 8;
			int refill_ms = 20000;
			// After being asked to slow down, longer each time
			int pause_ms = 5 * 60000;
			int longest_pause_ms = 15 * 60000;
			// A conversation read longer ago is read again before a reply goes out
			int trust_ms = 30000;
			// What PlayStation Network answers may lack a message for a while. Only a read that was asked for this long
			// after a reply went out shows that it didn't arrive.
			int settle_ms = 10000;
		};

		explicit PsnMessages(QThreadPool *pool, QObject *parent = nullptr);
		PsnMessages(QThreadPool *pool, QObject *parent, Pace pace, std::shared_ptr<PsnPause> pause = nullptr);

		// Another account, or none: everything of the one before is gone at once
		void SetService(std::shared_ptr<PsnService> service);
		// The same account with a renewed sign-in, so what is there stays
		void RenewService(std::shared_ptr<PsnService> service);

		// Before the account goes for now, as its sign-in ran out: keeps its drafts and replies out of sight, until
		// they are taken back for the same account or forgotten
		void SetAside();
		void TakeBack();
		void ForgetAside() { aside.clear(); }

		bool IsAvailable() const { return service != nullptr; }
		QVariantList Conversations() const;
		bool IsListing() const { return list_call.IsRunning(); }
		bool IsListed() const { return listed; }
		QString ListFailure() const { return list_failure; }
		QString OpenKey() const { return open_key; }
		QString OpenGroup() const { return QString::fromStdString(open_group); }
		QString OpenThread() const { return QString::fromStdString(open_thread); }
		QString Title() const { return title; }
		ChatMessagesModel *Messages() { return &chat; }
		bool IsReading() const { return read_call.IsRunning(); }
		bool IsLoaded() const { return loaded; }
		QString ReadFailure() const { return read_failure; }
		bool IsComplete() const { return complete; }
		bool IsReadingOlder() const { return older_call.IsRunning(); }
		QString OlderFailure() const { return older_failure; }
		QString Draft() const;
		void SetDraft(const QString &text);
		QVariantList Unsent() const;
		bool IsSending() const;
		bool IsReady() const;
		bool CanSend() const;
		void SetListShown(bool shown);
		// While a stream runs nothing is read until it ends
		void SetStreaming(bool streaming);
		static int LongestText();

		Q_INVOKABLE void refresh();
		Q_INVOKABLE void open(const QString &group, const QString &thread, const QString &title);
		Q_INVOKABLE void close();
		Q_INVOKABLE void refreshOpen();
		Q_INVOKABLE void loadOlder();
		Q_INVOKABLE void send();
		Q_INVOKABLE void sendAgain(int id);
		// One that may have arrived, which the person decided to send all the same
		Q_INVOKABLE void sendAnyway(int id);
		Q_INVOKABLE void discard(int id);

		// Someone wrote: reads the conversation again if it is the one open, or else the list if it is shown.
		// Returns whether it is open.
		bool Arrived(const QString &group, const QString &thread);

	signals:
		void availableChanged();
		void conversationsChanged();
		void listingChanged();
		void openChanged();
		void titleChanged();
		void readingChanged();
		void draftChanged();
		void unsentChanged();
		void readyChanged();
		void listShownChanged();

	private:
		struct Outgoing
		{
			int id = 0;
			QString text;
			QString failure;
			// Why it wasn't sent the last time, while it is tried again
			QString failed_before;
			// It may have arrived although no answer came
			bool unsure = false;
			// When it went out last without an answer
			qint64 tried_ms = 0;
			// The messages that were there before it, and with them those that are known to be other replies
			QSet<QString> before;
			QSet<QString> known;
		};

		// What stays of a conversation while it is closed
		struct Talk
		{
			Talk(QObject *owner, QThreadPool *pool) : send(owner, pool), mark(owner, pool) {}

			QString draft;
			std::vector<Outgoing> unsent;
			int sending = 0;
			// Messages that are replies from here, so no other reply is taken for one of them
			QSet<QString> claimed;
			// Replies that aren't shown any more and whose message isn't known: one that arrived without an id, or one
			// without an answer that was discarded or sent anyway. Until a read shows which message each one is.
			std::vector<Outgoing> loose;
			// Shared with the call that sends: who gets there first decides whether the reply goes out
			std::shared_ptr<std::atomic_int> stage;
			PsnCall send;
			PsnCall mark;
			std::string marking;
		};

		struct Sent
		{
			PsnService::Answer<libchiaking::messages::ChatMessage> answer;
			// Too much was written since to tell whether it arrived
			bool unknown = false;
			// Nothing went out, as the conversation couldn't be read before
			bool held_back = false;
			// It went out, or was about to
			bool tried = false;
			// What was read before sending
			std::optional<libchiaking::messages::ChatThread> read;
			qint64 read_ms = 0;
			// By the pause's clock, when the last request was made
			qint64 asked = 0;
		};

		static QString KeyOf(const std::string &group, const std::string &thread);
		Talk *OpenTalk() const;
		Talk &TalkOf(const QString &key);
		void DropEmptyTalks();
		void Read();
		void MergeRead(const libchiaking::messages::ChatThread &read);
		void TakeRead(const libchiaking::messages::ChatThread &read);
		// The oldest message that was read, after which the earlier ones are asked for
		std::string OldestRead() const;
		void Settle(const libchiaking::messages::ChatThread &read);
		// How many other replies with the same words may be among the messages
		static int Rivals(const Talk &talk, const Outgoing &reply);
		void SendOnceMore(int id, bool anyway);
		void SendWaiting();
		void SendNow(Talk &talk, Outgoing &reply, bool anyway);
		void StopLooking();
		void MarkRead();
		void NameWriters();
		void ShowAsRead(const QString &key);
		void StartSending(Outgoing &reply);
		void FinishSending(const QString &key, Sent sent);
		// Notes whether PlayStation Network asked to slow down, and names the failure
		QString Failed(const libchiaking::users::Unanswered &why, qint64 asked);
		void Worked(qint64 asked);
		void ReadArrivals();
		void ScheduleArrivals();
		void Refill();

		QThreadPool *pool;
		Pace pace;
		std::shared_ptr<PsnService> service;

		std::vector<libchiaking::messages::Conversation> conversations;
		bool listed = false;
		QString list_failure;
		PsnCall list_call;

		QString open_key;
		std::string open_group;
		std::string open_thread;
		QString title;
		ChatMessagesModel chat;
		bool loaded = false;
		bool complete = false;
		QString read_failure;
		QString older_failure;
		std::string marked_read;
		// Replies from here that no read has brought yet
		QSet<QString> only_here;
		// A reply arrived without its id, so the conversation has to be read before another can go
		bool read_first = false;
		// The replies to send again, one after the other, once the conversation has been read and enough time has
		// passed to find them in it
		struct Wanted
		{
			int id;
			// It goes out although it may have arrived
			bool anyway;
		};
		std::vector<Wanted> again;
		QTimer again_timer;
		bool IsWanted(int id) const { return std::ranges::contains(again, id, &Wanted::id); }
		// How long it has to wait still
		qint64 WaitFor(const Wanted &wanted, const Outgoing &reply) const;
		// When PlayStation Network was asked for what is shown
		qint64 thread_read_ms = 0;
		PsnCall read_call;
		PsnCall older_call;
		std::map<QString, std::unique_ptr<Talk>> talks;
		std::map<QString, std::unique_ptr<Talk>> aside;
		int last_id = 0;
		// The newest message read in each conversation, which the list may not know yet
		QHash<QString, std::string> seen;

		bool list_shown = false;
		bool streaming = false;
		bool open_arrived = false;
		bool list_arrived = false;
		QTimer arrival_timer;
		QElapsedTimer clock;
		qint64 last_read_ms;
		qint64 refilled_ms = 0;
		int reads_left;
		std::shared_ptr<PsnPause> pause;
};

#endif // CHIAKI_PSNMESSAGES_H
