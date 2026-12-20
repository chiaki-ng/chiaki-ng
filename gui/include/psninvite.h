// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNINVITE_H
#define CHIAKI_PSNINVITE_H

#include "psnfriends.h"

#include <QSet>
#include <QStringList>
#include <QTimer>

#include <functional>

// Inviting friends to one party or game session: who is chosen, and what came of the last invitations
class PsnInvite : public QObject
{
	Q_OBJECT
	// Whether there is something to invite to
	Q_PROPERTY(bool ready READ IsReady NOTIFY inviteChanged)
	// The keys of the friends chosen
	Q_PROPERTY(QStringList chosen READ Chosen NOTIFY inviteChanged)
	Q_PROPERTY(bool canInvite READ CanInvite NOTIFY inviteChanged)
	Q_PROPERTY(bool inviting READ IsInviting NOTIFY inviteChanged)
	// "", signIn, refused, slowDown, unavailable or maybe: no answer came, so those that were invited then may have
	// got it. They are no longer chosen, so that inviting them again is up to the person. For a game also gone,
	// when the session has ended, and moved, when there is another one now, to which nobody was invited yet.
	Q_PROPERTY(QString failure READ Failure NOTIFY inviteChanged)
	// How many were invited last and how many may have been, until the choice changes
	Q_PROPERTY(int invited READ Invited NOTIFY inviteChanged)
	Q_PROPERTY(int maybeInvited READ MaybeInvited NOTIFY inviteChanged)

	public:
		using Target = libchiaking::consoles::InvitationTarget;
		// PlayStation Network takes no more at a time
		static constexpr size_t MOST_AT_ONCE = 16;

		// The friends outlive this
		PsnInvite(PsnFriends *friends, QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent = nullptr);

		// Another account, or none: nothing stays of what was chosen
		virtual void SetService(std::shared_ptr<PsnService> service);
		virtual void RenewService(std::shared_ptr<PsnService> service) { this->service = std::move(service); }
		// Another party, or none, has its own choice
		void SetTarget(std::optional<Target> target);

		bool IsReady() const { return service && target; }
		QStringList Chosen() const { return chosen.values(); }
		bool CanInvite() const { return IsReady() && !chosen.isEmpty() && !IsInviting(); }
		bool IsInviting() const { return invite_call.IsRunning(); }
		QString Failure() const { return failure; }
		int Invited() const { return invited; }
		int MaybeInvited() const { return maybe_invited; }

		Q_INVOKABLE void choose(const QString &key);
		// Goes on when the screen closes
		Q_INVOKABLE void invite();

	signals:
		void inviteChanged();

	protected:
		QString failure;
		using OwnSession = std::optional<libchiaking::consoles::OwnGameSession>;
		// Asked right before inviting, whether the session is still the one that is shown
		using Check = std::function<PsnService::Answer<OwnSession>(PsnService &service, const PsnService::StopToken &stop)>;
		virtual Check BeforeInviting() const { return {}; }
		virtual void Checked(const OwnSession &) {}
		// Nothing is chosen, and nothing is on its way
		virtual void Forget();

		std::shared_ptr<PsnPause> pause;
		std::shared_ptr<PsnService> service;
		std::optional<Target> target;

	private:
		struct Sent
		{
			// Whether the session was asked for, and it
			bool checked = false;
			OwnSession session;
			bool tried = false;
			// By the pause's clock, when the last request was made
			qint64 asked = 0;
			size_t accepted = 0;
			std::optional<libchiaking::users::Unanswered> error;
		};
		void Finish(const std::vector<libchiaking::AccountId> &accounts, const std::string &session, const Sent &sent);
		void KeepListed();

		PsnFriends *friends;
		QSet<QString> chosen;
		int invited = 0;
		int maybe_invited = 0;
		PsnCall invite_call;
};

// The id PlayStation Network knows a game by, from one as a console or a game list spells it, or nothing
std::optional<libchiaking::NpTitleId> TitleIdOf(const std::string &title);

// The same for the streamed game, whose online session has to be found first
class PsnGameInvite : public PsnInvite
{
	Q_OBJECT
	// finding, found, none or failed
	Q_PROPERTY(QString session READ Session NOTIFY inviteChanged)
	// Why it failed: signIn, refused, slowDown or unavailable. The first two aren't tried again by themselves.
	Q_PROPERTY(QString sessionFailure READ SessionFailure NOTIFY inviteChanged)
	Q_PROPERTY(int players READ Players NOTIFY inviteChanged)
	Q_PROPERTY(int maxPlayers READ MaxPlayers NOTIFY inviteChanged)
	// Whether anyone with a link can join, and once it is made that link and a picture with its code, if there is one
	Q_PROPERTY(bool canShare READ CanShare NOTIFY inviteChanged)
	Q_PROPERTY(bool sharing READ IsSharing NOTIFY inviteChanged)
	Q_PROPERTY(QString link READ Link NOTIFY inviteChanged)
	Q_PROPERTY(QString linkPicture READ LinkPicture NOTIFY inviteChanged)
	// As failure
	Q_PROPERTY(QString shareFailure READ ShareFailure NOTIFY inviteChanged)

	public:
		struct Pace
		{
			// Between looks for a session while there is none, and after a minute of that
			int look_ms = 5000;
			int later_look_ms = 15000;
			int early_looks = 12;
		};

		struct Game
		{
			// What the console says it runs, asked on a worker, or nothing when it doesn't say
			std::function<std::optional<std::vector<std::string>>(const PsnService::StopToken &)> running;
			// The console, to ask what was played on it last when it doesn't say
			std::optional<libchiaking::consoles::HardwareId> console;
			// The console's. Whether PlayStation lists a PS4 game that runs on a PS5 under PS5 is still to be tried.
			libchiaking::consoles::GamePlatform platform = libchiaking::consoles::GamePlatform::ps5;
		};

		PsnGameInvite(PsnFriends *friends, QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent = nullptr);
		PsnGameInvite(PsnFriends *friends, QThreadPool *pool, std::shared_ptr<PsnPause> pause, QObject *parent, Pace pace);

		void SetService(std::shared_ptr<PsnService> service) override;
		void RenewService(std::shared_ptr<PsnService> service) override;
		// As a stream starts, or nothing as it ends
		void SetGame(std::optional<Game> game);

		QString Session() const;
		QString SessionFailure() const { return session_failure; }
		int Players() const { return session ? static_cast<int>(session->players) : 0; }
		int MaxPlayers() const { return session ? static_cast<int>(session->max_players) : 0; }
		bool CanShare() const { return service && session && session->open_to_anyone; }
		bool IsSharing() const { return link_call.IsRunning(); }
		QString Link() const { return link; }
		QString LinkPicture() const { return link_picture; }
		QString ShareFailure() const { return share_failure; }

		// While this is on the screen
		Q_INVOKABLE void start();
		Q_INVOKABLE void stop();
		// While nobody can see it: what was found stays, but nothing is looked for
		Q_INVOKABLE void rest(bool resting);
		// After it failed
		Q_INVOKABLE void lookAgain();
		Q_INVOKABLE void share();

	protected:
		Check BeforeInviting() const override;
		void Checked(const OwnSession &now) override;
		void Forget() override;

	private:
		// What was played last, kept so that it isn't asked for at every look
		struct Played
		{
			QMutex mutex;
			std::optional<std::vector<std::string>> titles;
		};
		struct Found
		{
			PsnService::Answer<OwnSession> answer;
			std::optional<libchiaking::NpTitleId> title;
			qint64 asked = 0;
		};
		struct Shared
		{
			PsnService::Answer<OwnSession> session;
			PsnService::Answer<libchiaking::consoles::SessionLink> link;
			qint64 asked = 0;
		};

		void Look();
		void LookLater();
		void LookLater(int wait);
		void SetSession(const OwnSession &now);
		void ForgetLink();

		Pace pace;
		std::optional<Game> game;
		std::shared_ptr<Played> played;
		OwnSession session;
		std::optional<libchiaking::NpTitleId> title;
		QString session_failure;
		bool started = false;
		bool resting = false;
		// To look once it doesn't rest any more
		bool look_wanted = false;
		int looks = 0;
		QTimer look_timer;
		PsnCall look_call;
		QString link;
		QString link_picture;
		QString share_failure;
		PsnCall link_call;
};

#endif // CHIAKI_PSNINVITE_H
