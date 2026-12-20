// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnsocial.h"

PsnSocial::PsnSocial(QObject *parent)
	: QObject(parent),
	messages(&pool, nullptr, PsnMessages::Pace(), pause),
	friends(&pool, pause),
	game(&friends, &pool, pause),
	party(&friends, &pool, pause),
	alerts(&messages)
{
	pool.setMaxThreadCount(6);
}

PsnSocial::~PsnSocial()
{
	Stop();
}

void PsnSocial::SetUser(libchiaking::ChiakiNg &chiaki, std::optional<libchiaking::AccountId> account, std::shared_ptr<libchiaking::users::PsUser> user)
{
	SetSignIn(account, user, user ? std::optional(user->account_id()) : std::nullopt, [&] { return CorePsnService(chiaki, user); });
}

void PsnSocial::SetSignIn(std::optional<libchiaking::AccountId> account, std::shared_ptr<const void> sign_in, std::optional<libchiaking::AccountId> owner,
		const std::function<std::shared_ptr<PsnService>()> &service)
{
	// The one before, until the sign-in of the new one has been loaded
	if(sign_in && account && owner != account)
		sign_in.reset();
	if(sign_in && this->sign_in.lock() == sign_in)
		return;
	this->sign_in = sign_in;
	Use(sign_in ? owner : account, sign_in ? service() : nullptr);
}

void PsnSocial::Use(std::optional<libchiaking::AccountId> account, std::shared_ptr<PsnService> service)
{
	const bool same = account && this->account == account;
	if(!service && (!same || expired))
	{
		if(!same)
			SignOut();
		return;
	}
	expired = !service;
	if(!service)
		service = ExpiredPsnService();
	if(same)
	{
		messages.RenewService(service);
		friends.RenewService(service);
		game.RenewService(service);
		party.RenewService(service);
		alerts.RenewService(service);
		return;
	}
	this->account = account;
	messages.SetService(service);
	friends.SetService(service);
	game.SetService(service);
	party.SetService(service);
	alerts.SetService(service);
}

void PsnSocial::SignOut()
{
	sign_in.reset();
	account.reset();
	expired = false;
	messages.SetService(nullptr);
	friends.SetService(nullptr);
	game.SetService(nullptr);
	party.SetService(nullptr);
	alerts.SetService(nullptr);
}

void PsnSocial::Stop()
{
	SignOut();
	pool.waitForDone();
	alerts.WaitForDone();
}
