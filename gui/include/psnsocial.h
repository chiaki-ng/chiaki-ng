// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNSOCIAL_H
#define CHIAKI_PSNSOCIAL_H

#include "psnalerts.h"
#include "psnfriends.h"
#include "psninvite.h"
#include "psnmessages.h"

// What the signed-in account does with other players, for the screens. It works on threads of its own, so
// nothing else waits for PlayStation Network.
class PsnSocial : public QObject
{
	Q_OBJECT
	Q_PROPERTY(PsnMessages *messages READ Messages CONSTANT)
	Q_PROPERTY(PsnFriends *friends READ Friends CONSTANT)
	Q_PROPERTY(PsnAlerts *alerts READ Alerts CONSTANT)
	// Inviting friends to the streamed game, and to the party the player is in
	Q_PROPERTY(PsnGameInvite *game READ Game CONSTANT)
	Q_PROPERTY(PsnInvite *party READ Party CONSTANT)

	public:
		explicit PsnSocial(QObject *parent = nullptr, PsnMessages::Pace pace = {});
		~PsnSocial();

		PsnMessages *Messages() { return &messages; }
		PsnAlerts *Alerts() { return &alerts; }
		PsnFriends *Friends() { return &friends; }
		PsnGameInvite *Game() { return &game; }
		// Whoever knows the party gives it with SetTarget
		PsnInvite *Party() { return &party; }

		// The account in use and its sign-in, which is null while it is expired. The same account again keeps what
		// is there, as after signing in again; another one, or none, starts with nothing.
		void SetUser(libchiaking::ChiakiNg &chiaki, std::optional<libchiaking::AccountId> account, std::shared_ptr<libchiaking::users::PsUser> user);
		// The same for a sign-in of any kind, with the account it belongs to and the service it gives
		void SetSignIn(std::optional<libchiaking::AccountId> account, std::shared_ptr<const void> sign_in, std::optional<libchiaking::AccountId> owner,
				const std::function<std::shared_ptr<PsnService>()> &service);
		// The same with any service
		void Use(std::optional<libchiaking::AccountId> account, std::shared_ptr<PsnService> service);
		// While a stream runs only what can't wait is asked for
		void SetStreaming(bool streaming) { messages.SetStreaming(streaming); alerts.SetStreaming(streaming); }
		// The person signs out, or another profile opens. Calls still running end by themselves.
		void SignOut();
		// The sign-in ran out for good. Nothing is shown any more, but drafts and unsent replies are there again once the
		// same account signs in. Another account, or signing out, drops them.
		void Expire();
		// The same, and waits for them, as the core closes next
		void Stop();

	private:
		std::weak_ptr<const void> sign_in;
		std::optional<libchiaking::AccountId> account;
		// Whose replies were set aside
		std::optional<libchiaking::AccountId> aside;
		bool expired = false;
		// Before what uses it, so it goes after them
		QThreadPool pool;
		const std::shared_ptr<PsnPause> pause = std::make_shared<PsnPause>();
		PsnMessages messages;
		PsnFriends friends;
		PsnGameInvite game;
		PsnInvite party;
		PsnAlerts alerts;

		void Leave();
		void ForgetAside();
};

#endif // CHIAKI_PSNSOCIAL_H
