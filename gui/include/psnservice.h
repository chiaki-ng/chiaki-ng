// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNSERVICE_H
#define CHIAKI_PSNSERVICE_H

#include <libchiaking/chiaki_ng.hpp>

#include <QElapsedTimer>
#include <QObject>
#include <QMutex>
#include <QThreadPool>

#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// What PlayStation Network is asked for messages and friends, for one signed-in account. Every call blocks, so
// it belongs on a worker, and ends early once its token says so. Tests put their own answers in its place.
class PsnService
{
	public:
		template<typename T> using Answer = libchiaking::Expected<T, libchiaking::users::Unanswered>;
		using StopToken = libchiaking::platform::StopToken;

		virtual ~PsnService() = default;

		virtual Answer<std::vector<libchiaking::messages::Conversation>> Conversations(const StopToken &stop) = 0;
		// The newest messages, or the ones before a message
		virtual Answer<libchiaking::messages::ChatThread> Thread(const std::string &group, const std::string &thread,
				const std::string &before, const StopToken &stop) = 0;
		virtual Answer<libchiaking::messages::ChatMessage> Send(const std::string &group, const std::string &thread,
				const std::string &text, const StopToken &stop) = 0;
		virtual Answer<void> MarkRead(const std::string &group, const std::string &thread, const std::string &message,
				const StopToken &stop) = 0;

		// The ids of the games played last on a console, newest first
		virtual Answer<std::vector<std::string>> Played(const libchiaking::consoles::HardwareId &console, const StopToken &stop) = 0;
		virtual Answer<std::vector<libchiaking::consoles::PsnFriend>> Friends(const StopToken &stop) = 0;
		// The online session of a game the player is in, if any
		virtual Answer<std::optional<libchiaking::consoles::OwnGameSession>> OwnSession(const libchiaking::NpTitleId &title,
				libchiaking::consoles::GamePlatform platform, const StopToken &stop) = 0;
		virtual Answer<libchiaking::consoles::SessionLink> Share(const std::string &session, const StopToken &stop) = 0;
		virtual Answer<void> Invite(const libchiaking::consoles::InvitationTarget &target, std::span<const libchiaking::AccountId> accounts,
				const StopToken &stop) = 0;
		// Listens for invitations and messages until told to stop or it can't go on
		virtual Answer<void> Watch(libchiaking::consoles::AlertWatcher &watcher, const StopToken &stop) = 0;
};

// The service the core gives. Whoever makes one keeps the core open until its calls have ended.
std::shared_ptr<PsnService> CorePsnService(libchiaking::ChiakiNg &chiaki, std::shared_ptr<libchiaking::users::PsUser> user);

// For an account whose sign-in has expired: says so to every call
std::shared_ptr<PsnService> ExpiredPsnService();

// Why PlayStation Network didn't do what it was asked, as far as it makes a difference to the person
enum class PsnTrouble
{
	None,
	// The sign-in is gone or expired
	SignIn,
	// It said no, and would again
	Refused,
	// Too much was asked in a short time
	SlowDown,
	// No internet, no answer or one that made no sense. What was asked may still have been done.
	Unavailable
};
PsnTrouble PsnTroubleOf(const libchiaking::users::Unanswered &why);
// The same for the screens: "", signIn, refused, slowDown or unavailable
QString NameOf(PsnTrouble trouble);

// A name from PlayStation Network as one line, without the marks that would turn the text around it
QString PsnName(const std::string &name);

// An address from PlayStation Network if it is one for https, else nothing. One for http can be tried with https.
QString SecureAddress(const std::string &address, bool upgrade = false);

// How long nothing is asked for by itself after PlayStation Network asked to slow down. One for everything an
// account does, as that is how PlayStation Network counts. What the person asks for goes out all the same.
class PsnPause
{
	public:
		explicit PsnPause(int first_ms = 5 * 60000, int longest_ms = 15 * 60000);

		// With the time the refused request was asked for. One from before the last answer is out of date.
		void SlowDown(qint64 asked);
		// The time to give Worked for what is asked for now
		qint64 Now() const { return clock.elapsed(); }
		// The same on a worker, for calls that ask for several things
		QElapsedTimer Clock() const { return clock; }
		// Something was answered, so there is nothing to wait for any longer. What was asked before the pause says nothing
		// about it.
		void Worked(qint64 asked);
		// For another account
		void Reset();
		bool IsOn() const { return Left() > 0; }
		int Left() const;
		// Told when a pause is over before its time
		void WhenCutShort(std::function<void()> told) { listeners.push_back(std::move(told)); }

	private:
		const int first_ms;
		const int longest_ms;
		int next_ms;
		qint64 began_ms = -1;
		qint64 until_ms = 0;
		// When the newest request that was answered was asked for
		qint64 answered_ms = -1;
		QElapsedTimer clock;
		std::vector<std::function<void()>> listeners;
};

// One kind of call at a time off the GUI thread. A newer one, or Cancel, drops the answer of the one before
// it, and destroying it is safe while a call runs. The pool has to be done before the core closes.
class PsnCall
{
	public:
		PsnCall(QObject *owner, QThreadPool *pool) : pool(pool), target(std::make_shared<Target>()) { target->owner = owner; }
		~PsnCall()
		{
			Cancel();
			QMutexLocker lock(&target->mutex);
			target->owner = nullptr;
		}
		PsnCall(const PsnCall &) = delete;
		PsnCall &operator=(const PsnCall &) = delete;

		bool IsRunning() const { return running; }

		void Cancel()
		{
			stop.request_stop();
			running = false;
			run++;
		}

		// Runs work(stop token) on a worker and gives what it returned to done on the owner's thread
		template<typename Work, typename Done>
		void Start(Work work, Done done)
		{
			StartTelling<char>([work = std::move(work)](const libchiaking::platform::StopToken &stop, const std::function<void(char)> &) mutable { return work(stop); },
				[](char) {}, std::move(done));
		}

		// The same with work(stop token, tell), where tell(news) gives what comes up on the way to told on the owner's
		// thread, in order and as long as this call is wanted
		template<typename News, typename Work, typename Told, typename Done>
		void StartTelling(Work work, Told told, Done done)
		{
			Cancel();
			stop = {};
			running = true;
			std::function<void(News)> tell = [this, target = target, run = run, told = std::move(told)](News news) {
				QMutexLocker lock(&target->mutex);
				if(!target->owner)
					return;
				QMetaObject::invokeMethod(target->owner, [this, target, run, told, news = std::move(news)] {
					if(target->owner && run == this->run)
						told(news);
				}, Qt::QueuedConnection);
			};
			pool->start([this, target = target, work = std::move(work), tell = std::move(tell), done = std::move(done), run = run, token = stop.token()]() mutable {
				// Both may hold the last of what they use, which is let go of before the pool counts as done
				auto answer = work(token, tell);
				QMutexLocker lock(&target->mutex);
				if(!target->owner)
					return;
				// The owner's thread destroys this, so a delivery there finds it whole or not at all
				QMetaObject::invokeMethod(target->owner, [this, target, run, answer = std::move(answer), done = std::move(done)]() mutable {
					if(!target->owner || run != this->run)
						return;
					running = false;
					done(std::move(answer));
				}, Qt::QueuedConnection);
			});
		}

	private:
		struct Target
		{
			QMutex mutex;
			QObject *owner = nullptr;
		};
		QThreadPool *pool;
		std::shared_ptr<Target> target;
		libchiaking::platform::StopSource stop;
		quint64 run = 0;
		bool running = false;
};

#endif // CHIAKI_PSNSERVICE_H
