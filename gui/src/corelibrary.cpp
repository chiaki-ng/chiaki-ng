// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "corelibrary.h"
#include "settings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>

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
			for(const RegisteredHost &host : settings->GetAllPairings())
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
				RegisteredHost host(static_cast<ChiakiTarget>(console.target), mac,
					console.nickname, console.regist_key, console.rp_key, console.rp_key_type,
					console.account, console.device_uid, console.address);
				if(!console.new_pairing)
				{
					if(settings->ChangePairing(host, [&host](RegisteredHost &saved) {
						host.KeepAppFields(saved);
						saved = host;
					}))
						settings->SetConsoleRenamed(mac, console.renamed);
					return;
				}
				// The login PIN is that of an account, so another one's isn't taken over while both are held
				if(const auto known = settings->GetPairing(mac, console.account))
					host.KeepAppFields(*known);
				else if(!settings->Accounts().HasOthers() && settings->GetRegisteredHostRegistered(mac))
					host.KeepAppFields(settings->GetRegisteredHost(mac));
				settings->SetConsoleRenamed(mac, console.renamed);
				settings->AddRegisteredHost(host);
			});
		}

		void RemovePairing(const QByteArray &mac, quint64 account) override
		{
			OnSettingsThread([settings = settings, mac, account] {
				settings->RemovePairing(HostMAC(reinterpret_cast<const uint8_t *>(mac.constData())), account);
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
			for(const RegisteredHost &host : settings->GetAllPairings())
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

		QList<StoredSignIn> LoadSignIns() override
		{
			QList<StoredSignIn> sign_ins;
			for(const SavedAccount &account : settings->Accounts().All())
				if(account.HasSignIn())
					sign_ins.append(StoredOf(account));
			return sign_ins;
		}

		void SaveSignIn(const StoredSignIn &sign_in) override
		{
			StoredSignIn base;
			// Without it there is nothing to keep, as when the account is signed out while the core saves
			if(sign_in.refresh_token.isEmpty())
				return;
			const bool signs_in = sign_in_here.has_value();
			const int run = sign_in_here.value_or(0);
			{
				const std::lock_guard lock(sign_ins_mutex);
				// Settings keeps whole seconds, and this has to match what it reads back
				StoredSignIn known = sign_in;
				known.token_expires_ms -= known.token_expires_ms % 1000;
				base = known_sign_ins.value(sign_in.account);
				known_sign_ins.insert(sign_in.account, known);
			}
			OnSettingsThread([settings = settings, sign_in_run = sign_in_run, base, sign_in, signs_in, run] {
				const auto merged = [&](const SavedAccount &current) {
					const SavedAccount before = current.HasSignIn() ? SavedOf(base, settings->GetExpiryFormat()) : SavedAccount();
					return MergedSignIn(before, SavedOf(sign_in, settings->GetExpiryFormat()), current);
				};
				bool saved = false;
				if(!signs_in)
					saved = settings->ChangeAccount(sign_in.account, [&](SavedAccount &held) {
						if(!held.HasSignIn())
							return false;
						held = merged(held);
						return true;
					});
				else if(run == sign_in_run->load())
				{
					settings->AddAccount(merged(settings->Accounts().Find(sign_in.account).value_or(SavedAccount{.id = sign_in.account})));
					saved = true;
				}
				// A renewal that was on its way while its account was signed out, or a sign-in that was cancelled
				if(!saved)
					// For the core to forget it as well
					emit settings->PsnSignInUpdated();
			});
		}

		void SignIn(const std::function<void()> &sign_in)
		{
			sign_in_here = sign_in_run->load();
			sign_in();
			sign_in_here.reset();
		}

		void CancelSignIn() { sign_in_run->fetch_add(1); }

		bool HasAppAccess(const SavedAccount &account) const { return StoredOf(account).HasAppAccess(); }

		// What the core last had of each sign-in, to tell its own saves from a new login
		QMap<quint64, StoredSignIn> KnownSignIns()
		{
			const std::lock_guard lock(sign_ins_mutex);
			return known_sign_ins;
		}

		void NoteSignIns(const QList<StoredSignIn> &sign_ins)
		{
			const std::lock_guard lock(sign_ins_mutex);
			known_sign_ins.clear();
			for(const StoredSignIn &sign_in : sign_ins)
				known_sign_ins.insert(sign_in.account, sign_in);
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
		StoredSignIn StoredOf(const SavedAccount &account) const
		{
			const QDateTime expiry = QDateTime::fromString(account.token_expiry, settings->GetExpiryFormat());
			return {account.id, account.name.isEmpty() ? unnamed_user_name : account.name, account.token, expiry.isValid() ? expiry.toMSecsSinceEpoch() : 0,
				account.refresh_token, account.device_id, account.app_token, account.app_token_expiry, account.app_refresh_token};
		}

		static SavedAccount SavedOf(const StoredSignIn &sign_in, const QString &time_format)
		{
			return {sign_in.account, sign_in.online_id == unnamed_user_name ? QString() : sign_in.online_id, sign_in.token,
				QDateTime::fromMSecsSinceEpoch(sign_in.token_expires_ms).toString(time_format), sign_in.refresh_token, sign_in.device_id,
				sign_in.app_token, sign_in.app_token_expires_ms, sign_in.app_refresh_token};
		}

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
		std::mutex sign_ins_mutex;
		QMap<quint64, StoredSignIn> known_sign_ins;
		// Which sign-in this thread is in the middle of. Threads are used again, so it ends with the sign-in.
		static inline thread_local std::optional<int> sign_in_here;
		std::shared_ptr<std::atomic<int>> sign_in_run = std::make_shared<std::atomic<int>>(0);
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

	account_in_use = settings->Accounts().InUse();
	consoles_follow = records->DefaultAccount();
	records->NoteSignIns(records->LoadSignIns());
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
	connect(settings, &Settings::AccountInUseChanged, this, [this] {
		account_in_use = this->settings->Accounts().InUse();
		TellOfUser();
	});

	told_account = account_in_use;
	told_user = PsnUser();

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
	for(const RegisteredHost &registered : settings->GetAllPairings())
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
	const auto account = settings->Accounts().Find(settings->Accounts().InUse());
	return account && account->HasSignIn() && records->HasAppAccess(*account) ? PsnUser() : nullptr;
}

std::shared_ptr<users::PsUser> CoreLibrary::PsnUser()
{
	return PsnUserOf(account_in_use);
}

std::shared_ptr<users::PsUser> CoreLibrary::PsnUserOf(quint64 account)
{
	if(!IsOpen() || !account)
		return nullptr;
	const auto user = chiaki->users().find(AccountId{account});
	return user && user->has_psn_account() ? user : nullptr;
}

void CoreLibrary::TellOfUser()
{
	const auto user = PsnUser();
	if(told_account == account_in_use && told_user.lock() == user)
		return;
	told_account = account_in_use;
	told_user = user;
	emit PsnUserChanged();
}

void CoreLibrary::SignIn(const std::function<void()> &sign_in)
{
	records->SignIn(sign_in);
}

void CoreLibrary::CancelSignIn()
{
	records->CancelSignIn();
}

void CoreLibrary::SignOut(quint64 account)
{
	// Without an ID there can still be a sign-in, which a released version saved
	settings->RemoveAccount(account ? account : settings->Accounts().InUse());
	ReloadSignIn();
}

void CoreLibrary::ReloadSignIn()
{
	if(!IsOpen())
		return;
	account_in_use = settings->Accounts().InUse();
	// Also while it waits, and when nothing is to be done
	const auto tell = qScopeGuard([this] { TellOfUser(); });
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
	for(const SavedAccount &account : settings->Accounts().All())
	{
		const auto user = chiaki->users().find(AccountId{account.id});
		if(!user || !user->has_psn_account() || !user->is_expired() || (account.app_token.isEmpty() && account.app_refresh_token.isEmpty()))
			continue;
		const StoredSignIn refused = records->KnownSignIns().value(account.id);
		if(settings->ChangeAccount(account.id, [&refused](SavedAccount &held) {
			// Another copy of the app can have newer access
			if(held.app_token != refused.app_token || held.app_refresh_token != refused.app_refresh_token)
				return false;
			held.app_token.clear();
			held.app_token_expiry = 0;
			held.app_refresh_token.clear();
			held.device_id.clear();
			return true;
		}))
			qCWarning(chiakiGui) << "PSN refused the saved app access, forgetting it";
	}
	const auto signed_in = records->LoadSignIns();
	auto known = records->KnownSignIns();
	bool changed = false;
	const auto forget = [&](quint64 account) {
		// Signing out only drops the core's user. The tokens are in Settings, for it to load again.
		changed = true;
		if(!chiaki->users().sign_out(AccountId{account}))
			qCWarning(chiakiGui) << "The core could not sign out";
	};
	for(const StoredSignIn &sign_in : signed_in)
	{
		const auto had = known.constFind(sign_in.account);
		if(had == known.constEnd() || *had != sign_in)
			forget(sign_in.account);
		known.remove(sign_in.account);
	}
	for(const StoredSignIn &gone : std::as_const(known))
		forget(gone.account);
	// A home user's ID can be the one in use, and consoles without an account follow it
	const quint64 consoles_of = std::exchange(consoles_follow, records->DefaultAccount());
	if(!changed && consoles_of == consoles_follow)
		return;
	records->NoteSignIns(signed_in);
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

std::shared_ptr<users::PsUser> CoreLibrary::PlayerOf(const consoles::Console &console, quint64 account)
{
	if(!IsOpen())
		return nullptr;
	for(const quint64 wanted : {account, account_in_use.load()})
		if(auto user = wanted ? chiaki->users().find(AccountId{wanted}) : nullptr; user && console.is_paired_with(*user))
			return user;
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
		if(console->is_saved() && !settings->IsConsoleKnown(mac) && !records->IsUnsavedConsole(QByteArray(reinterpret_cast<const char *>(mac.GetMAC()), 6)) && !chiaki->consoles().forget(*console))
			qCWarning(chiakiGui) << "The core could not forget console" << mac.ToString();
	}
	if(!chiaki->consoles().remember_saved())
		qCCritical(chiakiGui) << "The core could not read saved consoles";
}
