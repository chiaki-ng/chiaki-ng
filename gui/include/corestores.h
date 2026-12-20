// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CORESTORES_H
#define CHIAKI_CORESTORES_H

#include <libchiaking/chiaki_ng.hpp>

#include <QDateTime>
#include <QByteArray>
#include <QList>
#include <QString>

#include <map>
#include <mutex>
#include <optional>
#include <vector>

// One pairing of a console with what is known of the console, so one that is paired for several
// accounts has several.
// account is zero on rows saved before the app recorded which account paired.
// ChiakiTarget's value for a firmware, which is what settings save
int CoreTargetOfFirmware(const libchiaking::consoles::Firmware &firmware);

struct StoredConsole
{
	QByteArray mac;
	int target = 0;
	QString nickname;
	QByteArray regist_key;
	QByteArray rp_key;
	quint32 rp_key_type = 0;
	quint64 account = 0;
	QString device_uid;
	QString address;
	// The user named the console, which outranks the name it gives itself
	bool renamed = false;
	// The core is saving a pairing, rather than new facts about a console already paired
	bool new_pairing = false;
};

// A PSN sign-in as the app keeps it: the Remote Play tokens from its own login
struct StoredSignIn
{
	quint64 account = 0;
	QString online_id;
	QString token;
	qint64 token_expires_ms = 0;
	QString refresh_token;
	QString device_id;
	// Access to PSN's own pages, which only a QR code sign-in brings
	QString app_token;
	qint64 app_token_expires_ms = 0;
	QString app_refresh_token;

	bool HasAppAccess() const
	{
		return !app_refresh_token.isEmpty() || (!app_token.isEmpty() && app_token_expires_ms > QDateTime::currentMSecsSinceEpoch());
	}

	bool operator==(const StoredSignIn &) const = default;
};

struct StoredHomeUser
{
	quint64 account = 0;
	QString name;
};

// What the core's stores need from wherever the app keeps its data. Saves can arrive on any thread.
class CoreRecords
{
	public:
		virtual ~CoreRecords() = default;

		virtual QList<StoredConsole> LoadConsoles() = 0;
		virtual void SaveConsole(const StoredConsole &console) = 0;
		// The console goes with its last pairing
		virtual void RemovePairing(const QByteArray &mac, quint64 account) = 0;
		virtual void RemoveConsole(const QByteArray &mac) = 0;

		virtual QList<StoredSignIn> LoadSignIns() = 0;
		virtual void SaveSignIn(const StoredSignIn &sign_in) = 0;

		virtual QList<StoredHomeUser> LoadHomeUsers() = 0;
		virtual void SaveHomeUser(const StoredHomeUser &user) = 0;
		virtual void RemoveHomeUser(quint64 account) = 0;

		// The account a console with no recorded account belongs to; never zero
		virtual quint64 DefaultAccount() = 0;
		// The stand-in DefaultAccount gives when the profile has no PSN account. It isn't anyone's
		// account, so it stays out of saved rows and they follow the profile once it has one.
		virtual quint64 PlaceholderAccount() = 0;
};

class CoreConsoleStore final : public libchiaking::consoles::ConsoleStore
{
	public:
		explicit CoreConsoleStore(CoreRecords &records) : records(records) {}

		[[nodiscard]] auto load_saved_consoles() -> libchiaking::Expected<Saved, Error> override;
		[[nodiscard]] auto save(const libchiaking::consoles::SavedConsole &console) -> libchiaking::Expected<void, Error> override;
		[[nodiscard]] auto save(const libchiaking::consoles::SavedPairing &pairing) -> libchiaking::Expected<void, Error> override;
		[[nodiscard]] auto remove_pairing(libchiaking::AccountId account, libchiaking::consoles::HardwareId console) -> libchiaking::Expected<void, Error> override;
		[[nodiscard]] auto remove_console(libchiaking::consoles::HardwareId console) -> libchiaking::Expected<void, Error> override;

	private:
		// The core saves a console and its pairings separately, while the app keeps them together.
		// Both halves wait here until the other is there.
		struct Row
		{
			std::optional<libchiaking::consoles::SavedConsole> console;
			std::map<quint64, libchiaking::consoles::SavedPairing> pairings;
		};

		void Write(const libchiaking::consoles::SavedConsole &console, const libchiaking::consoles::SavedPairing &pairing, bool new_pairing);
		quint64 StoredAccount(libchiaking::AccountId account);

		CoreRecords &records;
		std::mutex mutex;
		std::map<libchiaking::consoles::HardwareId, Row> rows;
};

class CoreCredentialStore final : public libchiaking::users::CredentialStore
{
	public:
		explicit CoreCredentialStore(CoreRecords &records) : records(records) {}

		[[nodiscard]] auto load_saved_users() -> libchiaking::Expected<std::vector<libchiaking::users::SavedSignIn>, Error> override;
		[[nodiscard]] auto load_home_users() -> libchiaking::Expected<std::vector<libchiaking::users::SavedHomeUser>, Error> override;
		[[nodiscard]] auto save(const libchiaking::users::SavedSignIn &user) -> libchiaking::Expected<void, Error> override;
		[[nodiscard]] auto save(const libchiaking::users::SavedHomeUser &user) -> libchiaking::Expected<void, Error> override;
		[[nodiscard]] auto remove(libchiaking::AccountId account) -> libchiaking::Expected<void, Error> override;

	private:
		CoreRecords &records;
};

// This app has no cloud streaming, so there is never a datacenter to remember
class CoreDatacenterStore final : public libchiaking::play::DatacenterStore
{
	public:
		[[nodiscard]] auto load(libchiaking::catalog::ServiceGeneration service) -> libchiaking::Expected<std::vector<libchiaking::play::DatacenterMeasurement>, Error> override;
		[[nodiscard]] auto save(libchiaking::catalog::ServiceGeneration service, std::span<const libchiaking::play::DatacenterMeasurement> measurements) -> libchiaking::Expected<void, Error> override;
};

#endif // CHIAKI_CORESTORES_H
