// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "hapticroute.h"

#include <algorithm>

bool HapticRoute::OverUsb(const QList<Pad> &pads)
{
	return std::ranges::any_of(pads, [&pads](const Pad &pad) {
		return pad.plays && pad.wired && std::ranges::none_of(pads, [&pad](const Pad &other) { return other.seated && other.wired && other.edge == pad.edge; });
	});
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
	if(std::ranges::any_of(pads, [edge](const Pad &pad) { return pad.seated && pad.wired && pad.edge == edge; }))
		return false;
	const auto wired = [&pads, edge](bool plays) {
		return std::ranges::any_of(pads, [=](const Pad &pad) { return pad.wired && pad.edge == edge && pad.plays == plays; });
	};
	// The name of an Edge's device may not say so, so a name that fits nobody is taken too
	return wired(true) || (!wired(false) && std::ranges::none_of(pads, [](const Pad &pad) { return pad.seated && pad.wired; }));
}
