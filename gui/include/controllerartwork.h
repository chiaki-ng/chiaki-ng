// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONTROLLERARTWORK_H
#define CHIAKI_CONTROLLERARTWORK_H

#include <QHash>
#include <QPointF>
#include <QString>

#include <optional>

enum class ControllerFamily
{
	PlayStation,
	Xbox,
	Nintendo,
	Generic
};

// A controller's buttons by where they are: the names SDL's mappings use, as on an Xbox controller
namespace ControllerSpot
{
	// Keys whose button is somewhere else: Nintendo prints A where Xbox prints B
	QString Of(const QString &key, ControllerFamily family, bool by_label);
	// What the maker prints on it
	QString Name(const QString &spot, ControllerFamily family);
	// How it is drawn: "cross", "circle", "square" or "triangle", a letter such as "A", "up", "down", "left" or "right" for
	// the D-pad, or nothing where the name says it better
	QString Symbol(const QString &spot, ControllerFamily family);
}

// The picture of a controller and where its buttons are on it, as fractions of its size
struct ControllerArtwork
{
	ControllerFamily family = ControllerFamily::Generic;
	QString picture;
	double aspect = 1;
	QHash<QString, QPointF> spots;

	// vidpid as the mappings are saved, such as 0x054c:0x0ce6
	static const ControllerArtwork &For(const QString &vidpid, const QString &name);
	std::optional<QPointF> Find(const QString &spot) const;
};

#endif // CHIAKI_CONTROLLERARTWORK_H
