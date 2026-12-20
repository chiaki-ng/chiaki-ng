// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "signinrenewal.h"

#include <algorithm>
#include <utility>

SignInRenewal::SignInRenewal(Ask ask, QObject *parent, int retry_ms)
	: QObject(parent)
	, ask(std::move(ask))
	, retry_ms(retry_ms)
{
	retry.setSingleShot(true);
	connect(&retry, &QTimer::timeout, this, &SignInRenewal::Try);
}

void SignInRenewal::Once(std::function<void()> renewed, std::function<void()> failed)
{
	Begin(std::move(renewed), std::move(failed), 1);
	Try();
}

void SignInRenewal::Patiently(std::function<void()> renewed, std::function<void()> failed)
{
	Begin(std::move(renewed), std::move(failed), TRIES);
	retry.start(retry_ms);
}

void SignInRenewal::Begin(std::function<void()> renewed, std::function<void()> failed, int tries)
{
	Cancel();
	this->renewed = std::move(renewed);
	this->failed = std::move(failed);
	tries_left = tries;
	pending = true;
}

void SignInRenewal::Cancel()
{
	generation++;
	pending = false;
	retry.stop();
	renewed = nullptr;
	failed = nullptr;
}

void SignInRenewal::Try()
{
	asked.start();
	const bool signed_in = ask([this, wanted = generation](bool success) {
		if(wanted != generation)
			return;
		if(success || --tries_left <= 0)
			End(success);
		else
			retry.start(static_cast<int>(std::max<qint64>(0, retry_ms - asked.elapsed())));
	});
	if(!signed_in)
		End(false);
}

void SignInRenewal::End(bool success)
{
	const auto next = success ? renewed : failed;
	Cancel();
	if(next)
		next();
}
