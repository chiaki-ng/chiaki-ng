// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <consoleaddresses.h>
#include <corelibrary.h>
#include <discoverymanager.h>
#include <exception.h>
#include <settings.h>

#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QThread>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

using namespace libchiaking;
using consoles::Console;
using consoles::Host;
using consoles::Presence;

#define PING_MS			500
#define RETRY_MS		1000
#define STOP_CHECK_MS	100
#define NAMED_MS		10000

namespace
{
	void SleepUnlessStopped(const platform::StopToken &stop, int ms)
	{
		QElapsedTimer timer;
		timer.start();
		while(!stop.stop_requested() && timer.elapsed() < ms)
			QThread::msleep(STOP_CHECK_MS);
	}

	DiscoveryHostState StateOf(Presence presence)
	{
		switch(presence)
		{
			case Presence::ready:
				return DiscoveryHostState::Ready;
			case Presence::rest_mode:
				return DiscoveryHostState::Standby;
			case Presence::unknown:
			case Presence::not_nearby:
				break;
		}
		return DiscoveryHostState::Unknown;
	}

	DiscoveryHost HostOf(const Console &console, Presence presence)
	{
		DiscoveryHost host;
		host.ps5 = console.generation() == consoles::Generation::ps5;
		host.state = StateOf(presence);
		host.target = static_cast<ChiakiTarget>(CoreTargetOfFirmware(console.firmware()));
		if(const auto address = console.last_address())
		{
			host.host_addr = QString::fromStdString(address->text());
			if(address->is_name())
				host.host_saved_name = host.host_addr;
		}
		host.host_name = QString::fromStdString(console.name());
		host.host_id = CoreLibrary::MacOf(console).ToString();
		if(const auto title = console.running_title())
		{
			host.running_app_titleid = QString::fromStdString(title->title_id);
			host.running_app_name = QString::fromStdString(title->name);
		}
		return host;
	}
}

const char *DiscoveryHostStateString(DiscoveryHostState state)
{
	switch(state)
	{
		case DiscoveryHostState::Ready:
			return "ready";
		case DiscoveryHostState::Standby:
			return "standby";
		case DiscoveryHostState::Unknown:
			break;
	}
	return "unknown";
}

HostMAC DiscoveryHost::GetHostMAC() const
{
	QByteArray data = QByteArray::fromHex(host_id.toUtf8());
	if(data.size() != 6)
	{
		fprintf(stderr, "Invalid mac received %s", host_id.toUtf8().constData());
		return HostMAC();
	}
	return HostMAC((uint8_t *)data.constData());
}

DiscoveryManager::DiscoveryManager(QObject *parent) : QObject(parent)
{
}

DiscoveryManager::~DiscoveryManager()
{
	StopSearch();
}

void DiscoveryManager::SetActive(bool active)
{
	if(service_active == active)
		return;
	service_active = active;
	if(active)
	{
		StartSearch();
		return;
	}
	StopSearch();
	hosts = {};
	manual_hosts.clear();
	emit HostsUpdated();
}

void DiscoveryManager::SetSettings(Settings *settings)
{
	if(this->settings)
		disconnect(this->settings, nullptr, this, nullptr);
	this->settings = settings;
	connect(settings, &Settings::ManualHostsUpdated, this, &DiscoveryManager::UpdateManualServices);
	connect(settings, &Settings::RegisteredHostsUpdated, this, &DiscoveryManager::UpdateManualServices);
	UpdateManualServices();
}

void DiscoveryManager::SetCore(CoreLibrary *core)
{
	StopSearch();
	this->core = core;
	if(service_active)
		StartSearch();
}

void DiscoveryManager::StartSearch()
{
	if(!core || !core->IsOpen() || search_thread)
		return;
	search_stop = {};
	const platform::StopToken stop = search_stop.token();
	const quint64 generation = search_generation;
	search_thread = QThread::create([this, stop, generation] { SearchLoop(stop, generation); });
	search_thread->setObjectName("discovery");
	search_thread->start();
	manual_thread = QThread::create([this, stop, generation] { ManualLoop(stop, generation); });
	manual_thread->setObjectName("discovery-manual");
	manual_thread->start();
}

void DiscoveryManager::StopSearch()
{
	if(!search_thread)
		return;
	search_generation++;
	search_stop.request_stop();
	search_thread->wait();
	manual_thread->wait();
	delete search_thread;
	delete manual_thread;
	search_thread = nullptr;
	manual_thread = nullptr;
	QMutexLocker lock(&watched_mutex);
	nearby_macs.clear();
	named_macs.clear();
	named_addresses.clear();
}

namespace
{
	class Lookout final : public consoles::NetworkWatcher
	{
		public:
			using Report = std::function<void(QList<DiscoveryHost>)>;

			explicit Lookout(Report report) : report(std::move(report)) {}

			void on_view(const consoles::NetworkView &view) override
			{
				QList<DiscoveryHost> hosts;
				hosts.reserve(static_cast<qsizetype>(view.nearby.size()));
				for(const auto &console : view.nearby)
					hosts.append(HostOf(*console, console->presence()));
				report(std::move(hosts));
			}

		private:
			Report report;
	};
}

void DiscoveryManager::SearchLoop(platform::StopToken stop, quint64 generation)
{
	Lookout lookout([this, generation](QList<DiscoveryHost> found) {
		{
			QMutexLocker lock(&watched_mutex);
			nearby_macs.clear();
			named_macs.clear();
			for(DiscoveryHost &host : found)
			{
				nearby_macs.insert(host.host_id);
				if(host.host_saved_name.isEmpty())
					continue;
				named_macs.insert(host.host_id);
				host.host_addr = named_addresses.value(host.host_id, host.host_addr);
			}
		}
		QMetaObject::invokeMethod(this, [this, generation, found = std::move(found)] { HostsFound(generation, found); }, Qt::QueuedConnection);
	});
	while(!stop.stop_requested())
	{
		const auto searched = core->Chiaki().consoles().find_on_my_network(consoles::SearchRanges{}, lookout, stop);
		if(!searched)
		{
			qCWarning(chiakiGui) << "The search for consoles failed:" << static_cast<int>(searched.error());
			SleepUnlessStopped(stop, RETRY_MS);
		}
	}
}

// The core keeps the name of a console saved by one instead of the address it answers from. The name may
// only resolve away from home, so a console that is nearby is shown, woken and played at its address
void DiscoveryManager::FindNamed(const platform::StopToken &stop, quint64 generation)
{
	const auto addresses = FindConsoleAddresses(stop);
	{
		QMutexLocker lock(&watched_mutex);
		for(const QString &mac : std::as_const(named_macs))
		{
			if(addresses.contains(mac))
				named_addresses[mac] = addresses.value(mac);
		}
	}
	QMetaObject::invokeMethod(this, [this, generation, addresses] {
		if(generation != search_generation)
			return;
		bool changed = false;
		for(DiscoveryHost &host : hosts)
		{
			const QString address = addresses.value(host.host_id);
			if(host.host_saved_name.isEmpty() || address.isEmpty() || address == host.host_addr)
				continue;
			host.host_addr = address;
			changed = true;
		}
		if(changed)
			emit HostsUpdated();
	}, Qt::QueuedConnection);
}

// Consoles at a manually entered address may be out of reach of the broadcast search
void DiscoveryManager::ManualLoop(platform::StopToken stop, quint64 generation)
{
	// The core keeps an entered name, but replaces an entered address by the one the console answers
	// from when they differ. So what was entered is only given back to the core after a check fails:
	// doing that on every pass would save the console each time and fight the core over the address.
	QSet<QString> reachable;
	QElapsedTimer named_timer;
	while(!stop.stop_requested())
	{
		QList<ManualTarget> targets;
		QSet<QString> nearby;
		bool named = false, named_unknown = false;
		{
			QMutexLocker lock(&watched_mutex);
			targets = manual_targets;
			nearby = nearby_macs;
			for(const QString &mac : std::as_const(named_macs))
			{
				named = true;
				named_unknown |= !named_addresses.contains(mac);
			}
		}
		// Asked again now and then, as the address can change
		if(named && (named_unknown || !named_timer.isValid() || named_timer.hasExpired(NAMED_MS)))
		{
			FindNamed(stop, generation);
			named_timer.start();
		}
		for(const ManualTarget &target : std::as_const(targets))
		{
			if(stop.stop_requested())
				return;
			std::optional<DiscoveryHost> found;
			const auto console = core->FindConsole(target.mac);
			// The search reports a console it can see, so there's nothing for this entry to add
			if(console && !nearby.contains(target.mac.ToString()))
			{
				auto address = Host::create(target.address.toStdString(), console->generation());
				const bool at_address = address && (reachable.contains(target.address)
					|| console->last_address() == address.value()
					|| console->moved_to(std::move(address.value())));
				const auto checked = at_address ? console->check(stop) : libchiaking::Expected<Presence, consoles::Unreachable>(libchiaking::unexpected(consoles::Unreachable::no_address));
				if(checked && StateOf(checked.value()) != DiscoveryHostState::Unknown)
				{
					reachable.insert(target.address);
					found = HostOf(*console, checked.value());
					found->host_addr = target.address;
				}
				else
					reachable.remove(target.address);
			}
			QMetaObject::invokeMethod(this, [this, generation, address = target.address, found] { ManualHostFound(generation, address, found); }, Qt::QueuedConnection);
		}
		SleepUnlessStopped(stop, PING_MS);
	}
}

void DiscoveryManager::SendWakeup(const QString &host, const QByteArray &regist_key)
{
	const auto console = core ? core->FindConsoleByKey(regist_key) : nullptr;
	if(!console)
		throw Exception("The console is not registered");
	const QString refusal = core->Wake(*console, host);
	if(!refusal.isEmpty())
		throw Exception(refusal);
}

const QList<DiscoveryHost> DiscoveryManager::GetHosts() const
{
	QList<DiscoveryHost> ret = hosts;
	QSet<QString> discovered_hosts;
	for(const auto &host : std::as_const(ret))
	{
		discovered_hosts.insert(host.host_addr);
		discovered_hosts.insert(host.host_saved_name);
	}
	for(const auto &host : manual_hosts)
		if(!discovered_hosts.contains(host.host_addr))
			ret.append(host);
	return ret;
}

void DiscoveryManager::HostsFound(quint64 generation, QList<DiscoveryHost> hosts)
{
	if(generation != search_generation)
		return;
	this->hosts = std::move(hosts);
	emit HostsUpdated();
}

void DiscoveryManager::ManualHostFound(quint64 generation, const QString &address, std::optional<DiscoveryHost> host)
{
	// A check already running when the entry was deleted still reports back
	if(generation != search_generation || !manual_addresses.contains(address))
		return;
	const bool was_found = manual_hosts.contains(address);
	if(host)
		manual_hosts[address] = std::move(*host);
	else
		manual_hosts.remove(address);
	if(host || was_found)
		emit HostsUpdated();
}

void DiscoveryManager::UpdateManualServices()
{
	if(!settings)
		return;

	QList<ManualTarget> targets;
	QSet<QString> addresses;
	for(const auto &host : settings->GetManualHosts())
	{
		if(host.GetRegistered() && settings->GetRegisteredHostRegistered(host.GetMAC()))
		{
			targets.append({host.GetMAC(), host.GetHost()});
			addresses.insert(host.GetHost());
		}
	}
	{
		QMutexLocker lock(&watched_mutex);
		manual_targets = std::move(targets);
	}
	manual_addresses = addresses;
	const auto found_before = manual_hosts.size();
	for(auto it = manual_hosts.begin(); it != manual_hosts.end();)
	{
		if(addresses.contains(it.key()))
			it++;
		else
			it = manual_hosts.erase(it);
	}
	if(manual_hosts.size() != found_before)
		emit HostsUpdated();
}
