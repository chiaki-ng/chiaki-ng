// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONSOLELIST_H
#define CHIAKI_CONSOLELIST_H

#include "host.h"

#include <QList>
#include <QSet>
#include <optional>

class Settings;

// Which consoles the library shows and how one is found again, apart from the backend so it can be tested

// A registered console and how PSN lists it
struct ConsolePair
{
	HostMAC mac;
	PsnHost psn_host;
};

// Which registered console is which of PSN's: by device id, then by a name only one of each has, and a lone PS4
// is taken to be the main one, which PSN doesn't name. No console is in two pairs.
QList<ConsolePair> PairConsoles(const QList<RegisteredHost> &registered, const QList<PsnHost> &psn_hosts);

// How PSN lists a registered console that can be played over the internet
std::optional<PsnHost> PsnHostOf(const HostMAC &mac, const QList<ConsolePair> &pairs);

struct NearbyConsole
{
	HostMAC mac;
	QString name;
	QString address;
	bool ps5 = false;
	bool hidden = false;
};

// One card of the library, with everything known of that console
struct LibraryConsole
{
	enum class Place { Nearby, Address, Internet, Away };

	// Stays the same however the list changes: the hardware id, or else PSN's id or the address
	QString id;
	Place place = Place::Away;
	qsizetype nearby = -1; // where it is in the nearby consoles
	QList<ManualHost> manual; // every address it was added with
	std::optional<RegisteredHost> registered;
	std::optional<PsnHost> psn_host; // for one that isn't registered, what it can be registered as
};

// The consoles to show, each once: nearby, added by address, played over the internet, and then the registered
// ones nothing has heard from. waking has the ids of those just told to wake or sleep.
QList<LibraryConsole> ListConsoles(const QList<NearbyConsole> &nearby, const QList<ManualHost> &manual,
	const QList<RegisteredHost> &registered, const QList<PsnHost> &psn_hosts, const QSet<QString> &waking = {});

// The registered consoles a person could mean by this name, hardware id or last address
QList<RegisteredHost> FindRegisteredConsoles(const QList<RegisteredHost> &registered, const QString &wanted);

// Whether this could be a host name or an IP address
bool IsConsoleAddress(const QString &address);

// The address a registered console was added with, or nothing
QString ConsoleAddress(const QList<ManualHost> &manual, const HostMAC &mac);

// Changes that address, adds one where there was none, and removes it when empty; false when it can't be one
bool SetConsoleAddress(Settings *settings, const HostMAC &mac, const QString &address);

// Keeps the PSN id a console was played over the internet with on the registered one, which the core otherwise
// finds by name. Not for a PS4: which one is the main one is only a guess, and the core needs no id for it.
void KeepPsnId(Settings *settings, const QByteArray &regist_key, bool ps5, const QString &duid);

#endif // CHIAKI_CONSOLELIST_H
