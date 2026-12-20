// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "streamhistory.h"

#include <QCoreApplication>

#include <algorithm>

QVariantList StreamHistory::Graphs() const
{
	QVariantList graphs;
	if(samples.size() < 2)
		return graphs;
	// The scale never gets finer than the floor, so a steady line doesn't look like a storm
	const auto add = [&](const QString &name, const QString &unit, double Sample::*field, double floor) {
		QVariantList points;
		double top = floor;
		for(const Sample &sample : samples)
		{
			points.append(sample.*field);
			top = std::max(top, sample.*field);
		}
		graphs.append(QVariantMap{{"name", name}, {"value", unit.arg(samples.last().*field, 0, 'f', 1)}, {"points", points}, {"top", top}});
	};
	const auto text = [](const char *source) { return QCoreApplication::translate("StreamHistory", source); };
	add(text(QT_TRANSLATE_NOOP("StreamHistory", "Bitrate")), text(QT_TRANSLATE_NOOP("StreamHistory", "%1 Mbps")), &Sample::bitrate_mbps, 5);
	add(text(QT_TRANSLATE_NOOP("StreamHistory", "Round trip")), text(QT_TRANSLATE_NOOP("StreamHistory", "%1 ms")), &Sample::round_trip_ms, 20);
	add(text(QT_TRANSLATE_NOOP("StreamHistory", "Packet loss")), QStringLiteral("%1%"), &Sample::loss_percent, 5);
	add(text(QT_TRANSLATE_NOOP("StreamHistory", "Decode")), text(QT_TRANSLATE_NOOP("StreamHistory", "%1 ms")), &Sample::decode_ms, 10);
	return graphs;
}
