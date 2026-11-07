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

// The one instance of the core this process uses. A profile switch restarts the app, so its
// Settings stay the same for as long as it lives.
class CoreLibrary : public QObject
{
	Q_OBJECT

	public:
		explicit CoreLibrary(Settings *settings, QObject *parent = nullptr);
		~CoreLibrary();

		bool IsOpen() const { return chiaki.has_value(); }
		libchiaking::ChiakiNg &Chiaki() { return *chiaki; }
		libchiaking::platform::DefaultPlatform &Platform() { return platform; }

		std::shared_ptr<libchiaking::consoles::Console> FindConsole(const HostMAC &mac);
		// The user whose pairing a console is played with, or null when it has none
		std::shared_ptr<libchiaking::users::PsUser> PlayerOf(const libchiaking::consoles::Console &console);
		// Takes a host out of the core when the user deletes it from the app
		void Forget(const HostMAC &mac);

	private:
		std::unique_ptr<CoreRecords> records;
		CoreConsoleStore console_store;
		CoreCredentialStore credential_store;
		CoreDatacenterStore datacenter_store;
		libchiaking::platform::DefaultStorageProvider cached_records;
		libchiaking::platform::DefaultPlatform platform;
		std::optional<libchiaking::ChiakiNg> chiaki;
};

#endif // CHIAKI_CORELIBRARY_H
