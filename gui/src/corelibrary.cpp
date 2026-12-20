// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
#include "settings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <mutex>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

using namespace libchiaking;

#define LOG_DRAIN_MS 250
#define SIGN_IN_RELOAD_RETRY_MS 1000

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
			{
				const std::lock_guard lock(unsaved_consoles_mutex);
				consoles = unsaved_consoles;
			}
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
				console.renamed = settings->GetConsoleRenamed(mac);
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
			if(IsUnsavedConsole(console.mac))
				return;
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
				settings->SetConsoleRenamed(mac, console.renamed);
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

		std::optional<StoredSignIn> LoadSignIn() override
		{
			const QString refresh_token = settings->GetPsnRefreshToken();
			const auto account = AccountId::from_base64(settings->GetPsnAccountId().toStdString());
			if(refresh_token.isEmpty() || !account || !account->value())
				return std::nullopt;
			StoredSignIn sign_in;
			sign_in.account = account->value();
			sign_in.online_id = settings->GetPsnOnlineId();
			if(sign_in.online_id.isEmpty())
				sign_in.online_id = unnamed_user_name;
			sign_in.token = settings->GetPsnAuthToken();
			const QDateTime expiry = QDateTime::fromString(settings->GetPsnAuthTokenExpiry(), settings->GetTimeFormat());
			sign_in.token_expires_ms = expiry.isValid() ? expiry.toMSecsSinceEpoch() : 0;
			sign_in.refresh_token = refresh_token;
			sign_in.device_id = settings->GetPsnDeviceId();
			if(settings->GetPsnAppAccount() == sign_in.account)
			{
				sign_in.app_token = settings->GetPsnAppToken();
				sign_in.app_token_expires_ms = settings->GetPsnAppTokenExpiry();
				sign_in.app_refresh_token = settings->GetPsnAppRefreshToken();
			}
			return sign_in;
		}

		void SaveSignIn(const StoredSignIn &sign_in) override
		{
			{
				// Settings keeps whole seconds, and this has to match what it reads back
				StoredSignIn known = sign_in;
				known.token_expires_ms -= known.token_expires_ms % 1000;
				const std::lock_guard lock(known_sign_in_mutex);
				known_sign_in = known;
			}
			OnSettingsThread([settings = settings, signed_out = signed_out, sign_in] {
				// A renewal that was on its way while the user signed out
				if(signed_out->load())
					return;
				const QString expiry = QDateTime::fromMSecsSinceEpoch(sign_in.token_expires_ms).toString(settings->GetTimeFormat());
				settings->SetPsnDeviceId(sign_in.device_id);
				settings->SetPsnAppAccess(sign_in.account, sign_in.app_token, sign_in.app_token_expires_ms, sign_in.app_refresh_token);
				settings->SetPsnAuthToken(sign_in.token);
				settings->SetPsnRefreshToken(sign_in.refresh_token);
				settings->SetPsnAuthTokenExpiry(expiry);
				// The first sign-in. With another account these belong to whoever signs in, who says so afterwards
				if(settings->GetPsnAccountId().isEmpty())
				{
					settings->SetPsnOnlineId(sign_in.online_id);
					settings->SetPsnAccountId(QByteArray(reinterpret_cast<const char *>(AccountId{sign_in.account}.bytes().data()), sizeof(quint64)).toBase64());
				}
			});
		}

		// After signing out nothing the core still saves counts, until somebody signs in
		void SetSignedOut(bool signed_out) { this->signed_out->store(signed_out); }

		// What the core last had of the sign-in, to tell its own saves from a new login
		std::optional<StoredSignIn> KnownSignIn()
		{
			const std::lock_guard lock(known_sign_in_mutex);
			return known_sign_in;
		}

		void NoteSignIn(std::optional<StoredSignIn> sign_in)
		{
			const std::lock_guard lock(known_sign_in_mutex);
			known_sign_in = std::move(sign_in);
		}

		// Keeps a console for as long as the app runs without saving it
		void AddUnsavedConsole(const StoredConsole &console)
		{
			const std::lock_guard lock(unsaved_consoles_mutex);
			unsaved_consoles.append(console);
		}

		bool IsUnsavedConsole(const QByteArray &mac)
		{
			const std::lock_guard lock(unsaved_consoles_mutex);
			return std::ranges::any_of(unsaved_consoles, [&](const StoredConsole &console) { return console.mac == mac; });
		}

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
		std::mutex unsaved_consoles_mutex;
		QList<StoredConsole> unsaved_consoles;
		std::mutex known_sign_in_mutex;
		std::optional<StoredSignIn> known_sign_in;
		std::shared_ptr<std::atomic<bool>> signed_out = std::make_shared<std::atomic<bool>>(false);
		std::shared_ptr<std::atomic<int>> pending_saves = std::make_shared<std::atomic<int>>(0);
};

CoreLibrary::CoreLibrary(Settings *settings, QObject *parent, const QString &records_directory)
	: QObject(parent),
	settings(settings),
	records(std::make_unique<SettingsRecords>(settings)),
	console_store(*records),
	credential_store(*records),
	cached_records(records_directory.isEmpty() ? RecordsDirectory(settings) : records_directory.toStdString()),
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

	records->NoteSignIn(records->LoadSignIn());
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
	connect(settings, &Settings::PsnSignInUpdated, this, &CoreLibrary::ReloadSignIn, Qt::QueuedConnection);

	auto *log_timer = new QTimer(this);
	connect(log_timer, &QTimer::timeout, this, &CoreLibrary::DrainLog);
	log_timer->start(LOG_DRAIN_MS);
}

CoreLibrary::~CoreLibrary() = default;

void CoreLibrary::SetSessionLog(ChiakiLog *log)
{
	DrainLog();
	session_log = log;
}

void CoreLibrary::DrainLog()
{
	while(const auto record = platform.log().read())
	{
		ChiakiLogLevel level = CHIAKI_LOG_INFO;
		switch(record->severity())
		{
			case platform::LogSeverity::error:
				level = CHIAKI_LOG_ERROR;
				break;
			case platform::LogSeverity::warning:
				level = CHIAKI_LOG_WARNING;
				break;
			case platform::LogSeverity::info:
				level = CHIAKI_LOG_INFO;
				break;
			case platform::LogSeverity::verbose:
				level = CHIAKI_LOG_VERBOSE;
				break;
			case platform::LogSeverity::debug:
				level = CHIAKI_LOG_DEBUG;
				break;
		}
		if(session_log)
			chiaki_log(session_log, level, "%s", record->c_str());
		else if(level == CHIAKI_LOG_ERROR || level == CHIAKI_LOG_WARNING)
			qCWarning(chiakiGui) << record->c_str();
	}
}

std::shared_ptr<consoles::Console> CoreLibrary::FindConsoleByKey(const QByteArray &regist_key)
{
	for(const RegisteredHost &registered : settings->GetRegisteredHosts())
	{
		if(registered.GetRPRegistKey() == regist_key)
			return FindConsole(registered.GetServerMAC());
	}
	return nullptr;
}

static QString WakeRefusalString(consoles::WakeRefusal refusal)
{
	switch(refusal)
	{
		case consoles::WakeRefusal::not_paired:
			return QCoreApplication::translate("Wake", "The console is not paired with this account");
		case consoles::WakeRefusal::no_address:
			return QCoreApplication::translate("Wake", "The console's address is not known");
		case consoles::WakeRefusal::network:
			return QCoreApplication::translate("Wake", "The network refused the packet");
		case consoles::WakeRefusal::not_found:
			return QCoreApplication::translate("Wake", "The console could not be found");
		case consoles::WakeRefusal::still_in_rest_mode:
			return QCoreApplication::translate("Wake", "The console stayed in rest mode");
		case consoles::WakeRefusal::cancelled:
			return QCoreApplication::translate("Wake", "Cancelled");
		case consoles::WakeRefusal::forgotten:
			return QCoreApplication::translate("Wake", "The console has been deleted");
	}
	return QCoreApplication::translate("Wake", "Unknown error");
}

QString CoreLibrary::Wake(consoles::Console &console, const QString &host)
{
	const auto user = PlayerOf(console);
	if(!user)
		return QCoreApplication::translate("Wake", "The console is not registered");
	auto address = consoles::Host::create(host.toStdString(), console.generation());
	if(!address)
		return QCoreApplication::translate("Wake", "Invalid address");
	if(console.last_address() != address.value() && !console.moved_to(std::move(address.value())))
		return QCoreApplication::translate("Wake", "Could not save the console's address");
	const auto woken = console.wake(*user);
	return woken ? QString() : QCoreApplication::translate("Wake", "Failed to send Packet: %1").arg(WakeRefusalString(woken.error()));
}

std::shared_ptr<consoles::Console> CoreLibrary::ConsoleWithKeys(const QByteArray &regist_key, const QByteArray &morning,
		ChiakiTarget target, const QString &nickname, const QString &host)
{
	if(!IsOpen())
		return nullptr;
	if(auto console = FindConsoleByKey(regist_key))
		return console;

	StoredConsole console;
	// A MAC address for the core to know it by, which is all it is: the console is reached by address
	console.mac = QCryptographicHash::hash(regist_key, QCryptographicHash::Sha256).first(6);
	console.target = static_cast<int>(target);
	console.nickname = nickname;
	console.regist_key = regist_key;
	console.rp_key = morning;
	console.address = host;
	if(!records->IsUnsavedConsole(console.mac))
		records->AddUnsavedConsole(console);
	if(!chiaki->consoles().remember_saved())
		qCCritical(chiakiGui) << "The core could not read saved consoles";
	return FindConsole(HostMAC(reinterpret_cast<const uint8_t *>(console.mac.constData())));
}

std::shared_ptr<users::PsUser> CoreLibrary::PsnAppUser()
{
	const auto sign_in = records->LoadSignIn();
	return sign_in && sign_in->HasAppAccess() ? PsnUser() : nullptr;
}

std::shared_ptr<users::PsUser> CoreLibrary::PsnUser()
{
	if(!IsOpen())
		return nullptr;
	for(auto &user : chiaki->users().everyone())
	{
		if(user->has_psn_account())
			return user;
	}
	return nullptr;
}

void CoreLibrary::SignInStarts()
{
	records->SetSignedOut(false);
}

void CoreLibrary::SignOut()
{
	records->SetSignedOut(true);
	settings->SetPsnRefreshToken(QString());
	settings->SetPsnAuthToken(QString());
	settings->SetPsnAuthTokenExpiry(QString());
	settings->SetPsnAccountId(QString());
	settings->SetPsnOnlineId(QString());
	settings->ClearPsnAppAccess();
	ReloadSignIn();
}

void CoreLibrary::ReloadSignIn()
{
	if(!IsOpen())
		return;
	// A running session is playing as this user, and a save on its way hasn't reached Settings, so
	// come back once they are done
	if(records->SavesPending() || chiaki->play().live())
	{
		if(!sign_in_reload_waiting)
		{
			sign_in_reload_waiting = true;
			QTimer::singleShot(SIGN_IN_RELOAD_RETRY_MS, this, [this] {
				sign_in_reload_waiting = false;
				ReloadSignIn();
			});
		}
		return;
	}
	// Refused app access expires the whole account for the core, and playing over the internet with it.
	// Remote Play has its own tokens, so carry on with those until the next QR code sign-in.
	if(const auto user = PsnUser(); user && user->is_expired() && settings->GetPsnAppAccount())
	{
		qCWarning(chiakiGui) << "PSN refused the saved app access, forgetting it";
		settings->ClearPsnAppAccess();
	}
	const auto signed_in = records->LoadSignIn();
	const auto known = records->KnownSignIn();
	if(signed_in == known)
		return;
	// Signing out only drops the core's user. The tokens are in Settings, for it to load again.
	for(const auto &sign_in : {known, signed_in})
	{
		if(sign_in && !chiaki->users().sign_out(AccountId{sign_in->account}))
			qCWarning(chiakiGui) << "The core could not sign out";
	}
	records->NoteSignIn(signed_in);
	// Signed in without the core, through the web page
	if(signed_in)
		records->SetSignedOut(false);
	if(!chiaki->users().welcome_back())
		qCCritical(chiakiGui) << "The core could not read saved users";
	// Hosts with no recorded account follow the profile's account
	if(!chiaki->consoles().remember_saved())
		qCCritical(chiakiGui) << "The core could not read saved consoles";
	emit SignInLoaded();
}

bool CoreLibrary::IsUnnamed(quint64 account, const QString &name)
{
	return account == unnamed_account || name == QLatin1String(unnamed_user_name);
}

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
		if(console->is_saved() && !settings->GetRegisteredHostRegistered(mac) && !records->IsUnsavedConsole(QByteArray(reinterpret_cast<const char *>(mac.GetMAC()), 6)) && !chiaki->consoles().forget(*console))
			qCWarning(chiakiGui) << "The core could not forget console" << mac.ToString();
	}
	if(!chiaki->consoles().remember_saved())
		qCCritical(chiakiGui) << "The core could not read saved consoles";
}
