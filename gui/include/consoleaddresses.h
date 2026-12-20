// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONSOLEADDRESSES_H
#define CHIAKI_CONSOLEADDRESSES_H

#include <libchiaking/platform/runtime/stop_token.hpp>

#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QString>

// Which address each console on this network answers from, by its MAC as HostMAC writes it.
//
// The core sees this too, but for a console saved by name it only gives out the name, and that may not
// resolve at home. So this asks the consoles the same question itself.
struct ConsoleSearch
{
	// Empty for every network this computer is on
	QList<QHostAddress> targets;
	quint16 ps4_port = 987;
	quint16 ps5_port = 9302;
	int wait_ms = 1000;
};

// Blocks for as long as the search waits, or until it is stopped
QHash<QString, QString> FindConsoleAddresses(const libchiaking::platform::StopToken &stop, const ConsoleSearch &search = {});

// The MAC in a console's answer, or empty when it isn't one
QString ConsoleInAnswer(const QByteArray &answer);

#endif
