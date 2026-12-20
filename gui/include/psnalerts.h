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
// in a while, and only a few in a minute.
class PsnAlertGate
{
	public:
		enum class Answer { Show, Repeated, Busy, Unwanted };
		struct Decision
		{
			Answer answer;
			// How many came from the sender since one was shown, with it
			int count = 1;
		};
		static constexpr qint64 InvitationWindowMs = 120000;
		static constexpr qint64 MessageWindowMs = 30000;
		static constexpr qint64 AllWindowMs = 60000;
		static constexpr int AllLimit = 4;

		Decision Admit(const QString &sender, bool invitation, const PsnAlertSettings &settings, qint64 now_ms);
		// For one that sums up the messages that came while the sender's window was closed
		bool AdmitSummary(const QString &sender, const PsnAlertSettings &settings, qint64 now_ms);
		// Until the sender's next message would be shown
		qint64 Remaining(const QString &sender, qint64 now_ms) const;

	private:
		struct Recent { qint64 shown_ms; int count; };
		bool HasRoom(qint64 now_ms);
		static QString KeyOf(const QString &sender, bool invitation) { return (invitation ? QLatin1Char('i') : QLatin1Char('m')) + sender; }
		QHash<QString, Recent> recent;
		QList<qint64> shown;
};

// What friends send while the app runs: PlayStation Network is listened to on a thread of its own, also during a
// stream, and what arrives is shown for a moment and kept in a list. Nothing is asked for on a timer.
class PsnAlerts : public QObject
{
	Q_OBJECT
	// The messages that arrived, newest first: {key, sender, group, thread, sent, count}
	Q_PROPERTY(QVariantList entries READ Entries NOTIFY entriesChanged)
	// How many messages arrived since the list was last on the screen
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
			// Between two times the invitations are listed again
			int list_ms = 10000;
			// Divides the gate's windows, for tests
			int speed = 1;
		};
		static constexpr int EntryLimit = 50;

		explicit PsnAlerts(PsnMessages *conversations, Pace pace, QObject *parent = nullptr);
		explicit PsnAlerts(PsnMessages *conversations, QObject *parent = nullptr) : PsnAlerts(conversations, Pace(), parent) {}
		~PsnAlerts();

		// The same as for the messages: another account starts with nothing, a renewed sign-in listens again at once
		void SetService(std::shared_ptr<PsnService> service);
		void RenewService(std::shared_ptr<PsnService> service);
		void SetStreaming(bool streaming);
		// Waits until nothing listens any more, after SetService(nullptr)
		void WaitForDone() { pool.waitForDone(); }

		void SetSettings(const PsnAlertSettings &settings);
		const PsnAlertSettings &Settings() const { return settings; }
		bool IsListening() const { return call.IsRunning(); }
		// Whether the page with the list is open
		bool IsListShown() const { return list_shown && !streaming; }
		// An invitation that was dismissed may come again
		void Forget(const QString &session) { known.remove(session); }

		QVariantList Entries() const;
		int Unseen() const { return unseen; }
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
			qint64 sent;
			int count;
		};
		class Watcher;

		void Listen();
		void Ended(const libchiaking::users::Unanswered *why);
		void Arrived(const Arrival &arrival);
		void Raise(const QString &kind, const QString &sender, const QString &session, int count);
		void Hold(const QString &sender);
		void ForgetHeld();
		void WantInvitations();
		void Change(const PsnAlertSettings &changed);
		qint64 Now() const { return clock.elapsed() * pace.speed; }

		const Pace pace;
		PsnMessages *conversations;
		QThreadPool pool;
		PsnCall call;
		std::shared_ptr<PsnService> service;
		PsnAlertSettings settings;
		PsnAlertGate gate;
		QElapsedTimer clock;
		qint64 began_ms = 0;
		int again_ms;
		QTimer again_timer, shown_timer, list_timer;
		QList<Entry> entries;
		QList<QVariantMap> queue;
		// Messages that came in a sender's window, for one alert about all of them
		struct Held { int count = 0; QTimer *timer = nullptr; };
		QHash<QString, Held> held;
		QSet<QString> known;
		int unseen = 0;
		quint64 last_key = 0;
		bool list_shown = false;
		bool streaming = false;
		bool list_wanted = false;
};

#endif // CHIAKI_PSNALERTS_H
