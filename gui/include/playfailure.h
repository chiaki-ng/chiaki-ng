// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PLAYFAILURE_H
#define CHIAKI_PLAYFAILURE_H

#include <libchiaking/play.hpp>

#include <QString>

// What to tell the player about a stream that couldn't start or ended early, and what to try.
// Empty when nothing went wrong.
QString PlayFailureText(const libchiaking::play::StartRefusal &refusal, bool over_internet);
QString PlayFailureText(const libchiaking::play::Outcome &outcome);

// What the app is doing while it connects, such as "Opening the control connection"
QString ConnectStepText(libchiaking::play::ConnectStep step);
// The same as how far along the start is, from 0 to connect_stages - 1
int ConnectStageOf(libchiaking::play::ConnectStep step);
inline constexpr int connect_stages = 4;

#endif // CHIAKI_PLAYFAILURE_H
