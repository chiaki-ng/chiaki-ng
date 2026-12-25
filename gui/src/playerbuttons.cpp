// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "playerbuttons.h"

#include <algorithm>

namespace
{
	constexpr std::pair<const char *, uint32_t> buttons[] = {
		{"a", CHIAKI_CONTROLLER_BUTTON_CROSS}, {"b", CHIAKI_CONTROLLER_BUTTON_MOON}, {"x", CHIAKI_CONTROLLER_BUTTON_BOX},
		{"y", CHIAKI_CONTROLLER_BUTTON_PYRAMID}, {"dpleft", CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT},
		{"dpright", CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT}, {"dpup", CHIAKI_CONTROLLER_BUTTON_DPAD_UP},
		{"dpdown", CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN}, {"leftshoulder", CHIAKI_CONTROLLER_BUTTON_L1},
		{"rightshoulder", CHIAKI_CONTROLLER_BUTTON_R1}, {"leftstick", CHIAKI_CONTROLLER_BUTTON_L3},
		{"rightstick", CHIAKI_CONTROLLER_BUTTON_R3}, {"start", CHIAKI_CONTROLLER_BUTTON_OPTIONS},
		{"back", CHIAKI_CONTROLLER_BUTTON_SHARE}, {"touchpad", CHIAKI_CONTROLLER_BUTTON_TOUCHPAD},
		{"guide", CHIAKI_CONTROLLER_BUTTON_PS}};
	// Controls a button can press that are a touch on one half of the touchpad, with a click, as in the macOS app
	constexpr std::pair<const char *, float> halves[] = {{"touchpadleft", 0.25f}, {"touchpadright", 0.75f}};
	// On the DualSense's touchpad, which is 1919 by 1079; half way down is on the DualShock 4's too
	constexpr float touchpad_width = 1919.0f;
	constexpr uint16_t touchpad_middle = 540;
	constexpr int8_t half_ids[] = {touchpad_left_half_id, touchpad_right_half_id};
	const QString prefix = QStringLiteral("g:");

	bool IsHalf(const QString &control)
	{
		return std::ranges::any_of(halves, [&control](const auto &half) { return control == QLatin1String(half.first); });
	}
	// As HeldControls has it
	constexpr int trigger_pressed = 60;

	uint32_t Button(const QString &control)
	{
		for(const auto &[key, button] : buttons)
			if(control == QLatin1String(key))
				return button;
		return 0;
	}

	// How far the control is pressed, from 0 to 255
	int Amount(const QString &control, const ChiakiControllerState &state)
	{
		const auto &s = state.state();
		if(control == "lefttrigger")
			return s.l2;
		if(control == "righttrigger")
			return s.r2;
		return s.buttons & Button(control) ? 255 : 0;
	}
}

const QStringList &PlayerButtons::Controls()
{
	static const QStringList controls = [] {
		QStringList result;
		for(const auto &[key, button] : buttons)
			result.append(QLatin1String(key));
		result += QStringList{"lefttrigger", "righttrigger"};
		for(const auto &half : halves)
			result.append(QLatin1String(half.first));
		return result;
	}();
	return controls;
}

ControllerInputs PlayerButtons::Standard()
{
	ControllerInputs result;
	// A touchpad half has no button of its own
	for(const QString &control : Controls())
		if(!IsHalf(control))
			result.insert(control, {control});
	return result;
}

ControllerInputs PlayerButtons::Read(const QString &saved)
{
	ControllerInputs result;
	for(const QString &entry : saved.split(u',', Qt::SkipEmptyParts))
	{
		const QString control = entry.section(':', 0, 0), button = entry.section(':', 1);
		if(Controls().contains(control) && Controls().contains(button) && !IsHalf(button) && !result.value(control).contains(button))
			result[control].append(button);
	}
	return result;
}

QString PlayerButtons::Saved(const ControllerInputs &buttons)
{
	QStringList parts;
	for(const QString &control : Controls())
		for(const QString &button : buttons.value(control))
			parts.append(control + ':' + button);
	return parts.join(',');
}

QString PlayerButtons::MapperInput(const QString &control)
{
	return prefix + control;
}

ControllerInputs PlayerButtons::ForMapper(const ControllerInputs &buttons)
{
	ControllerInputs result;
	for(auto it = buttons.cbegin(); it != buttons.cend(); ++it)
		for(const QString &button : it.value())
			result[it.key()].append(MapperInput(button));
	return result;
}

ControllerInputs PlayerButtons::FromMapper(const ControllerInputs &inputs)
{
	ControllerInputs result;
	for(auto it = inputs.cbegin(); it != inputs.cend(); ++it)
	{
		if(!Controls().contains(it.key()))
			continue;
		for(const QString &input : it.value())
			if(input.startsWith(prefix) && Controls().contains(input.mid(prefix.size())) && !IsHalf(input.mid(prefix.size())))
				result[it.key()].append(input.mid(prefix.size()));
	}
	return result;
}

void PlayerButtons::Apply(const ControllerInputs &mapping, ChiakiControllerState &state)
{
	const ChiakiControllerState given = state;
	auto &s = state.state();
	s.buttons = 0;
	s.l2 = 0;
	s.r2 = 0;
	int touch = 0;
	for(auto it = mapping.cbegin(); it != mapping.cend(); ++it)
	{
		int amount = 0;
		for(const QString &button : it.value())
			amount = std::max(amount, Amount(button, given));
		if(IsHalf(it.key()))
		{
			if(amount <= trigger_pressed)
				continue;
			// Held, it touches its half and clicks; with both held, both halves are touched, in place of the fingers
			if(touch == 0)
				s.touches = {};
			for(const auto &[key, at] : halves)
				if(it.key() == QLatin1String(key) && touch < 2)
				{
					s.touches[touch] = {half_ids[at > 0.5f], static_cast<uint16_t>(at * touchpad_width), touchpad_middle};
					touch++;
				}
			s.buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
		}
		else if(it.key() == "lefttrigger")
			s.l2 = static_cast<uint8_t>(amount);
		else if(it.key() == "righttrigger")
			s.r2 = static_cast<uint8_t>(amount);
		// A trigger counts as a button once it is well on its way
		else if(amount > trigger_pressed)
			s.buttons |= Button(it.key());
	}
}

QStringList PlayerButtons::Pressing(const ControllerInputs &mapping, const QStringList &held)
{
	QStringList result;
	for(const QString &control : Controls())
		if(std::ranges::any_of(mapping.value(control), [&held](const QString &button) { return held.contains(button); }))
			result.append(control);
	return result;
}

void PlayerButtons::DropTouchesUnlessClicked(ChiakiControllerState &state)
{
	if(state.state().buttons & CHIAKI_CONTROLLER_BUTTON_TOUCHPAD)
		return;
	for(auto &touch : state.state().touches)
		touch.id = -1;
}
