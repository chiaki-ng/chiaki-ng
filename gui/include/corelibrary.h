// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CORELIBRARY_H
#define CHIAKI_CORELIBRARY_H

#include "corestores.h"
#include "host.h"

#include <libchiaking/platform/stock_providers.hpp>

#include <QObject>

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
		explicit CoreLibrary(Settings *settings, QObject *parent = nullptr);
		~CoreLibrary();

		bool IsOpen() const { return chiaki.has_value(); }
		libchiaking::ChiakiNg &Chiaki() { return *chiaki; }
		libchiaking::platform::DefaultPlatform &Platform() { return platform; }

		static HostMAC MacOf(const libchiaking::consoles::Console &console);
		std::shared_ptr<libchiaking::consoles::Console> FindConsole(const HostMAC &mac);
		// The user whose pairing a console is played with, or null when it has none
		std::shared_ptr<libchiaking::users::PsUser> PlayerOf(const libchiaking::consoles::Console &console);

	private slots:
		// Settings can change without the core: a host deleted in the UI, or a settings import
		void SyncWithSettings();

	private:
		Settings *settings;
		std::unique_ptr<SettingsRecords> records;
		CoreConsoleStore console_store;
		CoreCredentialStore credential_store;
		CoreDatacenterStore datacenter_store;
		libchiaking::platform::DefaultStorageProvider cached_records;
		libchiaking::platform::DefaultPlatform platform;
		std::optional<libchiaking::ChiakiNg> chiaki;
};

#endif // CHIAKI_CORELIBRARY_H
