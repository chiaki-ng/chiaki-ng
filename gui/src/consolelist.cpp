// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "consolelist.h"
#include "settings.h"

#include <QRegularExpression>

#include <algorithm>
#include <functional>

QList<ConsolePair> PairConsoles(const QList<RegisteredHost> &registered, const QList<PsnHost> &psn_hosts)
{
	QList<ConsolePair> pairs;
	QList<const RegisteredHost *> unknown;
	QList<const PsnHost *> unclaimed;
	for(const auto &psn_host : psn_hosts)
	{
		const auto own = std::find_if(registered.begin(), registered.end(), [&](const RegisteredHost &host) { return !host.GetDeviceUid().isEmpty() && host.GetDeviceUid() == psn_host.GetDuid(); });
		if(own != registered.end())
			pairs.append({own->GetServerMAC(), psn_host});
		else
			unclaimed.append(&psn_host);
	}
	for(const auto &host : registered)
		if(host.GetDeviceUid().isEmpty())
			unknown.append(&host);

	// A name only tells which console it is when one of each has it
	const auto alike = [](const RegisteredHost *host, const PsnHost *psn_host) {
		return chiaki_target_is_ps5(host->GetTarget()) == psn_host->IsPS5() && host->GetServerNickname() == psn_host->GetName();
	};
	const auto named = unknown;
	for(const auto *host : named)
	{
		const auto same = [&](const PsnHost *psn_host) { return alike(host, psn_host); };
		const auto found = std::find_if(unclaimed.begin(), unclaimed.end(), same);
		if(found == unclaimed.end() || std::count_if(unclaimed.begin(), unclaimed.end(), same) > 1
			|| std::count_if(named.begin(), named.end(), [&](const RegisteredHost *other) { return alike(other, *found); }) > 1)
			continue;
		pairs.append({host->GetServerMAC(), **found});
		unclaimed.erase(found);
		unknown.removeOne(host);
	}

	// PSN doesn't name PS4s: the main one is taken to be the only one registered
	const auto ps4s = std::count_if(registered.begin(), registered.end(), [](const RegisteredHost &host) { return !chiaki_target_is_ps5(host.GetTarget()); });
	const auto ps4 = std::find_if(unknown.begin(), unknown.end(), [](const RegisteredHost *host) { return !chiaki_target_is_ps5(host->GetTarget()); });
	const auto main_ps4 = std::find_if(unclaimed.begin(), unclaimed.end(), [](const PsnHost *host) { return !host->IsPS5(); });
	if(ps4s == 1 && ps4 != unknown.end() && main_ps4 != unclaimed.end())
		pairs.append({(*ps4)->GetServerMAC(), **main_ps4});
	return pairs;
}

std::optional<PsnHost> PsnHostOf(const HostMAC &mac, const QList<ConsolePair> &pairs)
{
	for(const auto &pair : pairs)
		if(pair.mac == mac && pair.psn_host.GetRemotePlay())
			return pair.psn_host;
	return std::nullopt;
}

QList<LibraryConsole> ListConsoles(const QList<NearbyConsole> &nearby, const QList<ManualHost> &manual,
	const QList<RegisteredHost> &registered, const QList<PsnHost> &psn_hosts, const QSet<QString> &waking)
{
	const auto pairs = PairConsoles(registered, psn_hosts);
	const auto registered_of = [&](const HostMAC &mac) -> std::optional<RegisteredHost> {
		const auto found = std::find_if(registered.begin(), registered.end(), [&](const RegisteredHost &host) { return host.GetServerMAC() == mac; });
		return mac == HostMAC() || found == registered.end() ? std::nullopt : std::optional(*found);
	};
	const auto address_id = [](const QString &address) { return QStringLiteral("address:") + address.toLower(); };
	QList<LibraryConsole> consoles;
	const auto find = [&](const QString &id) {
		return std::find_if(consoles.begin(), consoles.end(), [&](const LibraryConsole &console) { return console.id == id; });
	};
	const auto add = [&](const LibraryConsole &console) { consoles.append(console); };

	for(qsizetype i = 0; i < nearby.size(); i++)
	{
		LibraryConsole console;
		console.id = nearby[i].mac == HostMAC() ? address_id(nearby[i].address) : nearby[i].mac.ToString();
		if(find(console.id) != consoles.end())
			continue;
		console.place = LibraryConsole::Place::Nearby;
		console.nearby = i;
		console.registered = registered_of(nearby[i].mac);
		if(console.registered)
			console.psn_host = PsnHostOf(nearby[i].mac, pairs);
		else
		{
			// What it could be registered as without a PIN; which PS4 is the main one shows once it is
			const auto claimed = [&](const PsnHost &psn_host) {
				return std::any_of(registered.begin(), registered.end(), [&](const RegisteredHost &host) { return host.GetDeviceUid() == psn_host.GetDuid(); });
			};
			QList<PsnHost> fits;
			for(const auto &psn_host : psn_hosts)
				if(psn_host.IsPS5() == nearby[i].ps5 && (!psn_host.IsPS5() || psn_host.GetName() == nearby[i].name) && !claimed(psn_host))
					fits.append(psn_host);
			const auto same_name = std::count_if(nearby.begin(), nearby.end(), [&](const NearbyConsole &other) {
				return other.mac != nearby[i].mac && other.ps5 == nearby[i].ps5 && other.name == nearby[i].name && !registered_of(other.mac);
			});
			if(fits.size() == 1 && fits.first().GetRemotePlay() && (!nearby[i].ps5 || same_name == 0))
				console.psn_host = fits.first();
		}
		add(console);
	}

	// Entries with a console first, so one for the same address alone joins it
	for(const bool with_console : {true, false})
	{
		for(const auto &host : manual)
		{
			const auto of = host.GetRegistered() ? registered_of(host.GetMAC()) : std::nullopt;
			if(of.has_value() != with_console)
				continue;
			const QString id = of ? host.GetMAC().ToString() : address_id(host.GetHost());
			auto card = find(host.GetRegistered() ? host.GetMAC().ToString() : id);
			if(card == consoles.end() && !of)
				card = std::find_if(consoles.begin(), consoles.end(), [&](const LibraryConsole &console) {
					return console.id == id || (console.nearby >= 0 && !nearby[console.nearby].hidden && nearby[console.nearby].address.compare(host.GetHost(), Qt::CaseInsensitive) == 0)
						|| std::any_of(console.manual.begin(), console.manual.end(), [&](const ManualHost &other) { return other.GetHost().compare(host.GetHost(), Qt::CaseInsensitive) == 0; });
				});
			if(card != consoles.end())
			{
				card->manual.append(host);
				continue;
			}
			LibraryConsole console;
			console.id = id;
			console.place = LibraryConsole::Place::Address;
			console.manual = {host};
			console.registered = of;
			if(of)
				console.psn_host = PsnHostOf(host.GetMAC(), pairs);
			add(console);
		}
	}

	QList<LibraryConsole> away;
	bool ps4_away = false;
	for(const auto &host : registered)
	{
		const QString id = host.GetServerMAC().ToString();
		const auto shown = find(id);
		ps4_away = ps4_away || (!chiaki_target_is_ps5(host.GetTarget()) && (shown == consoles.end() || shown->nearby < 0));
		if(shown != consoles.end())
			continue;
		LibraryConsole console;
		console.id = id;
		console.registered = host;
		console.psn_host = PsnHostOf(host.GetServerMAC(), pairs);
		// One just told to wake or sleep is likely to be back on this network soon
		if(console.psn_host && !waking.contains(id))
		{
			console.place = LibraryConsole::Place::Internet;
			add(console);
		}
		else
			away.append(console);
	}
	// PSN doesn't say which PS4 its main one is, so with several registered it has a card of its own
	for(const auto &psn_host : psn_hosts)
	{
		const bool paired = std::any_of(pairs.begin(), pairs.end(), [&](const ConsolePair &pair) { return pair.psn_host.GetDuid() == psn_host.GetDuid(); });
		if(psn_host.IsPS5() || paired || !ps4_away)
			continue;
		LibraryConsole console;
		console.id = QStringLiteral("psn:") + psn_host.GetDuid();
		console.place = LibraryConsole::Place::Internet;
		console.psn_host = psn_host;
		add(console);
	}
	return consoles + away;
}

QList<RegisteredHost> FindRegisteredConsoles(const QList<RegisteredHost> &registered, const QString &wanted)
{
	const QString name = wanted.trimmed();
	if(name.isEmpty())
		return {};
	const QString id = QString(name).remove(':').remove('-');
	for(const auto &matches : {
		std::function<bool(const RegisteredHost &)>([&](const RegisteredHost &host) { return host.GetServerNickname() == name; }),
		std::function<bool(const RegisteredHost &)>([&](const RegisteredHost &host) { return host.GetServerNickname().compare(name, Qt::CaseInsensitive) == 0; }),
		std::function<bool(const RegisteredHost &)>([&](const RegisteredHost &host) { return host.GetServerMAC().ToString().compare(id, Qt::CaseInsensitive) == 0; }),
		std::function<bool(const RegisteredHost &)>([&](const RegisteredHost &host) { return host.GetLastAddress().compare(name, Qt::CaseInsensitive) == 0; })})
	{
		QList<RegisteredHost> found;
		std::copy_if(registered.begin(), registered.end(), std::back_inserter(found), matches);
		if(!found.isEmpty())
			return found;
	}
	return {};
}

bool IsConsoleAddress(const QString &address)
{
	// Letters, digits and what separates them in names, IPv4 and IPv6
	static const QRegularExpression allowed(QStringLiteral("^[\\p{L}\\p{N}._:%-]{1,253}$"));
	return allowed.match(address).hasMatch();
}

QString ConsoleAddress(const QList<ManualHost> &manual, const HostMAC &mac)
{
	for(const auto &host : manual)
		if(host.GetRegistered() && host.GetMAC() == mac)
			return host.GetHost();
	return {};
}

bool SetConsoleAddress(Settings *settings, const HostMAC &mac, const QString &address)
{
	const QString wanted = address.trimmed();
	if(!wanted.isEmpty() && !IsConsoleAddress(wanted))
		return false;
	bool kept = false;
	for(const auto &host : settings->GetManualHosts())
	{
		if(!host.GetRegistered() || host.GetMAC() != mac)
			continue;
		if(wanted.isEmpty() || kept)
			settings->RemoveManualHost(host.GetID());
		else
			settings->SetManualHost(ManualHost(host.GetID(), wanted, true, mac));
		kept = true;
	}
	if(!kept && !wanted.isEmpty())
		settings->SetManualHost(ManualHost(-1, wanted, true, mac));
	return true;
}

void KeepPsnId(Settings *settings, const QByteArray &regist_key, bool ps5, const QString &duid)
{
	if(!ps5 || duid.isEmpty() || regist_key.isEmpty())
		return;
	for(const RegisteredHost &registered : settings->GetRegisteredHosts())
		if(registered.GetRPRegistKey() == regist_key && registered.GetDeviceUid().isEmpty())
			settings->ChangePairing(registered, [&duid](RegisteredHost &host) { host.SetDeviceUid(duid); });
}
