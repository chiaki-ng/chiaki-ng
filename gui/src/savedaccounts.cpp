// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "savedaccounts.h"
#include "settingswrite.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QScopeGuard>
#include <QtEndian>

#include <algorithm>

// Under settings/, which every version removes with a profile
static const QString others_group = QStringLiteral("settings/psn_accounts");
static const QString info_group = QStringLiteral("settings/psn_account_info");
static const QString pairings_group = QStringLiteral("settings/account_hosts");
// There while the pairings beside the rows count, and true while the rows don't, as they are being written
static const QString writing_key = QStringLiteral("settings/account_hosts/writing");
// Whose the keys of the account in use are. The released versions write some of those and not this.
static const QString in_use_key = QStringLiteral("settings/psn_accounts/in_use");

static QString InfoKey(quint64 id, const char *name)
{
	return info_group + '/' + QString::number(id) + '/' + name;
}

static QStringList GroupsOf(QSettings &settings, const QString &group)
{
	settings.beginGroup(group);
	const QStringList groups = settings.childGroups();
	settings.endGroup();
	return groups;
}

quint64 SavedAccounts::IdOf(const QString &base64)
{
	const QByteArray bytes = QByteArray::fromBase64(base64.toUtf8());
	return bytes.size() == sizeof(quint64) ? qFromLittleEndian<quint64>(bytes.constData()) : 0;
}

quint64 SavedAccounts::IdOfTyped(const QString &text)
{
	const QString typed = text.trimmed();
	// The number has a dozen digits or more, and the base64 form 11 characters and an = that may be left off, so the
	// two are never confused, and a short number such as a PIN in the wrong field is no account
	if(typed.size() >= 12 && typed.size() <= 20
		&& std::all_of(typed.begin(), typed.end(), [](QChar c) { return c >= u'0' && c <= u'9'; }))
	{
		bool ok = false;
		const quint64 number = typed.toULongLong(&ok);
		return ok ? number : 0;
	}
	if(typed.size() != 11 && !(typed.size() == 12 && typed.endsWith(u'=')))
		return 0;
	// Strictly, so that a mistyped character is refused instead of skipped
	const auto decoded = QByteArray::fromBase64Encoding(typed.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
	if(!decoded || decoded.decoded.size() != sizeof(quint64))
		return 0;
	return qFromLittleEndian<quint64>(decoded.decoded.constData());
}

QString SavedAccounts::Base64Of(quint64 id)
{
	QByteArray bytes(sizeof(quint64), 0);
	qToLittleEndian(id, bytes.data());
	return QString::fromLatin1(bytes.toBase64());
}

SavedAccounts::SavedAccounts(QSettings &settings) : settings(settings)
{
	Repair();
	here = InFile();
}

quint64 SavedAccounts::UsedBefore(const QSettings &settings)
{
	const quint64 now = IdOf(settings.value("settings/psn_account_id").toString());
	return now ? now : settings.value(in_use_key).toULongLong();
}

// The refresh token is written last, so an account without one there is only half written
static QString OtherKey(quint64 id, const char *name)
{
	return others_group + '/' + QString::number(id) + '/' + name;
}

QList<quint64> SavedAccounts::Others() const
{
	QList<quint64> ids;
	for(const QString &name : GroupsOf(settings, others_group))
		if(const quint64 id = name.toULongLong(); id && settings.contains(OtherKey(id, "refresh_token")))
			ids.append(id);
	return ids;
}

bool SavedAccounts::HasOthers(QSettings &settings)
{
	return std::ranges::any_of(GroupsOf(settings, others_group), [&settings](const QString &name) { return name.toULongLong() && settings.contains(OtherKey(name.toULongLong(), "refresh_token")); });
}

bool SavedAccounts::HasOthers() const
{
	return !Others().isEmpty();
}

SavedAccount SavedAccounts::ReadOther(quint64 id) const
{
	SavedAccount account;
	account.id = id;
	account.name = settings.value(OtherKey(id, "online_id")).toString();
	account.token = settings.value(OtherKey(id, "auth_token")).toString();
	account.token_expiry = settings.value(OtherKey(id, "auth_token_expiry")).toString();
	account.refresh_token = settings.value(OtherKey(id, "refresh_token")).toString();
	account.device_id = settings.value(OtherKey(id, "device_id")).toString();
	account.app_token = settings.value(OtherKey(id, "app_token")).toString();
	account.app_token_expiry = settings.value(OtherKey(id, "app_token_expiry")).toLongLong();
	account.app_refresh_token = settings.value(OtherKey(id, "app_refresh_token")).toString();
	return account;
}

// A released version knows only the account in use, and the app can be stopped while one takes another's place
void SavedAccounts::Repair()
{
	// Half written or half removed
	for(const QString &name : GroupsOf(settings, others_group))
		if(!IsOther(name.toULongLong()))
			SettingsWrite::Remove(settings, others_group + '/' + name);

	// Released versions sign in and out without the name, the device and the access to PSN's pages, so those there
	// can be the last account's
	const quint64 now = InFile(), noted = settings.value(in_use_key).toULongLong();
	const quint64 app_account = settings.value("settings/psn_app_account").toULongLong();
	const bool nobody = !ReadInFile().HasSignIn() && KindOf(now) == AccountKind::Signed;
	if(app_account != now && (app_account || (noted && noted != now)))
		ForgetLast();
	else if(nobody && (!now || settings.contains("settings/psn_app_account") || settings.contains("settings/psn_device_id")
		|| !settings.value("settings/psn_auth_token").toString().isEmpty()))
		ForgetLast();
	SavedAccount current = ReadInFile();
	if(current.HasSignIn() && KindOf(current.id) != AccountKind::Signed)
		SetKind(current.id, AccountKind::Signed);
	if(IsOther(current.id))
	{
		const SavedAccount beside = ReadOther(current.id);
		if(!current.HasSignIn())
			WriteInFile(beside);
		else
		{
			if(current.name.isEmpty())
				current.name = beside.name;
			// The app token is the first of these that goes, and the app refresh token is written last
			if(current.app_token.isEmpty() || (current.app_refresh_token.isEmpty() && !beside.app_refresh_token.isEmpty()))
			{
				current.app_token = beside.app_token;
				current.app_token_expiry = beside.app_token_expiry;
				current.app_refresh_token = beside.app_refresh_token;
				if(!beside.device_id.isEmpty())
					current.device_id = beside.device_id;
			}
			if(current.device_id.isEmpty())
				current.device_id = beside.device_id;
			WriteInFile(current);
		}
		DropOther(current.id);
	}
	if(!IsKept(ReadInFile()))
		UseFirst();
	for(const QString &name : GroupsOf(settings, info_group))
		if(!Holds(name.toULongLong()))
			SettingsWrite::Remove(settings, info_group + '/' + name);
	NoteInUse();
}

void SavedAccounts::ForgetLast()
{
	if(!settings.value("settings/psn_online_id").toString().isEmpty())
		SettingsWrite::Set(settings, "settings/psn_online_id", QString());
	if(!ReadInFile().HasSignIn())
		for(const char *key : {"settings/psn_auth_token", "settings/psn_auth_token_expiry"})
			if(!settings.value(key).toString().isEmpty())
				SettingsWrite::Set(settings, key, QString());
	// Whose they were goes last, as it is what tells that they aren't this account's
	for(const char *key : {"settings/psn_device_id", "settings/psn_app_token", "settings/psn_app_token_expiry", "settings/psn_app_refresh_token", "settings/psn_app_account"})
		if(settings.contains(key))
			SettingsWrite::Remove(settings, key);
}

void SavedAccounts::NoteInUse()
{
	// Also needed for pairings that say whose they are
	const bool wanted = InFile() && (HasOthers() || settings.contains(writing_key));
	if(!wanted)
	{
		if(settings.contains(in_use_key))
			SettingsWrite::Remove(settings, in_use_key);
	}
	else if(settings.value(in_use_key).toULongLong() != InFile())
		SettingsWrite::Set(settings, in_use_key, InFile());
}

void SavedAccounts::Settle() const
{
	if(!Holds(here))
		here = InFile();
}

quint64 SavedAccounts::InFile() const
{
	return IdOf(settings.value("settings/psn_account_id").toString());
}

// When this copy of the app has nobody, or its account was signed out by another one, the file says who is next
quint64 SavedAccounts::InUse() const
{
	Settle();
	return here;
}

SavedAccount SavedAccounts::Current() const
{
	return InUse() == InFile() ? ReadInFile() : ReadOther(InUse());
}

bool SavedAccounts::IsOther(quint64 id) const
{
	return id && settings.contains(OtherKey(id, "refresh_token"));
}

SavedAccount SavedAccounts::ReadInFile() const
{
	SavedAccount account;
	account.id = InFile();
	account.name = settings.value("settings/psn_online_id").toString();
	account.token = settings.value("settings/psn_auth_token").toString();
	account.token_expiry = settings.value("settings/psn_auth_token_expiry").toString();
	account.refresh_token = settings.value("settings/psn_refresh_token").toString();
	account.device_id = settings.value("settings/psn_device_id").toString();
	if(account.id && settings.value("settings/psn_app_account").toULongLong() == account.id)
	{
		account.app_token = settings.value("settings/psn_app_token").toString();
		account.app_token_expiry = settings.value("settings/psn_app_token_expiry").toLongLong();
		account.app_refresh_token = settings.value("settings/psn_app_refresh_token").toString();
	}
	return account;
}

void SavedAccounts::WriteInFile(const SavedAccount &account)
{
	const QString id = account.id ? Base64Of(account.id) : QString();
	const quint64 last = InFile();
	const bool another = settings.value("settings/psn_account_id").toString() != id;
	const auto note = [this](quint64 whose) {
		if(whose && settings.value(in_use_key).toULongLong() != whose)
			SettingsWrite::Set(settings, in_use_key, whose);
	};
	// When this stops halfway, no token is there with another account's ID or with none. A released version can sign
	// in somebody then, so it is also noted at each point whose the name, the device and the app tokens are.
	if(another)
		note(last);
	if(another || !account.HasSignIn())
		for(const char *key : {"settings/psn_refresh_token", "settings/psn_auth_token"})
			SettingsWrite::Set(settings, key, QString());
	if(another)
	{
		SettingsWrite::Set(settings, "settings/psn_account_id", QString());
		ForgetLast();
		note(account.id);
	}
	if(account.app_token.isEmpty() && account.app_refresh_token.isEmpty())
	{
		for(const char *key : {"settings/psn_app_account", "settings/psn_app_token", "settings/psn_app_token_expiry", "settings/psn_app_refresh_token"})
			SettingsWrite::Remove(settings, key);
	}
	else
	{
		SettingsWrite::Set(settings, "settings/psn_app_account", account.id);
		SettingsWrite::Set(settings, "settings/psn_app_token", account.app_token);
		SettingsWrite::Set(settings, "settings/psn_app_token_expiry", account.app_token_expiry);
		SettingsWrite::Set(settings, "settings/psn_app_refresh_token", account.app_refresh_token);
	}
	if(account.device_id.isEmpty())
		SettingsWrite::Remove(settings, "settings/psn_device_id");
	else
		SettingsWrite::Set(settings, "settings/psn_device_id", account.device_id);
	SettingsWrite::Set(settings, "settings/psn_online_id", account.name);
	SettingsWrite::Set(settings, "settings/psn_account_id", id);
	SettingsWrite::Set(settings, "settings/psn_auth_token", account.token);
	SettingsWrite::Set(settings, "settings/psn_auth_token_expiry", account.token_expiry);
	SettingsWrite::Set(settings, "settings/psn_refresh_token", account.refresh_token);
}

void SavedAccounts::WriteOther(const SavedAccount &account)
{
	SettingsWrite::Set(settings, OtherKey(account.id, "online_id"), account.name);
	SettingsWrite::Set(settings, OtherKey(account.id, "auth_token"), account.token);
	SettingsWrite::Set(settings, OtherKey(account.id, "auth_token_expiry"), account.token_expiry);
	SettingsWrite::Set(settings, OtherKey(account.id, "device_id"), account.device_id);
	SettingsWrite::Set(settings, OtherKey(account.id, "app_token"), account.app_token);
	SettingsWrite::Set(settings, OtherKey(account.id, "app_token_expiry"), account.app_token_expiry);
	SettingsWrite::Set(settings, OtherKey(account.id, "app_refresh_token"), account.app_refresh_token);
	SettingsWrite::Set(settings, OtherKey(account.id, "refresh_token"), account.refresh_token);
}

void SavedAccounts::DropOther(quint64 id)
{
	// First, so that nothing is left of it that could be taken for an account
	if(IsOther(id))
		SettingsWrite::Remove(settings, OtherKey(id, "refresh_token"));
	SettingsWrite::Remove(settings, others_group + '/' + QString::number(id));
}

bool SavedAccounts::IsKept(const SavedAccount &account) const
{
	return account.id && (account.HasSignIn() || KindOf(account.id) != AccountKind::Signed);
}

int SavedAccounts::PlaceOf(quint64 id) const
{
	return settings.value(InfoKey(id, "added")).toInt();
}

QList<SavedAccount> SavedAccounts::All() const
{
	QList<SavedAccount> all;
	for(const quint64 id : Others())
		all.append(ReadOther(id));
	if(const SavedAccount current = ReadInFile(); IsKept(current) && !IsOther(current.id))
		all.append(current);
	std::sort(all.begin(), all.end(), [this](const SavedAccount &a, const SavedAccount &b) {
		return std::pair(PlaceOf(a.id), a.id) < std::pair(PlaceOf(b.id), b.id);
	});
	return all;
}

std::optional<SavedAccount> SavedAccounts::Find(quint64 id) const
{
	if(id == InFile())
	{
		// The released versions could save a sign-in whose ID they didn't get
		const SavedAccount account = ReadInFile();
		return id || account.HasSignIn() ? std::optional(account) : std::nullopt;
	}
	return IsOther(id) ? std::optional(ReadOther(id)) : std::nullopt;
}

void SavedAccounts::Save(const SavedAccount &account)
{
	const SavedAccount current = ReadInFile();
	if(!account.id)
	{
		if(current.id)
			return;
		SettingsWrite::Set(settings, "settings/psn_auth_token", account.token);
		SettingsWrite::Set(settings, "settings/psn_auth_token_expiry", account.token_expiry);
		SettingsWrite::Set(settings, "settings/psn_refresh_token", account.refresh_token);
		return;
	}
	if(IsOther(account.id))
		WriteOther(account);
	else if(account.id == current.id || !IsKept(current))
		WriteInFile(account);
	else
	{
		int last = 0;
		for(const SavedAccount &held : All())
			last = std::max(last, PlaceOf(held.id));
		SettingsWrite::Set(settings, InfoKey(account.id, "added"), last + 1);
		WriteOther(account);
	}
	if(account.HasSignIn() && KindOf(account.id) != AccountKind::Signed)
		SetKind(account.id, AccountKind::Signed);
	NoteInUse();
}

bool SavedAccounts::Use(quint64 id)
{
	if(!Holds(id))
		return false;
	here = id;
	if(!IsOther(id))
		return true;
	const SavedAccount next = ReadOther(id);
	if(const SavedAccount current = ReadInFile(); IsKept(current))
		WriteOther(current);
	WriteInFile(next);
	DropOther(id);
	NoteInUse();
	return true;
}

bool SavedAccounts::UseHere(quint64 id)
{
	if(!Holds(id))
		return false;
	here = id;
	return true;
}

void SavedAccounts::UseFirst()
{
	const auto held = All();
	// The one that this copy of the app uses goes before the first
	const quint64 wanted = IsOther(here) ? here : 0;
	const auto first = std::find_if(held.begin(), held.end(), [&](const SavedAccount &account) { return wanted ? account.id == wanted : IsOther(account.id); });
	if(first == held.end())
		return;
	WriteInFile(*first);
	DropOther(first->id);
}

void SavedAccounts::Remove(quint64 id)
{
	if(id && IsOther(id))
		DropOther(id);
	else if(id == InFile())
	{
		// Also without an ID, where there are tokens that belong to nobody known
		WriteInFile({});
		UseFirst();
	}
	else
		return;
	SettingsWrite::Remove(settings, info_group + '/' + QString::number(id));
	NoteInUse();
	// From now on this copy keeps the one that took its place
	Settle();
}

AccountKind SavedAccounts::KindOf(quint64 id) const
{
	const QString kind = settings.value(InfoKey(id, "kind")).toString();
	return kind == QStringLiteral("id") ? AccountKind::IdOnly : kind == QStringLiteral("expired") ? AccountKind::Expired : AccountKind::Signed;
}

void SavedAccounts::SetKind(quint64 id, AccountKind kind)
{
	if(kind == AccountKind::Signed)
		SettingsWrite::Remove(settings, InfoKey(id, "kind"));
	else
		SettingsWrite::Set(settings, InfoKey(id, "kind"), kind == AccountKind::IdOnly ? QStringLiteral("id") : QStringLiteral("expired"));
}

QString SavedAccounts::Picture(quint64 id) const
{
	return settings.value(InfoKey(id, "picture")).toString();
}

void SavedAccounts::SetPicture(quint64 id, const QString &address)
{
	if(Holds(id) && Picture(id) != address)
		SettingsWrite::Set(settings, InfoKey(id, "picture"), address);
}

QString SavedAccounts::OwnName(quint64 id) const
{
	return settings.value(InfoKey(id, "own_name")).toString();
}

void SavedAccounts::SetOwnName(quint64 id, const QString &name)
{
	if(!Holds(id) || OwnName(id) == name)
		return;
	if(name.isEmpty())
		SettingsWrite::Remove(settings, InfoKey(id, "own_name"));
	else
		SettingsWrite::Set(settings, InfoKey(id, "own_name"), name);
}

QString SavedAccounts::ShownName(const SavedAccount &account) const
{
	return account.name.isEmpty() ? OwnName(account.id) : account.name;
}

void SavedAccounts::LeaveOut(QSettings &settings)
{
	SettingsWrite::Remove(settings, others_group);
	SettingsWrite::Remove(settings, info_group);
}

void SavedAccounts::KeepThrough(QSettings &target, const std::function<void()> &import)
{
	struct Kept { SavedAccount account; AccountKind kind; int place; QString picture, own_name; };
	QList<Kept> kept;
	{
		const SavedAccounts before(target);
		if(before.HasOthers())
		{
			for(const SavedAccount &account : before.All())
			{
				const Kept one{account, before.KindOf(account.id), before.PlaceOf(account.id), before.Picture(account.id), before.OwnName(account.id)};
				// In front, as it stays in use when the file has no account
				if(account.id == before.InUse())
					kept.prepend(one);
				else
					kept.append(one);
			}
		}
	}
	import();
	LeaveOut(target);
	SavedAccounts after(target);
	for(const Kept &one : std::as_const(kept))
	{
		const quint64 id = one.account.id;
		if(one.account.HasSignIn() || id != after.InUse())
		{
			// First, as it is what an account without a sign-in is held for
			after.SetKind(id, one.kind);
			after.Save(one.account);
		}
		SettingsWrite::Set(target, InfoKey(id, "added"), one.place);
		if(!one.picture.isEmpty())
			after.SetPicture(id, one.picture);
		if(!one.own_name.isEmpty())
			after.SetOwnName(id, one.own_name);
	}
}

SavedAccount MergedSignIn(const SavedAccount &base, const SavedAccount &saved, const SavedAccount &current)
{
	SavedAccount merged = current;
	if(!saved.name.isEmpty() && saved.name != base.name)
		merged.name = saved.name;
	// An access token alone doesn't go with a refresh token that somebody else renewed meanwhile
	const bool refreshed = saved.refresh_token != base.refresh_token;
	if(!saved.refresh_token.isEmpty() && (refreshed || (saved.token != base.token && current.refresh_token == base.refresh_token)))
	{
		merged.refresh_token = saved.refresh_token;
		merged.token = saved.token;
		merged.token_expiry = saved.token_expiry;
	}
	const bool app_refreshed = saved.app_refresh_token != base.app_refresh_token;
	if(app_refreshed || (saved.app_token != base.app_token && current.app_refresh_token == base.app_refresh_token))
	{
		merged.app_token = saved.app_token;
		merged.app_token_expiry = saved.app_token_expiry;
		merged.app_refresh_token = saved.app_refresh_token;
	}
	if(!saved.device_id.isEmpty() && saved.device_id != base.device_id)
		merged.device_id = saved.device_id;
	return merged;
}

// The same pairing with what is known of the console itself taken from another one
static RegisteredHost With(const RegisteredHost &pairing, const RegisteredHost &console, quint64 account)
{
	RegisteredHost host(console.GetTarget(), console.GetServerMAC(), console.GetServerNickname(), pairing.GetRPRegistKey(),
		pairing.GetRPKey(), pairing.GetRPKeyType(), account,
		console.GetDeviceUid().isEmpty() ? pairing.GetDeviceUid() : console.GetDeviceUid(), console.GetLastAddress());
	host.KeepAppFields(pairing);
	return host;
}

// A pairing that has no account belongs to the one in use
static bool IsOf(const RegisteredHost &host, quint64 account, quint64 in_use)
{
	return host.GetAccountId() == account || (!host.GetAccountId() && account == in_use) || (!account && host.GetAccountId() == in_use);
}

static QString PairingName(const RegisteredHost &host)
{
	return host.GetServerMAC().ToString() + '-' + QString::number(host.GetAccountId());
}

static bool IsSaved(const RegisteredHost &a, const RegisteredHost &b)
{
	return a.GetTarget() == b.GetTarget() && a.GetServerMAC() == b.GetServerMAC() && a.GetServerNickname() == b.GetServerNickname()
		&& a.GetRPRegistKey() == b.GetRPRegistKey() && a.GetRPKey() == b.GetRPKey() && a.GetRPKeyType() == b.GetRPKeyType()
		&& a.GetConsolePin() == b.GetConsolePin() && a.GetAccountId() == b.GetAccountId() && a.GetDeviceUid() == b.GetDeviceUid()
		&& a.GetLastAddress() == b.GetLastAddress();
}

static QList<RegisteredHost> ReadRows(QSettings &settings)
{
	QList<RegisteredHost> rows;
	const int count = settings.beginReadArray("registered_hosts");
	for(int i = 0; i < count; i++)
	{
		settings.setArrayIndex(i);
		rows.append(RegisteredHost::LoadFromSettings(&settings));
	}
	settings.endArray();
	return rows;
}

// A pairing is one value, so that it is there whole or not at all
static QString PairingText(const RegisteredHost &host)
{
	return QString::fromLatin1(QJsonDocument(QJsonObject{
		{"target", static_cast<int>(host.GetTarget())},
		{"mac", host.GetServerMAC().ToString()},
		{"name", host.GetServerNickname()},
		{"regist_key", QString::fromLatin1(host.GetRPRegistKey().toBase64())},
		{"key", QString::fromLatin1(host.GetRPKey().toBase64())},
		{"key_type", static_cast<qint64>(host.GetRPKeyType())},
		{"pin", host.GetConsolePin()},
		// JSON numbers don't reach that far
		{"account", QString::number(host.GetAccountId())},
		{"device_uid", host.GetDeviceUid()},
		{"address", host.GetLastAddress()}}).toJson(QJsonDocument::Compact).toBase64());
}

static std::optional<RegisteredHost> ReadPairing(const QString &text)
{
	const QJsonObject saved = QJsonDocument::fromJson(QByteArray::fromBase64(text.toLatin1())).object();
	const auto bytes = [&saved](const char *name) { return QByteArray::fromBase64(saved.value(QLatin1String(name)).toString().toLatin1()); };
	const QByteArray mac = QByteArray::fromHex(saved.value("mac").toString().toLatin1());
	if(mac.size() != 6)
		return std::nullopt;
	RegisteredHost host(static_cast<ChiakiTarget>(saved.value("target").toInt()), HostMAC(reinterpret_cast<const uint8_t *>(mac.constData())),
		saved.value("name").toString(), bytes("regist_key"), bytes("key"), static_cast<uint32_t>(saved.value("key_type").toInteger()),
		saved.value("account").toString().toULongLong(), saved.value("device_uid").toString(), saved.value("address").toString());
	host.SetConsolePin(host, saved.value("pin").toString());
	return host;
}

// By their names
static QMap<QString, QString> ReadPairings(QSettings &settings)
{
	QMap<QString, QString> pairings;
	settings.beginGroup(pairings_group);
	for(const QString &name : settings.childKeys())
		if(name != QStringLiteral("writing"))
			pairings.insert(name, settings.value(name).toString());
	settings.endGroup();
	return pairings;
}

// Writes over the rows that are there, where hosts are all those of before with some more, or some of them. Every
// version takes the last row of a console, so while a row is half written the console it gets has to be whole in
// another one that counts: in the next row when the consoles move up, and in the one before when they move down,
// where the row stays that of the console it had, which is whole after it.
static void MoveRows(QSettings &settings, const QList<RegisteredHost> &before, const QList<RegisteredHost> &hosts)
{
	const int count = hosts.size();
	const bool up = count <= before.size();
	const auto write = [&](int i) {
		if(i < before.size() && IsSaved(before[i], hosts[i]))
			return;
		settings.beginGroup("registered_hosts/" + QString::number(i + 1));
		const auto end = qScopeGuard([&settings] { settings.endGroup(); });
		if(up && before[i].GetServerMAC() != hosts[i].GetServerMAC())
		{
			SettingsWrite::Set(settings, "server_mac", QByteArray(reinterpret_cast<const char *>(hosts[i].GetServerMAC().GetMAC()), 6));
			SettingsWrite::Set(settings, "server_nickname", hosts[i].GetServerNickname());
		}
		hosts[i].SaveToSettings(&settings);
	};
	if(up)
	{
		for(int i = 0; i < count; i++)
			write(i);
		if(count < before.size())
			SettingsWrite::Set(settings, "registered_hosts/size", count);
		return;
	}
	for(int i = count - 1; i >= 0; i--)
	{
		write(i);
		if(i == before.size())
			SettingsWrite::Set(settings, "registered_hosts/size", count);
	}
}

static void WriteRows(QSettings &settings, const QList<RegisteredHost> &hosts)
{
	const QList<RegisteredHost> before = ReadRows(settings);
	const auto is_in = [](const QList<RegisteredHost> &rows, const RegisteredHost &host) {
		return std::ranges::any_of(rows, [&host](const RegisteredHost &row) { return row.GetServerMAC() == host.GetServerMAC(); });
	};
	// What goes is taken out before anything new comes in, as each moves the others another way
	QList<RegisteredHost> left;
	std::ranges::copy_if(hosts, std::back_inserter(left), [&](const RegisteredHost &host) { return is_in(before, host); });
	auto next = left.cbegin();
	for(const RegisteredHost &row : before)
		if(next != left.cend() && next->GetServerMAC() == row.GetServerMAC())
			next++;
	if(next == left.cend())
		MoveRows(settings, before, left);
	else
	{
		// Rows in another order, as after an edit by hand, get a whole copy of each behind them first
		MoveRows(settings, before, before + left);
		MoveRows(settings, before + left, left);
	}
	if(left.size() < hosts.size())
		MoveRows(settings, left, hosts);
	for(const QString &name : GroupsOf(settings, "registered_hosts"))
		if(name.toInt() > hosts.size())
			SettingsWrite::Remove(settings, "registered_hosts/" + name);
}

// What a released version registered or deleted is only in the rows, and goes beside them before they stop counting
static void TakeOverRows(QSettings &settings, const QList<RegisteredHost> &hosts)
{
	const QList<RegisteredHost> rows = ReadRows(settings);
	const auto same = [](const RegisteredHost &a, const RegisteredHost &b) {
		return a.GetServerMAC() == b.GetServerMAC() && a.GetRPKey() == b.GetRPKey() && a.GetRPRegistKey() == b.GetRPRegistKey();
	};
	QMap<QString, RegisteredHost> beside;
	const QMap<QString, QString> saved = ReadPairings(settings);
	for(auto pairing = saved.cbegin(); pairing != saved.cend(); pairing++)
		if(const auto host = ReadPairing(pairing.value()))
			beside.insert(pairing.key(), *host);
	for(const QString &name : beside.keys())
	{
		const HostMAC mac = beside[name].GetServerMAC();
		if(std::ranges::none_of(rows, [&mac](const RegisteredHost &row) { return row.GetServerMAC() == mac; })
			&& std::ranges::none_of(hosts, [&mac](const RegisteredHost &host) { return host.GetServerMAC() == mac; }))
			SettingsWrite::Remove(settings, pairings_group + '/' + name);
	}
	for(const RegisteredHost &host : hosts)
		if(std::ranges::any_of(rows, [&](const RegisteredHost &row) { return same(row, host); })
			&& std::ranges::none_of(beside, [&](const RegisteredHost &known) { return same(known, host); }))
			SettingsWrite::Set(settings, pairings_group + '/' + PairingName(host), PairingText(host));
}

static bool HasRows(QSettings &settings, const QList<RegisteredHost> &hosts)
{
	const QList<RegisteredHost> rows = ReadRows(settings);
	return std::equal(rows.begin(), rows.end(), hosts.begin(), hosts.end(), IsSaved)
		&& std::ranges::none_of(GroupsOf(settings, "registered_hosts"), [&](const QString &name) { return name.toInt() > rows.size(); });
}

bool SavedPairings::SayWhose(QSettings &settings)
{
	settings.beginGroup(pairings_group);
	const bool any = !settings.childKeys().isEmpty();
	settings.endGroup();
	return any;
}

void SavedPairings::Load(QSettings &settings, quint64 in_use, quint64 used_before)
{
	registered.clear();
	others.clear();
	const QList<RegisteredHost> rows = ReadRows(settings);
	QList<RegisteredHost> known;
	// Without the mark they were only about to be written, or no longer wanted
	// Released versions take the number of rows away while they write them, and leave a zero when there are none
	const bool counts = settings.contains(writing_key), unfinished = settings.value(writing_key).toBool() || !settings.contains("registered_hosts/size");
	if(counts)
		for(const QString &text : ReadPairings(settings))
			if(const auto host = ReadPairing(text))
				known.append(*host);
	if(!counts || (unfinished && known.isEmpty()))
	{
		for(const RegisteredHost &row : rows)
			registered[row.GetServerMAC()] = row;
		return;
	}
	if(unfinished)
	{
		for(const RegisteredHost &host : std::as_const(known))
		{
			if(registered.contains(host.GetServerMAC()))
				others.append(host);
			else
				registered[host.GetServerMAC()] = host;
		}
		if(in_use)
			Use(in_use);
		return;
	}

	// Released versions write rows by their place and leave what they don't know as it was there, so only the key
	// says whose pairing it is
	const auto take = [&known](const HostMAC &mac, const std::function<bool(const RegisteredHost &)> &wanted) -> std::optional<RegisteredHost> {
		const auto found = std::find_if(known.begin(), known.end(), [&](const RegisteredHost &host) { return host.GetServerMAC() == mac && wanted(host); });
		if(found == known.end())
			return std::nullopt;
		const RegisteredHost host = *found;
		known.erase(found);
		return host;
	};
	for(const RegisteredHost &row : rows)
	{
		const HostMAC mac = row.GetServerMAC();
		if(auto own = take(mac, [&row](const RegisteredHost &host) { return host.GetRPKey() == row.GetRPKey() && host.GetRPRegistKey() == row.GetRPRegistKey(); }))
		{
			RegisteredHost host(row.GetTarget(), mac, row.GetServerNickname(), own->GetRPRegistKey(), own->GetRPKey(), own->GetRPKeyType(),
				own->GetAccountId(), own->GetDeviceUid(), own->GetLastAddress());
			host.KeepAppFields(row);
			registered[mac] = host;
		}
		else
		{
			// Registered by a version that doesn't say for whom: it was the account it had
			take(mac, [used_before](const RegisteredHost &host) { return IsOf(host, used_before, used_before); });
			RegisteredHost host(row.GetTarget(), mac, row.GetServerNickname(), row.GetRPRegistKey(), row.GetRPKey(), row.GetRPKeyType(),
				used_before, QString(), QString());
			host.KeepAppFields(row);
			registered[mac] = host;
		}
	}
	for(const RegisteredHost &host : std::as_const(known))
	{
		const auto console = registered.constFind(host.GetServerMAC());
		if(console != registered.constEnd())
			others.append(With(host, *console, host.GetAccountId()));
		// Otherwise it was deleted
	}
	if(in_use)
		Use(in_use);
}

void SavedPairings::Save(QSettings &settings, bool several, quint64 in_file) const
{
	if(in_file)
	{
		// The rows are those of the account that the file has in use
		SavedPairings wanted = *this;
		wanted.Use(in_file);
		wanted.Save(settings, several, 0);
		return;
	}
	const QList<RegisteredHost> own = registered.values();
	const QMap<QString, QString> before = ReadPairings(settings);
	const bool had = settings.contains(writing_key);
	const quint64 file_account = SavedAccounts::IdOf(settings.value("settings/psn_account_id").toString());
	// Also while some are of somebody who isn't in use, as a released version leaves the account of a row as it was
	const bool apart = several || !others.isEmpty() || ((had || file_account) && std::ranges::any_of(own, [&](const RegisteredHost &host) {
		return host.GetAccountId() && host.GetAccountId() != file_account; }));
	SavedPairings said = *this;
	if(apart)
		said.Claim(file_account);
	const QList<RegisteredHost> rows = said.registered.values();
	QMap<QString, QString> wanted;
	if(apart)
		for(const RegisteredHost &host : said.All())
			wanted.insert(PairingName(host), PairingText(host));
	const bool finished = !settings.value(writing_key).toBool();
	if(HasRows(settings, rows) && finished && had == apart && before == wanted)
		return;

	// The pairings beside the rows count from the mark on, so they are whole before it is set for the first time
	if(had && !before.isEmpty())
	{
		if(finished)
			TakeOverRows(settings, said.All());
		SettingsWrite::Set(settings, writing_key, true);
	}
	if(apart)
	{
		for(auto pairing = wanted.cbegin(); pairing != wanted.cend(); pairing++)
			if(before.value(pairing.key()) != pairing.value())
				SettingsWrite::Set(settings, pairings_group + '/' + pairing.key(), pairing.value());
		for(auto pairing = before.cbegin(); pairing != before.cend(); pairing++)
			if(!wanted.contains(pairing.key()))
				SettingsWrite::Remove(settings, pairings_group + '/' + pairing.key());
		SettingsWrite::Set(settings, writing_key, true);
	}
	WriteRows(settings, rows);
	if(apart)
	{
		SettingsWrite::Set(settings, writing_key, false);
		return;
	}
	// From here on the rows alone count
	if(had)
		SettingsWrite::Remove(settings, writing_key);
	for(const QString &name : before.keys())
		SettingsWrite::Remove(settings, pairings_group + '/' + name);
}

void SavedPairings::Add(const RegisteredHost &added, const SavedAccounts &accounts)
{
	const quint64 in_use = accounts.InUse();
	// Among several accounts each pairing has to say whose it is
	const RegisteredHost host = !added.GetAccountId() && accounts.HasOthers() ? With(added, added, in_use) : added;
	const HostMAC mac = host.GetServerMAC();
	const auto console = registered.constFind(mac);
	const bool known = console != registered.constEnd();
	const auto other = std::find_if(others.begin(), others.end(), [&](const RegisteredHost &one) {
		return one.GetServerMAC() == mac && IsOf(one, host.GetAccountId(), in_use);
	});
	if(!known || IsOf(*console, host.GetAccountId(), in_use))
		registered[mac] = host;
	else if(other != others.end())
		*other = host;
	else if(!accounts.HasOthers())
		registered[mac] = host;
	else if(IsOf(*console, in_use, in_use))
		others.append(host);
	else
	{
		others.append(*console);
		registered[mac] = host;
	}
	// What is new about the console is so for all its pairings
	RegisteredHost &front = registered[mac];
	front = With(front, host, front.GetAccountId());
	for(RegisteredHost &one : others)
		if(one.GetServerMAC() == mac)
			one = With(one, host, one.GetAccountId());
}

std::optional<RegisteredHost> SavedPairings::Find(const HostMAC &mac, quint64 account, quint64 in_use) const
{
	const auto console = registered.constFind(mac);
	if(console != registered.constEnd() && IsOf(*console, account, in_use))
		return *console;
	for(const RegisteredHost &other : others)
		if(other.GetServerMAC() == mac && other.GetAccountId() == account)
			return other;
	return std::nullopt;
}

void SavedPairings::Use(quint64 account)
{
	for(RegisteredHost &other : others)
	{
		if(other.GetAccountId() != account)
			continue;
		RegisteredHost &console = registered[other.GetServerMAC()];
		const RegisteredHost before = console;
		console = With(other, before, account);
		other = before;
	}
}

void SavedPairings::Claim(quint64 account)
{
	for(RegisteredHost &host : registered)
		if(account && !host.GetAccountId())
			host = With(host, host, account);
}

void SavedPairings::Remove(const HostMAC &mac)
{
	registered.remove(mac);
	others.removeIf([&mac](const RegisteredHost &host) { return host.GetServerMAC() == mac; });
}

void SavedPairings::RemovePairing(const HostMAC &mac, quint64 account, quint64 in_use)
{
	const auto console = registered.constFind(mac);
	if(console == registered.constEnd())
		return;
	if(!IsOf(*console, account, in_use))
	{
		others.removeIf([&](const RegisteredHost &host) { return host.GetServerMAC() == mac && host.GetAccountId() == account; });
		return;
	}
	const auto next = std::find_if(others.begin(), others.end(), [&mac](const RegisteredHost &host) { return host.GetServerMAC() == mac; });
	if(next == others.end())
	{
		registered.remove(mac);
		return;
	}
	registered[mac] = With(*next, *console, next->GetAccountId());
	others.erase(next);
}

QList<RegisteredHost> SavedPairings::All() const
{
	return registered.values() + others;
}
