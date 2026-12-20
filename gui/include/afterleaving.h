// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_AFTERLEAVING_H
#define CHIAKI_AFTERLEAVING_H

#include <QString>
#include <QStringList>

#include <functional>
#include <utility>

// What waits for a voice chat to leave. An account signs out on the profile and the core it was asked on, so that
// comes before another profile opens, whichever was asked first.
class AfterLeaving
{
	public:
		AfterLeaving(std::function<void(const QString &account)> sign_out, std::function<void()> open_profile)
			: sign_out(std::move(sign_out)),
			open_profile(std::move(open_profile)) {}

		void SignOut(const QString &account)
		{
			if(!accounts.contains(account))
				accounts.append(account);
		}
		void OpenProfile() { opens_profile = true; }
		// Someone signed in meanwhile, whose sign-in has to stay
		void KeepSignIn() { accounts.clear(); }

		// The voice chat has left
		void Run()
		{
			RunSignOuts();
			if(std::exchange(opens_profile, false))
				open_profile();
		}
		// The app quits, which needs no other profile
		void Quit()
		{
			opens_profile = false;
			RunSignOuts();
		}

	private:
		void RunSignOuts()
		{
			for(const QString &account : std::exchange(accounts, {}))
				sign_out(account);
		}

		std::function<void(const QString &account)> sign_out;
		std::function<void()> open_profile;
		QStringList accounts;
		bool opens_profile = false;
};

#endif // CHIAKI_AFTERLEAVING_H
