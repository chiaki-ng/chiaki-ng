// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "accountchanges.h"
#include "settings.h"

#include <QPointer>

#include <memory>

void StopAccountWork(const QList<AccountWork> &work)
{
	for(const AccountWork &one : work)
		one.stop->request_stop();
	for(const AccountWork &one : work)
		for(QFuture<void> future : one.running)
			future.waitForFinished();
}

AccountChanges::AccountChanges(Settings *settings, Parts parts, QObject *parent)
	: QObject(parent), settings(settings), parts(std::move(parts))
{
	SetSettings(settings);
}

void AccountChanges::SetSettings(Settings *settings)
{
	// The last settings can be gone already
	disconnect(follows);
	this->settings = settings;
	known = settings->Accounts().InUse();
	run++;
	changes.clear();
	leaving.clear();
	changing = false;
	// Another copy of the app can sign out the account that this one uses. Queued, as a change made here is known by then.
	follows = connect(settings, &Settings::AccountInUseChanged, this, [this, settings] {
		if(settings == this->settings && settings->Accounts().InUse() != known)
			Do([this] {
				if(this->settings->Accounts().InUse() != known)
					Change({});
			}, false);
	}, Qt::QueuedConnection);
}

QString AccountChanges::WhyItStays(bool signing_in) const
{
	const Busy busy = parts.busy();
	if(busy.streaming)
		return tr("End the stream first.");
	if(busy.waiting || busy.starting)
		return tr("A stream is starting. Wait for it or cancel it first.");
	if(busy.registering)
		return tr("A console is being registered. Wait for it to finish.");
	if(busy.signing_in && !signing_in)
		return tr("An account is signing in. Wait for it or cancel it first.");
	return {};
}

bool AccountChanges::MayChange(const QString &why)
{
	if(!why.isEmpty())
		emit refused(tr("Couldn't change accounts"), why);
	return why.isEmpty();
}

void AccountChanges::Do(const std::function<void()> &change, bool asked)
{
	changes.append({change, asked});
	Next();
}

void AccountChanges::Next()
{
	if(changing || changes.isEmpty())
		return;
	changing = true;
	const Waiting next = changes.takeFirst();
	asked_for = next.asked;
	const auto go_on = [self = QPointer(this), run = run, change = next.change, done = std::make_shared<bool>(false)] {
		if(!self || run != self->run || std::exchange(*done, true))
			return;
		change();
		if(!self || run != self->run)
			return;
		self->changing = false;
		self->Next();
	};
	if(wait_before)
		wait_before(go_on);
	else
		go_on();
}

void AccountChanges::Change(const std::function<void()> &change, bool refresh)
{
	parts.forget();
	if(change)
		change();
	known = settings->Accounts().InUse();
	parts.reload();
	emit changed();
	if(refresh)
		parts.refresh();
}

bool AccountChanges::Use(quint64 account, const std::function<void()> &then)
{
	if(!settings->Accounts().Holds(account))
		return false;
	const auto stay = [this, account, then] {
		// It can have been in use only until the app is closed, and now somebody chose it
		settings->UseAccount(account);
		if(then)
			then();
	};
	// Unless another comes into use before, as the last choice counts
	if(account == settings->Accounts().InUse() && !changing)
	{
		stay();
		return true;
	}
	if(!MayChange(WhyItStays()))
		return false;
	Do([this, account, then, stay] {
		if(!settings->Accounts().Holds(account))
			return;
		if(account == settings->Accounts().InUse())
		{
			stay();
			return;
		}
		if(!MayChange(WhyItStays()))
			return;
		Change([this, account] { settings->UseAccount(account); });
		if(settings->Accounts().KindOf(account) == AccountKind::Expired)
			emit signInNeeded();
		if(then)
			then();
	});
	return true;
}

bool AccountChanges::UseHere(quint64 account, const std::function<void()> &then)
{
	if(!settings->Accounts().Holds(account))
		return false;
	if(account == settings->Accounts().InUse() && !changing)
	{
		if(then)
			then();
		return true;
	}
	const auto why = [this] {
		Busy busy = parts.busy();
		// The stream this is for takes the place of one that is only waited for
		if(!busy.streaming && !busy.registering && !busy.signing_in && busy.waiting)
			return QString();
		return WhyItStays();
	};
	if(!MayChange(why()))
		return false;
	Do([this, account, then, why] {
		if(!settings->Accounts().Holds(account))
			return;
		// The one before it was for the same account, and can have started its stream
		if(account == settings->Accounts().InUse())
		{
			if(then)
				then();
			return;
		}
		if(!MayChange(why()))
			return;
		Change([this, account] { settings->UseAccountHere(account); });
		if(then)
			then();
	});
	return true;
}

bool AccountChanges::AddById(quint64 account, const QString &name)
{
	if(!MayChange(WhyItStays()))
		return false;
	Do([this, account, name] {
		if(MayChange(WhyItStays()))
			Change([this, account, name] { settings->AddAccountById(account, name); });
	});
	return true;
}

bool AccountChanges::SignOut(quint64 account)
{
	if(account && !settings->Accounts().Holds(account))
		return false;
	if(account && account != settings->Accounts().InUse())
	{
		parts.sign_out(account);
		emit changed();
		return true;
	}
	// With one account nothing takes its place, and a stream ends by itself
	const auto why = [this] { return settings->Accounts().HasOthers() ? WhyItStays() : QString(); };
	if(!MayChange(why()))
		return false;
	account = settings->Accounts().InUse();
	if(leaving.contains(account))
		return true;
	leaving.append(account);
	Do([this, account, why] {
		// Signed in again meanwhile, or gone already
		if(!leaving.removeOne(account) || (account && !settings->Accounts().Holds(account)))
			return;
		// Another account came into use before it was their turn
		if(account != settings->Accounts().InUse())
		{
			if(account)
				parts.sign_out(account);
			emit changed();
			return;
		}
		if(MayChange(why()))
			Change([this, account] { parts.sign_out(account); }, settings->Accounts().HasOthers());
	});
	return true;
}

void AccountChanges::FinishSignOuts()
{
	asked_for = true;
	for(const quint64 account : std::exchange(leaving, {}))
	{
		if(account && !settings->Accounts().Holds(account))
			continue;
		if(account == settings->Accounts().InUse())
			parts.forget();
		else if(!account)
			continue;
		parts.sign_out(account);
	}
	known = settings->Accounts().InUse();
}

void AccountChanges::SignedIn(quint64 account, const QString &name)
{
	auto held = settings->Accounts().Find(account);
	if(!account || !held)
		return;
	if(!name.isEmpty() && held->name != name)
		settings->ChangeAccount(account, [&name](SavedAccount &saved) {
			saved.name = name;
			return true;
		});
	leaving.removeAll(account);
	Do([this, account] {
		if(!settings->Accounts().Holds(account))
			return;
		// A link can have started a stream while the code was approved elsewhere
		if(account != settings->Accounts().InUse() && !WhyItStays(true).isEmpty())
		{
			emit refused(tr("Account added"), tr("Choose it on the account page once nothing is playing."));
			emit changed();
			return;
		}
		Change([this, account] { settings->UseAccount(account); });
	});
}

void AccountChanges::Refused(quint64 account, const QString &refresh_token)
{
	// Asked for again when it is used
	const auto expire = [this, account, refresh_token] {
		if(settings->ExpireAccount(account, refresh_token))
			parts.reload();
	};
	if(account != settings->Accounts().InUse())
	{
		expire();
		return;
	}
	Do([this, account, refresh_token, expire] {
		if(account != settings->Accounts().InUse())
		{
			expire();
			return;
		}
		// Another copy of the app can have renewed it while this one was refused with the old one
		bool expired = settings->HasSignIn(account, refresh_token);
		if(expired)
			Change([&] {
				// First, as an only account is gone after that. When another copy renews it in this moment, the same
				// account stays and has it all back
				if(parts.expired)
					parts.expired();
				expired = settings->ExpireAccount(account, refresh_token);
			}, false);
		if(expired)
			emit signInNeeded();
		else
			parts.refresh();
	}, false);
}
