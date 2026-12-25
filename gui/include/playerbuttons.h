// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PLAYERBUTTONS_H
#define CHIAKI_PLAYERBUTTONS_H

#include "chiakitypes.h"
#include "controllermapper.h"

#include <QStringList>

// A player's own buttons, on top of what the controller's mapping already made of its buttons. For each of the
// console's controls, SDL's names of the controller's buttons that press it: {"a": {"b"}} makes the button that
// was Circle press Cross. A control that isn't there has no button. The sticks are always the controller's own
namespace PlayerButtons
{
	// The first player is 1, the last 4
	constexpr int players = 4;

	// The controls a player can give other buttons: every button and both triggers
	const QStringList &Controls();
	// Each button does what it does on the controller
	ControllerInputs Standard();

	// As kept in the settings: "a:b,b:a,x:x"; nothing that can't be read is left in
	ControllerInputs Read(const QString &saved);
	QString Saved(const ControllerInputs &buttons);

	// For the mapper, which tells the controller's buttons by the inputs it names: "a" there is "g:a"
	ControllerInputs ForMapper(const ControllerInputs &buttons);
	ControllerInputs FromMapper(const ControllerInputs &inputs);
	QString MapperInput(const QString &control);

	// What the controls of the state press with the player's buttons; the sticks, touches and motion stay
	void Apply(const ControllerInputs &buttons, ChiakiControllerState &state);
	// Takes the fingers off the touchpad unless it is clicked, for games that take any touch as a click
	void DropTouchesUnlessClicked(ChiakiControllerState &state);
	// The console's controls the held ones press, by HeldControls' names
	QStringList Pressing(const ControllerInputs &buttons, const QStringList &held);
}

#endif // CHIAKI_PLAYERBUTTONS_H
