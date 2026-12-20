// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CORELIBRARY_H
#define CHIAKI_CORELIBRARY_H

#include "chiakitypes.h"
#include "corestores.h"
#include "host.h"

#include <libchiaking/platform/stock_providers.hpp>

#include <QObject>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class Settings;
class SettingsRecords;

// An open core on one profile's Settings. Switching profile replaces the Settings, so the owner
// destroys this and opens another on the new ones; only one can be open at a time.
class CoreLibrary : public QObject
{
	Q_OBJECT

	public:
		// The core keeps what it caches under records_directory; empty means the app's data folder
		explicit CoreLibrary(Settings *settings, QObject *parent = nullptr, const QString &records_directory = QString());
		~CoreLibrary();

		bool IsOpen() const { return chiaki.has_value(); }
		libchiaking::ChiakiNg &Chiaki() { return *chiaki; }
		libchiaking::platform::DefaultPlatform &Platform() { return platform; }

		static HostMAC MacOf(const libchiaking::consoles::Console &console);
		// An account that was only made up to own a console, or whose name nobody gave
		static bool IsUnnamed(quint64 account, const QString &name);
		std::shared_ptr<libchiaking::consoles::Console> FindConsole(const HostMAC &mac);
		// The console with these keys. Keys given on the command line belong to no registered host,
		// so the console made for them lasts until the app quits. Call on the main thread.
		std::shared_ptr<libchiaking::consoles::Console> ConsoleWithKeys(const QByteArray &regist_key, const QByteArray &morning,
				ChiakiTarget target, const QString &nickname, const QString &host);
		// The account in use, or null when it isn't signed in to PSN. On any thread.
		std::shared_ptr<libchiaking::users::PsUser> PsnUser();
		// Any account of this profile, or null when it isn't signed in to PSN. On any thread.
		std::shared_ptr<libchiaking::users::PsUser> PsnUserOf(quint64 account);
		// The same user when the sign-in also opens PSN's pages (trophies, invitations, games), else null.
		// Call on the main thread.
		std::shared_ptr<libchiaking::users::PsUser> PsnAppUser();
		// Brings the core up to date with the PSN sign-in in Settings. Call on the main thread.
		void ReloadSignIn();
		// Runs a sign-in through the core on this thread. The account that the core saves meanwhile is kept, while
		// everything else it saves is only taken for an account that is held already.
		void SignIn(const std::function<void()> &sign_in);
		// A new account that such a sign-in still saves isn't wanted any more. Call on the main thread.
		void CancelSignIn();
		// Takes an account out of Settings and the core, or the one in use. Call on the main thread.
		void SignOut(quint64 account = 0);
		// Core log lines go here as well as to the app's log, until set back to null
		void SetSessionLog(ChiakiLog *log);
		// The registered console with this key, or null. Call on the main thread.
		std::shared_ptr<libchiaking::consoles::Console> FindConsoleByKey(const QByteArray &regist_key);
		// Wakes a console at an address; empty on success, or else what went wrong
		QString Wake(libchiaking::consoles::Console &console, const QString &host);
		// The user whose pairing a console is played with, or null when it has none: this account, or else the
		// one in use, where it has one. On any thread.
		std::shared_ptr<libchiaking::users::PsUser> PlayerOf(const libchiaking::consoles::Console &console, quint64 account = 0);

	signals:
		// PsnUser() is another one now, or none: another account is in use, or it signed in again. To follow the
		// account in use connect to this and not to Settings, whose signal can come before PsnUser() is right.
		void PsnUserChanged();

	signals:
		// Another user is signed in to the core, or the same one anew, or nobody is
		void SignInLoaded();

	private slots:
		// Settings can change without the core: a host deleted in the UI, or a settings import
		void SyncWithSettings();
		void DrainLog();

	private:
		friend class StreamSessionTest;

		Settings *settings;
		std::unique_ptr<SettingsRecords> records;
		CoreConsoleStore console_store;
		CoreCredentialStore credential_store;
		CoreDatacenterStore datacenter_store;
		libchiaking::platform::DefaultStorageProvider cached_records;
		libchiaking::platform::DefaultPlatform platform;
		std::optional<libchiaking::ChiakiNg> chiaki;
		ChiakiLog *session_log = nullptr;
		bool sign_in_reload_waiting = false;
		// Whose the core takes consoles without an account to be
		quint64 consoles_follow = 0;
		// What PlayStation and consoles see a player as, for threads that can't read Settings
		std::atomic<quint64> account_in_use = 0;
		void TellOfUser();
		quint64 told_account = 0;
		std::weak_ptr<libchiaking::users::PsUser> told_user;
};

#endif // CHIAKI_CORELIBRARY_H
