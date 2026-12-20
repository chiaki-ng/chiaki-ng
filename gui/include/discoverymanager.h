// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_DISCOVERYMANAGER_H
#define CHIAKI_DISCOVERYMANAGER_H

#include "host.h"

#include <libchiaking/platform/runtime/stop_token.hpp>

#include <QObject>
#include <QList>
#include <QHash>
#include <QMutex>
#include <QSet>

#include <optional>

class CoreLibrary;
class QThread;
class Settings;

enum class DiscoveryHostState
{
	Unknown,
	Ready,
	Standby
};

const char *DiscoveryHostStateString(DiscoveryHostState state);

struct DiscoveryHost
{
	bool ps5 = false;
	DiscoveryHostState state = DiscoveryHostState::Unknown;
	ChiakiTarget target = CHIAKI_TARGET_PS4_UNKNOWN;
	QString host_addr;
	// The name a console was saved by, when it was saved by one
	QString host_saved_name;
	QString host_name;
	QString host_id;
	QString running_app_titleid;
	QString running_app_name;

	HostMAC GetHostMAC() const;
	bool IsAt(const QString &host) const { return host == host_addr || (!host_saved_name.isEmpty() && host == host_saved_name); }
};

Q_DECLARE_METATYPE(DiscoveryHost)

class DiscoveryManager : public QObject
{
	Q_OBJECT

	private:
		struct ManualTarget
		{
			HostMAC mac;
			QString address;
		};

		CoreLibrary *core = {};
		Settings *settings = {};
		bool service_active = false;
		// Bumped when a search ends so that views it already queued are dropped
		quint64 search_generation = 0;
		QList<DiscoveryHost> hosts;
		QHash<QString, DiscoveryHost> manual_hosts;
		QSet<QString> manual_addresses;

		libchiaking::platform::StopSource search_stop;
		QThread *search_thread = {};
		QThread *manual_thread = {};
		QMutex watched_mutex;
		QList<ManualTarget> manual_targets;
		QSet<QString> nearby_macs;
		// Those among them saved by name, and the addresses they answer from once these are known
		QSet<QString> named_macs;
		QHash<QString, QString> named_addresses;

		void StartSearch();
		void StopSearch();
		void SearchLoop(libchiaking::platform::StopToken stop, quint64 generation);
		void ManualLoop(libchiaking::platform::StopToken stop, quint64 generation);
		void FindNamed(const libchiaking::platform::StopToken &stop, quint64 generation);
		void HostsFound(quint64 generation, QList<DiscoveryHost> hosts);
		void ManualHostFound(quint64 generation, const QString &address, std::optional<DiscoveryHost> host);

	private slots:
		void UpdateManualServices();

	public:
		explicit DiscoveryManager(QObject *parent = nullptr);
		~DiscoveryManager();

		void SetActive(bool active);
		void SetSettings(Settings *settings);
		// Consoles are found through this library, which has to outlive the search; null stops it
		void SetCore(CoreLibrary *core);

		void SendWakeup(const QString &host, const QByteArray &regist_key);

		bool GetActive() const { return service_active; }
		const QList<DiscoveryHost> GetHosts() const;

	signals:
		void HostsUpdated();
};

#endif //CHIAKI_DISCOVERYMANAGER_H
