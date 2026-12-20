// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_ACCOUNTCHANGES_H
#define CHIAKI_ACCOUNTCHANGES_H

#include "savedaccounts.h"

#include <libchiaking/platform/runtime/stop_token.hpp>

#include <QFuture>
#include <QList>
#include <QObject>

#include <functional>

class Settings;

// Work for the account in use that runs elsewhere
struct AccountWork
{
	libchiaking::platform::StopSource *stop;
	QList<QFuture<void>> running;
};

// Asks all of it to stop before waiting for any, so that the slowest alone decides how long it takes
void StopAccountWork(const QList<AccountWork> &work);

// Whether another account may be taken into use, and what follows when one is, when somebody signs in or out,
// and when PlayStation refuses a sign-in
class AccountChanges : public QObject
{
	Q_OBJECT

	public:
		struct Busy
		{
			bool streaming = false;
			// A console that is to be played is waited for
			bool waiting = false;
			bool starting = false;
			bool registering = false;
			bool signing_in = false;
		};
		// What the change is for, which only the app has
		struct Parts
		{
			std::function<Busy()> busy;
			// Ends what runs for the account that leaves, and clears what was loaded for it
			std::function<void()> forget;
			// The core reads the sign-ins again
			std::function<void()> reload;
			std::function<void(quint64 account)> sign_out;
			// Asks for what belongs to the account in use now
			std::function<void()> refresh;
			// The sign-in of the account in use runs out, which is no reason to delete what they haven't sent yet.
			// Comes while that account is still in use
			std::function<void()> expired = {};
		};
		// Holds each change of the account in use up until it calls go_on, for what has to end first and takes
		// a while, such as a voice chat. More changes wait their turn. When nothing is set, none is held up.
		using GoOn = std::function<void()>;
		std::function<void(const GoOn &go_on)> wait_before;
		// Whether somebody here asked for the change that is being made or waits, for wait_before and forget. Not when
		// PlayStation refuses a sign-in, or another copy of the app signs the account out
		bool IsAskedFor() const { return asked_for; }

		AccountChanges(Settings *settings, Parts parts, QObject *parent = nullptr);
		// For another profile. Changes that still wait were for the last one.
		void SetSettings(Settings *settings);

		// Why another account can't be taken into use now, or empty. A sign-in that just ended is no reason.
		QString WhyItStays(bool signing_in = false) const;
		// Somebody chose this account. False when it can't be; then is for once it is in use.
		bool Use(quint64 account, const std::function<void()> &then = {});
		// For what starts a stream by itself, until the app is closed
		bool UseHere(quint64 account, const std::function<void()> &then = {});
		bool AddById(quint64 account, const QString &name);
		// 0 is the one in use. Another account takes its place when there is one.
		bool SignOut(quint64 account);
		// Signs out at once who still waits to be, before another profile opens or the app quits
		void FinishSignOuts();
		// The sign-in is saved, beside the account in use when that is another
		void SignedIn(quint64 account, const QString &name);
		// PlayStation doesn't take this refresh token of the account any more
		void Refused(quint64 account, const QString &refresh_token);

	signals:
		// The account in use or something about it is another now
		void changed();
		void refused(const QString &title, const QString &why);
		// It has to sign in again, as it is needed now
		void signInNeeded();

	private:
		bool MayChange(const QString &why);
		void Do(const std::function<void()> &change, bool asked = true);
		void Next();
		void Change(const std::function<void()> &change, bool refresh = true);

		Settings *settings;
		QMetaObject::Connection follows;
		Parts parts;
		struct Waiting
		{
			std::function<void()> change;
			bool asked;
		};
		QList<Waiting> changes;
		bool changing = false;
		bool asked_for = true;
		// Who signs out once it is their turn
		QList<quint64> leaving;
		// Whose things are loaded
		quint64 known = 0;
		int run = 0;
};

#endif // CHIAKI_ACCOUNTCHANGES_H
