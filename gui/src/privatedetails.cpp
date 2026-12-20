// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "privatedetails.h"
#include "settings.h"

LogRedactor RedactorFor(const Settings &settings)
{
	LogRedactor result = LogRedactor::Shared();
	for(const auto &host : settings.GetAllPairings())
	{
		result.AddKnown("console", host.GetServerNickname());
		result.AddKnown("mac", host.GetServerMAC().ToString());
		result.AddKnown("address", host.GetLastAddress());
		result.AddKnown("secret", QString::fromLatin1(host.GetRPRegistKey().toHex()));
		result.AddKnown("secret", QString::fromLatin1(host.GetRPKey().toHex()));
		result.AddKnown("secret", QString::fromLatin1(host.GetRPRegistKey().split('\0').first()));
	}
	for(const auto &host : settings.GetHiddenHosts())
		result.AddKnown("console", host.GetNickname());
	for(const auto &host : settings.GetManualHosts())
		result.AddKnown("address", host.GetHost());
	for(const QString &profile : settings.GetProfiles())
		result.AddKnownName("profile", profile);
	result.AddKnownName("profile", settings.GetCurrentProfile());
	for(const ControllerPreferences &controller : settings.GetAllControllerPreferences())
		result.AddKnownName("controller", controller.nickname);
	result.AddKnownName("online-id", settings.GetPsnOnlineId());
	result.AddKnown("account", settings.GetPsnAccountId());
	result.AddKnown("account", QString::fromLatin1(QByteArray::fromBase64(settings.GetPsnAccountId().toUtf8()).toHex()));
	result.AddKnown("secret", settings.GetPsnAuthToken());
	result.AddKnown("secret", settings.GetPsnRefreshToken());
	result.AddKnown("secret", settings.GetPsnAppToken());
	result.AddKnown("secret", settings.GetPsnAppRefreshToken());
	result.AddKnown("secret", settings.GetPsnDeviceId());
	for(const SavedAccount &account : settings.Accounts().All())
	{
		result.AddKnownName("online-id", account.name);
		result.AddKnownName("online-id", settings.Accounts().OwnName(account.id));
		result.AddKnown("account", SavedAccounts::Base64Of(account.id));
		result.AddKnown("account", QString::fromLatin1(QByteArray::fromBase64(SavedAccounts::Base64Of(account.id).toUtf8()).toHex()));
		result.AddKnown("account", QString::number(account.id));
		for(const QString &secret : {account.token, account.refresh_token, account.app_token, account.app_refresh_token, account.device_id})
			result.AddKnown("secret", secret);
	}
	const auto users = settings.GetHomeUsers();
	for(const QString &name : users)
		result.AddKnownName("online-id", name);
	return result;
}
