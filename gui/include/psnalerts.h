// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNALERTS_H
#define CHIAKI_PSNALERTS_H

#include "psnservice.h"

#include <QHash>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

class PsnMessages;

// What somebody wants to be told of
struct PsnAlertSettings
{
	static constexpr int MutedLimit = 200;

	bool invitations = true;
	bool messages = true;
	// Online ids, sorted
	QStringList muted;

	void SetMuted(const QString &sender, bool mute);
	bool Wants(const QString &sender, bool invitation) const { return (invitation ? invitations : messages) && !muted.contains(sender); }

	// As it is saved. What can't be read is as if it had never been set.
	static PsnAlertSettings FromJson(const QByteArray &json);
	QByteArray ToJson() const;
};

// Which alerts are shown, so that one friend or many at once don't cover the game: one of a kind from a sender
// in a while, messages in each conversation apart, and only a few in a minute.
class PsnAlertGate
{
	public:
		enum class Answer { Show, Repeated, Busy, Unwanted };
		struct Decision
		{
			Answer answer;
			// How many came from the sender since one was shown, with it unless that one is dealt with
			int count = 1;
		};
		static constexpr qint64 InvitationWindowMs = 120000;
		static constexpr qint64 MessageWindowMs = 30000;
		static constexpr qint64 AllWindowMs = 60000;
		static constexpr int AllLimit = 4;

		Decision Admit(const QString &sender, bool invitation, const PsnAlertSettings &settings, qint64 now_ms, const QString &conversation = {});
		// For one that sums up the messages that came while the sender's window was closed
		bool AdmitSummary(const QString &sender, const PsnAlertSettings &settings, qint64 now_ms, const QString &conversation = {});
		// Until the sender's next message would be shown
		qint64 Remaining(const QString &sender, qint64 now_ms, const QString &conversation = {}) const;
		// The messages so far were seen, in one conversation or in all. The windows stay.
		void CountAnew(const QString &conversation = {});

	private:
		struct Recent { qint64 shown_ms; int count; QString conversation; };
		bool HasRoom(qint64 now_ms);
		static QString KeyOf(const QString &sender, bool invitation, const QString &conversation = {})
		{
			return invitation ? QLatin1Char('i') + sender : QLatin1Char('m') + sender + QLatin1Char('\n') + conversation;
		}
		QHash<QString, Recent> recent;
		QList<qint64> shown;
};

// What friends send while the app runs: PlayStation Network is listened to on a thread of its own, also during a
// stream, and what arrives is shown for a moment and kept in a list. Nothing is asked for on a timer.
class PsnAlerts : public QObject
{
	Q_OBJECT
	// The conversations in which messages arrived, newest first: {key, sender, others, group, thread, sent, count}.
	// Others says that more than the sender wrote.
	Q_PROPERTY(QVariantList entries READ Entries NOTIFY entriesChanged)
	// How many messages arrived since the list or their conversation was last on the screen
	Q_PROPERTY(int unseen READ Unseen NOTIFY entriesChanged)
	// What is shown for a moment, empty for nothing: {kind: game, party or message, sender, session, count}
	Q_PROPERTY(QVariantMap shown READ Shown NOTIFY shownChanged)
	Q_PROPERTY(bool invitations READ WantsInvitations WRITE SetInvitations NOTIFY settingsChanged)
	Q_PROPERTY(bool messages READ WantsMessages WRITE SetMessages NOTIFY settingsChanged)
	Q_PROPERTY(QStringList muted READ Muted NOTIFY settingsChanged)

	public:
		struct Pace
		{
			// Before listening again after it ended, twice as long each time it ends at once
			int again_ms = 60000;
			int longest_ms = 5 * 60000;
			// A watch that lasted this long worked
			int worked_ms = 3 * 60000;
			int shown_ms = 6000;
			// Between two times the invitations are listed again, twice as long each time that fails
			int list_ms = 10000;
			// Divides the gate's windows, for tests
			int speed = 1;
		};
		static constexpr int EntryLimit = 50;

		explicit PsnAlerts(PsnMessages *conversations, Pace pace, std::shared_ptr<PsnPause> pause = std::make_shared<PsnPause>(), QObject *parent = nullptr);
		explicit PsnAlerts(PsnMessages *conversations, std::shared_ptr<PsnPause> pause) : PsnAlerts(conversations, Pace(), std::move(pause)) {}
		~PsnAlerts();

		// The same as for the messages: another account starts with nothing, a renewed sign-in listens again at once
		void SetService(std::shared_ptr<PsnService> service);
		void RenewService(std::shared_ptr<PsnService> service);
		void SetStreaming(bool streaming);
		// Nobody sees the app's window, as it is minimized
		void SetAway(bool away);
		// Waits until nothing listens any more, after SetService(nullptr)
		void WaitForDone() { pool.waitForDone(); }

		void SetSettings(const PsnAlertSettings &settings);
		const PsnAlertSettings &Settings() const { return settings; }
		bool IsListening() const { return call.IsRunning(); }
		// Whether the page with the list can be seen
		bool IsListShown() const { return list_shown && !streaming && !away; }
		// Before the invitations are listed. No while nothing may be asked for; invitationsWanted comes after that.
		bool BeginListing();
		// How that went, with the pause's time as it began. After a failure invitationsWanted comes again, later each time.
		void Listed(qint64 asked, PsnTrouble trouble);
		const PsnPause &Pause() const { return *pause; }
		// An invitation that was dismissed may come again
		void Forget(const QString &session) { known.remove(session); }

		QVariantList Entries() const;
		int Unseen() const;
		QVariantMap Shown() const { return queue.isEmpty() ? QVariantMap() : queue.first(); }
		bool WantsInvitations() const { return settings.invitations; }
		bool WantsMessages() const { return settings.messages; }
		void SetInvitations(bool wanted);
		void SetMessages(bool wanted);
		QStringList Muted() const { return settings.muted; }

		Q_INVOKABLE void setMuted(const QString &sender, bool mute);
		// While the list is on the screen everything in it counts as seen
		Q_INVOKABLE void setListShown(bool shown);
		Q_INVOKABLE void clear();
		Q_INVOKABLE void remove(const QString &key);

	signals:
		void entriesChanged();
		void shownChanged();
		// With the settings to save
		void settingsChanged();
		// Something is shown, so the window can ask for attention where it isn't in front
		void raised();
		// The invitations should be listed again, as one arrived or listening has just begun
		void invitationsWanted();

	private:
		struct Arrival
		{
			enum class Kind { Game, Party, Message } kind;
			std::string sender;
			// The session or party, or the message's group and thread
			std::string id;
			std::string thread;
			std::string session_name;
		};
		struct Entry
		{
			QString key, sender, group, thread;
			// All who wrote since it was last dealt with
			QStringList senders;
			qint64 sent = 0;
			int count = 0;
			int unseen = 0;
			// Its conversation was opened since, so the next message counts from one
			bool read = false;
		};
		class Watcher;

		void Listen();
		void Ended(const libchiaking::users::Unanswered *why);
		void Arrived(const Arrival &arrival);
		void Keep(const QString &key, const QString &sender, const QString &group, const QString &thread, bool wanted);
		void Raise(const QString &kind, const QString &sender, const QString &session, int count, const QString &conversation = {});
		void Hold(const QString &sender, const QString &conversation, int count);
		// Takes back what is shown or about to be
		void Withdraw(const std::function<bool(const QVariantMap &alert)> &unwanted);
		// Somebody sees the list or a conversation now, if that is what is on the screen
		void Look();
		void SeeConversation(const QString &key);
		// What is held or shown about a conversation isn't told any more
		void DropTold(const QString &key);
		void ForgetHeld();
		void WantInvitations();
		void Change(const PsnAlertSettings &changed);
		qint64 Now() const { return clock.elapsed() * pace.speed; }

		const Pace pace;
		const std::shared_ptr<PsnPause> pause;
		PsnMessages *conversations;
		QThreadPool pool;
		PsnCall call;
		std::shared_ptr<PsnService> service;
		PsnAlertSettings settings;
		PsnAlertGate gate;
		QElapsedTimer clock;
		qint64 began_ms = 0;
		// When listening began, in the pause's time
		qint64 asked_ms = 0;
		int again_ms;
		int list_again_ms;
		// The list waits longer, as the last time failed
		bool list_failed = false;
		QTimer again_timer, shown_timer, list_timer;
		QList<Entry> entries;
		QList<QVariantMap> queue;
		// Messages that came in a sender's window, for one alert about all of them
		struct Held { int count = 0; QTimer *timer = nullptr; QString conversation; };
		QHash<QString, Held> held;
		QSet<QString> known;
		quint64 last_key = 0;
		bool list_shown = false;
		bool streaming = false;
		bool away = false;
		// The list's page cut a wait short, which it does once
		bool hurried = false;
		bool list_wanted = false;
};

#endif // CHIAKI_PSNALERTS_H
