// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_HAPTICROUTE_H
#define CHIAKI_HAPTICROUTE_H

#include <QList>
#include <QString>

// Which DualSense the console's haptics go to when not every controller plays
namespace HapticRoute
{
	// A connected DualSense
	struct Pad
	{
		bool plays = false;
		// Has or may have a cable. Right after it connects that can be unknown
		bool wired = false;
		bool edge = false;
		// Another player has it, whose hands must not feel player one's haptics
		bool seated = false;
	};

	// The audio device of a DualSense is only for one that plays and has a cable. When another player has one of the
	// same model with a cable too, nothing tells which device is whose, so neither is used
	bool OverUsb(const QList<Pad> &pads);
	// Whether the haptics may go to the audio device with this name, and not to a DualSense that doesn't play.
	// Two of the same model can't be told apart
	bool TakesDevice(const QList<Pad> &pads, const QString &name);
}

#endif // CHIAKI_HAPTICROUTE_H
