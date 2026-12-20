// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "hapticroute.h"

#include <algorithm>

bool HapticRoute::OverUsb(const QList<Pad> &pads)
{
	return std::ranges::any_of(pads, [](const Pad &pad) { return pad.plays && pad.wired; });
}

bool HapticRoute::TakesDevice(const QList<Pad> &pads, const QString &name)
{
#ifdef Q_OS_LINUX
	const bool fits = name.contains("DualSense");
#else
	// Many call themselves only this here, as a DualShock 4 does, whose two channels can't play haptics
	const bool fits = name.contains("DualSense") || name.contains("Wireless Controller");
#endif
	if(!fits || !OverUsb(pads))
		return false;
	const bool edge = name.contains("Edge");
	const auto wired = [&pads, edge](bool plays) {
		return std::ranges::any_of(pads, [=](const Pad &pad) { return pad.wired && pad.edge == edge && pad.plays == plays; });
	};
	// The name of an Edge's device may not say so, so a name that fits nobody is taken too
	return wired(true) || !wired(false);
}
