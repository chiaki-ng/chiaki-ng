// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QStandardPaths>
#include <QThread>

#include <atomic>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

using namespace libchiaking;

namespace
{
	// Hosts registered before accounts were recorded, on a profile with no PSN account, need an
	// owner. Consoles only see an account id while pairing, so this one never leaves the device.
	constexpr quint64 unnamed_account = 0x4348494b49414b49;
	const char *const unnamed_user_name = "chiaki-ng";

	std::string RecordsDirectory(Settings *settings)
	{
		QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/core";
		if(!settings->GetCurrentProfile().isEmpty())
			directory += "-" + settings->GetCurrentProfile();
		QDir().mkpath(directory);
		return QDir::toNativeSeparators(directory).toStdString();
	}

	platform::HttpTransportSettings HttpSettings()
	{
		platform::HttpTransportSettings http;
		http.transport = platform::HttpTransport::multi;
		return http;
	}
}

// The core saves from its own threads, but Settings belongs to the main thread and drives the UI
class SettingsRecords final : public CoreRecords
{
	public:
		explicit SettingsRecords(Settings *settings) : settings(settings) {}

		QList<StoredConsole> LoadConsoles() override
		{
			QList<StoredConsole> consoles;
			const QList<ManualHost> manual_hosts = settings->GetManualHosts();
			for(const RegisteredHost &host : settings->GetRegisteredHosts())
			{
				StoredConsole console;
				const HostMAC &mac = host.GetServerMAC();
				console.mac = QByteArray(reinterpret_cast<const char *>(mac.GetMAC()), 6);
				console.target = static_cast<int>(host.GetTarget());
				console.nickname = host.GetServerNickname();
				console.regist_key = host.GetRPRegistKey();
				console.rp_key = host.GetRPKey();
				console.rp_key_type = host.GetRPKeyType();
				console.account = host.GetAccountId();
				console.device_uid = host.GetDeviceUid();
				console.address = host.GetLastAddress();
				for(const ManualHost &manual : manual_hosts)
				{
					if(manual.GetRegistered() && manual.GetMAC() == mac)
						console.address = manual.GetHost();
				}
				consoles.append(console);
			}
			return consoles;
		}

		void SaveConsole(const StoredConsole &console) override
		{
			OnSettingsThread([settings = settings, console] {
				const HostMAC mac(reinterpret_cast<const uint8_t *>(console.mac.constData()));
				// A sighting queued before the user deleted the host must not bring it back
				if(!console.new_pairing && !settings->GetRegisteredHostRegistered(mac))
					return;
				RegisteredHost host(static_cast<ChiakiTarget>(console.target), mac,
					console.nickname, console.regist_key, console.rp_key, console.rp_key_type,
					console.account, console.device_uid, console.address);
				if(settings->GetRegisteredHostRegistered(mac))
					host.KeepAppFields(settings->GetRegisteredHost(mac));
				settings->AddRegisteredHost(host);
			});
		}

		void RemoveConsole(const QByteArray &mac) override
		{
			OnSettingsThread([settings = settings, mac] {
				settings->RemoveRegisteredHost(HostMAC(reinterpret_cast<const uint8_t *>(mac.constData())));
			});
		}

		QList<StoredHomeUser> LoadHomeUsers() override
		{
			QMap<quint64, QString> users = settings->GetHomeUsers();
			users.insert(DefaultAccount(), users.value(DefaultAccount(), unnamed_user_name));
			for(const RegisteredHost &host : settings->GetRegisteredHosts())
			{
				if(host.GetAccountId() && !users.contains(host.GetAccountId()))
					users.insert(host.GetAccountId(), unnamed_user_name);
			}
			QList<StoredHomeUser> result;
			for(auto user = users.constBegin(); user != users.constEnd(); user++)
				result.append({user.key(), user.value()});
			return result;
		}

		void SaveHomeUser(const StoredHomeUser &user) override
		{
			OnSettingsThread([settings = settings, user] { settings->SetHomeUser(user.account, user.name); });
		}

		void RemoveHomeUser(quint64 account) override
		{
			OnSettingsThread([settings = settings, account] { settings->RemoveHomeUser(account); });
		}

		quint64 DefaultAccount() override
		{
			const auto account = AccountId::from_base64(settings->GetPsnAccountId().toStdString());
			return account && account->value() ? account->value() : PlaceholderAccount();
		}

		quint64 PlaceholderAccount() override { return unnamed_account; }

		// While a save is on its way, Settings is behind the core
		bool SavesPending() const { return pending_saves->load() > 0; }

	private:
		template <class Change>
		void OnSettingsThread(Change change)
		{
			if(QThread::currentThread() == settings->thread())
			{
				change();
				return;
			}
			pending_saves->fetch_add(1);
			// The change can outlive this object: closing the core leaves the old Settings to run it
			QMetaObject::invokeMethod(settings, [pending_saves = pending_saves, change = std::move(change)] {
				change();
				pending_saves->fetch_sub(1);
			}, Qt::QueuedConnection);
		}

		Settings *settings;
		std::shared_ptr<std::atomic<int>> pending_saves = std::make_shared<std::atomic<int>>(0);
};

CoreLibrary::CoreLibrary(Settings *settings, QObject *parent)
	: QObject(parent),
	settings(settings),
	records(std::make_unique<SettingsRecords>(settings)),
	console_store(*records),
	credential_store(*records),
	cached_records(RecordsDirectory(settings)),
	platform(HttpSettings())
{
	auto opened = ChiakiNg::open(platform.factory(),
		ChiakiNg::Stores{credential_store, console_store, datacenter_store, nullptr, cached_records});
	if(!opened)
	{
		qCCritical(chiakiGui) << "The core could not open: a platform provider is missing";
		return;
	}
	chiaki.emplace(std::move(opened.value()));

	const auto users = chiaki->users().welcome_back();
	if(!users)
		qCCritical(chiakiGui) << "The core could not read saved users";
	else if(users->rejected)
		qCWarning(chiakiGui) << "The core refused" << users->rejected << "saved users";

	const auto consoles = chiaki->consoles().remember_saved();
	if(!consoles)
		qCCritical(chiakiGui) << "The core could not read saved consoles";
	else if(consoles->rejected)
		qCWarning(chiakiGui) << "The core refused" << consoles->rejected << "saved consoles";

	connect(settings, &Settings::RegisteredHostsUpdated, this, &CoreLibrary::SyncWithSettings, Qt::QueuedConnection);
}

CoreLibrary::~CoreLibrary() = default;

HostMAC CoreLibrary::MacOf(const consoles::Console &console)
{
	// hardware_id() returns a copy, which has to outlive the bytes read from it
	const consoles::HardwareId id = console.hardware_id();
	return HostMAC(reinterpret_cast<const uint8_t *>(id.bytes().data()));
}

std::shared_ptr<consoles::Console> CoreLibrary::FindConsole(const HostMAC &mac)
{
	if(!IsOpen())
		return nullptr;
	const auto id = consoles::HardwareId::from_bytes(std::span<const std::byte, consoles::HardwareId::size>(
		reinterpret_cast<const std::byte *>(mac.GetMAC()), consoles::HardwareId::size));
	return id ? chiaki->consoles().find(*id) : nullptr;
}

std::shared_ptr<users::PsUser> CoreLibrary::PlayerOf(const consoles::Console &console)
{
	if(!IsOpen())
		return nullptr;
	for(const AccountId account : console.paired_accounts())
	{
		if(auto user = chiaki->users().find(account))
			return user;
	}
	return nullptr;
}

void CoreLibrary::SyncWithSettings()
{
	// The save that is on its way will bring us back here once Settings has it
	if(!IsOpen() || records->SavesPending())
		return;
	for(const auto &console : chiaki->consoles().everything())
	{
		const HostMAC mac = MacOf(*console);
		if(console->is_saved() && !settings->GetRegisteredHostRegistered(mac) && !chiaki->consoles().forget(*console))
			qCWarning(chiakiGui) << "The core could not forget console" << mac.ToString();
	}
	if(!chiaki->consoles().remember_saved())
		qCCritical(chiakiGui) << "The core could not read saved consoles";
}
