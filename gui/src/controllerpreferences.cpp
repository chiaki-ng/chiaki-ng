// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "controllerpreferences.h"

#include <QSettings>

#include <algorithm>

static const QString root = QStringLiteral("settings/controllers/");

static QString Group(const QString &vidpid)
{
	return root + QString(vidpid).replace(':', '_') + '/';
}

static const QStringList keys = {"nickname", "model", "dead_zone", "invert_right_stick", "swap_sticks", "light_bar", "haptic_strength", "rumble_strength", "trigger_strength"};

static std::optional<int> Number(const QVariantMap &map, const QString &key, int from, int to)
{
	bool ok = false;
	const int value = map.value(key).toInt(&ok);
	return ok ? std::optional(std::clamp(value, from, to)) : std::nullopt;
}

static std::optional<bool> Flag(const QVariantMap &map, const QString &key)
{
	const QVariant value = map.value(key);
	return value.isValid() ? std::optional(value.toBool()) : std::nullopt;
}

QVariantMap ControllerPreferences::LoadMap(const QSettings &settings, const QString &vidpid)
{
	QVariantMap map;
	for(const QString &key : keys)
		if(const QVariant value = settings.value(Group(vidpid) + key); value.isValid())
			map.insert(key, value);
	return map;
}

ControllerPreferences ControllerPreferences::From(const QVariantMap &map)
{
	ControllerPreferences result;
	result.nickname = map.value("nickname").toString();
	result.model = map.value("model").toString();
	result.dead_zone = Number(map, "dead_zone", 0, 50);
	result.invert_right_stick = Flag(map, "invert_right_stick");
	result.swap_sticks = Flag(map, "swap_sticks");
	result.light_bar = Number(map, "light_bar", -1, 0xffffff);
	result.haptic_strength = Number(map, "haptic_strength", 0, 240);
	result.rumble_strength = Number(map, "rumble_strength", 0, 100).value_or(100);
	result.trigger_strength = static_cast<TriggerStrength>(Number(map, "trigger_strength", 0, 3).value_or(0));
	return result;
}

QMap<QString, ControllerPreferences> ControllerPreferences::LoadAll(const QSettings &settings)
{
	QMap<QString, ControllerPreferences> result;
	for(const QString &key : settings.allKeys())
	{
		if(!key.startsWith(root))
			continue;
		const QString vidpid = key.mid(root.size()).section('/', 0, 0).replace('_', ':');
		if(!result.contains(vidpid))
			result.insert(vidpid, From(LoadMap(settings, vidpid)));
	}
	return result;
}

void ControllerPreferences::Save(QSettings &settings, const QString &vidpid, const QString &key, const QVariant &value)
{
	if(vidpid.isEmpty() || !keys.contains(key))
		return;
	if(value.isValid() && !value.isNull() && !(key == "nickname" && value.toString().trimmed().isEmpty()))
		settings.setValue(Group(vidpid) + key, value);
	else
		settings.remove(Group(vidpid) + key);
}

void ControllerPreferences::Clear(QSettings &settings, const QString &vidpid)
{
	for(const QString &key : keys)
		settings.remove(Group(vidpid) + key);
}

ControllerTuning ControllerPreferences::Over(const ControllerTuning &every) const
{
	ControllerTuning result = every;
	if(dead_zone)
		result.sticks.dead_zone = static_cast<float>(*dead_zone) / 100.0f;
	result.sticks.invert_right_y = invert_right_stick.value_or(every.sticks.invert_right_y);
	result.sticks.swap = swap_sticks.value_or(every.sticks.swap);
	result.light_bar = light_bar.value_or(every.light_bar);
	result.rumble = every.rumble * static_cast<float>(rumble_strength) / 100.0f;
	if(haptic_strength)
		result.haptics = result.haptic_rumble = static_cast<float>(*haptic_strength) / 100.0f;
	result.triggers = trigger_strength;
	return result;
}

uint8_t LimitTriggers(uint8_t intensity, TriggerStrength strength)
{
	static constexpr uint8_t limits[] = {0x00, 0x60, 0x90, 0xF0};
	return static_cast<uint8_t>(std::max<uint8_t>(intensity & 0xF0, limits[static_cast<int>(strength)]) | (intensity & 0x0F));
}
