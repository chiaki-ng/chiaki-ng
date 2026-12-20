// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_CONTROLLERPREFERENCES_H
#define CHIAKI_CONTROLLERPREFERENCES_H

#include "stickinput.h"

#include <QMap>
#include <QString>
#include <QVariantMap>

#include <optional>

class QSettings;

// Saved in settings, so the values must not change
enum class TriggerStrength
{
	Strong = 0, // As the PS5 is set
	Medium = 1,
	Weak = 2,
	Off = 3
};

// What applies to one kind of controller, after its own choices and those for every controller
struct ControllerTuning
{
	StickOptions sticks;
	// 0xRRGGBB, or -1 to follow the game
	int light_bar = -1;
	float rumble = 1;
	// For a controller that rumbles in place of haptics, and for one that has them
	float haptic_rumble = 1;
	float haptics = 1;
	TriggerStrength triggers = TriggerStrength::Strong;
};

// One controller's own choices. What isn't set goes by the setting for every controller.
struct ControllerPreferences
{
	QString nickname;
	// What it calls itself, to name it while it isn't connected
	QString model;
	std::optional<int> dead_zone; // Percent
	std::optional<bool> invert_right_stick;
	std::optional<bool> swap_sticks;
	std::optional<int> light_bar;
	std::optional<int> haptic_strength; // Percent
	int rumble_strength = 100; // Percent
	TriggerStrength trigger_strength = TriggerStrength::Strong;

	ControllerTuning Over(const ControllerTuning &every) const;

	// Keys are the members' names, as in the settings; a controller is its vid:pid, as for mappings
	static QVariantMap LoadMap(const QSettings &settings, const QString &vidpid);
	static ControllerPreferences From(const QVariantMap &map);
	static QMap<QString, ControllerPreferences> LoadAll(const QSettings &settings);
	// An invalid value goes back to the setting for every controller
	static void Save(QSettings &settings, const QString &vidpid, const QString &key, const QVariant &value);
	static void Clear(QSettings &settings, const QString &vidpid);
};

// The weaker of the PS5's trigger setting and the controller's, in the byte a DualSense takes: the
// triggers are its high half, 0 for the strongest, the vibration its low half
uint8_t LimitTriggers(uint8_t intensity, TriggerStrength strength);

#endif // CHIAKI_CONTROLLERPREFERENCES_H
