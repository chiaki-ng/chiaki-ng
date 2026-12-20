// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corestores.h"

#include <algorithm>
#include <chrono>
#include <span>
#include <utility>

using namespace libchiaking;
using consoles::ConsoleName;
using consoles::Firmware;
using consoles::Generation;
using consoles::HardwareId;
using consoles::SavedConsole;
using consoles::SavedPairing;

namespace
{
	// The values ChiakiTarget saved in settings; they can never change
	constexpr int target_ps4_8 = 800;
	constexpr int target_ps4_9 = 900;
	constexpr int target_ps4_10 = 1000;
	constexpr int target_ps5_unknown = 1000000;
	constexpr int target_ps5_1 = 1000100;

	Firmware FirmwareOfTarget(int target)
	{
		switch(target)
		{
			case target_ps4_8:
				return Firmware{Firmware::Family::ps4_8};
			case target_ps4_9:
				return Firmware{Firmware::Family::ps4_9};
			case target_ps4_10:
				return Firmware{Firmware::Family::ps4_10};
			case target_ps5_unknown:
			case target_ps5_1:
				return Firmware{Firmware::Family::ps5_1};
			default:
				return Firmware::newest(target >= target_ps5_unknown ? Generation::ps5 : Generation::ps4);
		}
	}

	QByteArray BytesOf(std::span<const std::byte> bytes)
	{
		return QByteArray(reinterpret_cast<const char *>(bytes.data()), static_cast<qsizetype>(bytes.size()));
	}

	template <std::size_t size>
	std::optional<std::span<const std::byte, size>> FixedSpanOf(const QByteArray &bytes)
	{
		if(static_cast<std::size_t>(bytes.size()) != size)
			return std::nullopt;
		return std::span<const std::byte, size>(reinterpret_cast<const std::byte *>(bytes.constData()), size);
	}

	struct ConsoleRow
	{
		SavedConsole console;
		SavedPairing pairing;
	};

	std::optional<ConsoleRow> RowOf(const StoredConsole &stored, quint64 default_account)
	{
		const auto mac = FixedSpanOf<HardwareId::size>(stored.mac);
		const auto regist_key = FixedSpanOf<consoles::PairingKeys::registration_key_size>(stored.regist_key);
		const auto rp_key = FixedSpanOf<consoles::PairingKeys::remote_play_key_size>(stored.rp_key);
		if(!mac || !regist_key || !rp_key)
			return std::nullopt;
		const auto id = HardwareId::from_bytes(*mac);
		auto keys = consoles::PairingKeys::create(*regist_key, *rp_key, stored.rp_key_type);
		if(!id || !keys)
			return std::nullopt;

		const Firmware firmware = FirmwareOfTarget(stored.target);
		auto name = ConsoleName::create(stored.nickname.toStdString(),
			stored.renamed ? ConsoleName::Source::renamed : ConsoleName::Source::pairing);
		SavedConsole console{*id, firmware, name ? std::move(*name) : ConsoleName::of(firmware.generation())};
		if(!stored.address.isEmpty())
		{
			auto address = consoles::Host::create(stored.address.toStdString(), firmware.generation());
			if(address)
				console.last_address = std::move(address.value());
		}

		SavedPairing pairing{AccountId{stored.account ? stored.account : default_account}, *id, std::move(*keys)};
		if(!stored.device_uid.isEmpty())
			pairing.device_uid = consoles::DeviceUid::parse(stored.device_uid.toStdString());
		return ConsoleRow{std::move(console), std::move(pairing)};
	}

	StoredConsole StoredOf(const SavedConsole &console, const SavedPairing &pairing)
	{
		StoredConsole stored;
		stored.mac = BytesOf(console.hardware_id.bytes());
		stored.target = CoreTargetOfFirmware(console.firmware);
		stored.nickname = QString::fromStdString(console.name.text());
		stored.renamed = console.name.source() == ConsoleName::Source::renamed;
		stored.regist_key = BytesOf(pairing.keys.registration_key());
		stored.rp_key = BytesOf(pairing.keys.remote_play_key());
		stored.rp_key_type = pairing.keys.key_type();
		stored.account = pairing.account.value();
		if(pairing.device_uid)
			stored.device_uid = QString::fromStdString(pairing.device_uid->text());
		if(console.last_address)
			stored.address = QString::fromStdString(console.last_address->text());
		return stored;
	}
}

int CoreTargetOfFirmware(const Firmware &firmware)
{
	switch(firmware.family())
	{
		case Firmware::Family::ps4_8:
			return target_ps4_8;
		case Firmware::Family::ps4_9:
			return target_ps4_9;
		case Firmware::Family::ps4_10:
			return target_ps4_10;
		case Firmware::Family::ps5_1:
			return target_ps5_1;
	}
	return target_ps5_1;
}

auto CoreConsoleStore::load_saved_consoles() -> Expected<Saved, Error>
{
	Saved saved;
	const quint64 default_account = records.DefaultAccount();
	const std::lock_guard lock(mutex);
	rows.clear();
	for(const StoredConsole &stored : records.LoadConsoles())
	{
		auto row = RowOf(stored, default_account);
		if(!row)
			continue;
		Row &known = rows[row->console.hardware_id];
		// The core refuses a console or a pairing that it is given twice
		if(!known.console)
		{
			known.console = row->console;
			saved.consoles.push_back(std::move(row->console));
		}
		if(known.pairings.try_emplace(row->pairing.account.value(), row->pairing.clone()).second)
			saved.pairings.push_back(std::move(row->pairing));
	}
	return saved;
}

quint64 CoreConsoleStore::StoredAccount(AccountId account)
{
	return account.value() == records.PlaceholderAccount() ? 0 : account.value();
}

void CoreConsoleStore::Write(const SavedConsole &console, const SavedPairing &pairing, bool new_pairing)
{
	StoredConsole stored = StoredOf(console, pairing);
	stored.new_pairing = new_pairing;
	stored.account = StoredAccount(pairing.account);
	records.SaveConsole(stored);
}

auto CoreConsoleStore::save(const SavedConsole &console) -> Expected<void, Error>
{
	const std::lock_guard lock(mutex);
	Row &row = rows[console.hardware_id];
	row.console = console;
	for(const auto &[account, pairing] : row.pairings)
		Write(console, pairing, false);
	return {};
}

auto CoreConsoleStore::save(const SavedPairing &pairing) -> Expected<void, Error>
{
	const std::lock_guard lock(mutex);
	Row &row = rows[pairing.console];
	row.pairings.insert_or_assign(pairing.account.value(), pairing.clone());
	if(row.console)
		Write(*row.console, pairing, true);
	return {};
}

auto CoreConsoleStore::remove_pairing(AccountId account, HardwareId console) -> Expected<void, Error>
{
	const std::lock_guard lock(mutex);
	const auto row = rows.find(console);
	if(row == rows.end() || !row->second.pairings.erase(account.value()))
		return {};
	records.RemovePairing(BytesOf(console.bytes()), StoredAccount(account));
	return {};
}

auto CoreConsoleStore::remove_console(HardwareId console) -> Expected<void, Error>
{
	const std::lock_guard lock(mutex);
	rows.erase(console);
	records.RemoveConsole(BytesOf(console.bytes()));
	return {};
}

// The core requires an NPSSO, which opens the whole account, so Settings does not keep it. The core
// renews app access with the app refresh token once PSN refuses this one. Without that token nothing
// may ask for app access: the refusal would expire the account, and with it internet play.
static constexpr std::string_view no_npsso = "chiaki-ng-remote-play-sign-in";

static users::SavedSignIn SavedOf(const StoredSignIn &stored)
{
	users::SavedSignIn saved{AccountId{stored.account}, stored.online_id.toStdString(), users::Npsso{no_npsso}};
	if(!stored.token.isEmpty())
		saved.remote_play.emplace(users::BearerToken{stored.token.toStdString()},
			users::SavedSignIn::Time{std::chrono::milliseconds{stored.token_expires_ms}});
	if(!stored.refresh_token.isEmpty())
		saved.remote_play_refresh.emplace(users::RemotePlayRefreshToken{stored.refresh_token.toStdString()});
	if(!stored.app_token.isEmpty())
		saved.store.emplace(users::AppToken{stored.app_token.toStdString()},
			users::SavedSignIn::Time{std::chrono::milliseconds{stored.app_token_expires_ms}});
	if(!stored.app_refresh_token.isEmpty())
		saved.store_refresh.emplace(users::AppRefreshToken{stored.app_refresh_token.toStdString()});
	if(!stored.device_id.isEmpty())
	{
		if(auto device = users::DeviceId::parse(stored.device_id.toStdString()))
			saved.device.emplace(std::move(*device));
	}
	return saved;
}

auto CoreCredentialStore::load_saved_users() -> Expected<std::vector<users::SavedSignIn>, Error>
{
	std::vector<users::SavedSignIn> users;
	for(const StoredSignIn &stored : records.LoadSignIns())
		users.push_back(SavedOf(stored));
	return users;
}

auto CoreCredentialStore::load_home_users() -> Expected<std::vector<users::SavedHomeUser>, Error>
{
	std::vector<users::SavedHomeUser> users;
	for(const StoredHomeUser &user : records.LoadHomeUsers())
		users.push_back({AccountId{user.account}, user.name.toStdString()});
	return users;
}

auto CoreCredentialStore::save(const users::SavedSignIn &user) -> Expected<void, Error>
{
	StoredSignIn stored;
	stored.account = user.account.value();
	stored.online_id = QString::fromStdString(user.online_id);
	if(user.remote_play)
	{
		stored.token = QString::fromUtf8(user.remote_play->token.view());
		stored.token_expires_ms = std::chrono::duration_cast<std::chrono::milliseconds>(user.remote_play->expires_at.time_since_epoch()).count();
	}
	if(user.remote_play_refresh)
		stored.refresh_token = QString::fromUtf8(user.remote_play_refresh->token.view());
	if(user.store)
	{
		stored.app_token = QString::fromUtf8(user.store->token.view());
		stored.app_token_expires_ms = std::chrono::duration_cast<std::chrono::milliseconds>(user.store->expires_at.time_since_epoch()).count();
	}
	if(user.store_refresh)
		stored.app_refresh_token = QString::fromUtf8(user.store_refresh->token.view());
	if(user.device)
		stored.device_id = QString::fromUtf8(user.device->view());
	records.SaveSignIn(stored);
	return {};
}

auto CoreCredentialStore::save(const users::SavedHomeUser &user) -> Expected<void, Error>
{
	records.SaveHomeUser({user.account.value(), QString::fromStdString(user.name)});
	return {};
}

auto CoreCredentialStore::remove(AccountId account) -> Expected<void, Error>
{
	records.RemoveHomeUser(account.value());
	return {};
}

auto CoreDatacenterStore::load(catalog::ServiceGeneration) -> Expected<std::vector<play::DatacenterMeasurement>, Error>
{
	return std::vector<play::DatacenterMeasurement>{};
}

auto CoreDatacenterStore::save(catalog::ServiceGeneration, std::span<const play::DatacenterMeasurement>) -> Expected<void, Error>
{
	return {};
}
