// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_GYROAIM_H
#define CHIAKI_GYROAIM_H

#include "common.h"
#include "controller.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum chiaki_gyro_aim_activation_t
{
	CHIAKI_GYRO_AIM_OFF = 0,
	CHIAKI_GYRO_AIM_ALWAYS = 1,
	CHIAKI_GYRO_AIM_WHILE_L2 = 2,
	CHIAKI_GYRO_AIM_WHILE_L1 = 3
} ChiakiGyroAimActivation;

/**
 * Turns controller rotation into right stick movement, for games without gyro aiming of their own.
 */
typedef struct chiaki_gyro_aim_t
{
	ChiakiGyroAimActivation activation;
	/** Above 0, 1.0 gives full stick at 120 degrees per second */
	float sensitivity;
	/** Smallest stick deflection the gyro produces, 0 to 1, to get past the game's own deadzone */
	float anti_deadzone;
	bool invert_y;
} ChiakiGyroAim;

CHIAKI_EXPORT void chiaki_gyro_aim_init(ChiakiGyroAim *aim);

/**
 * Adds the gyro's contribution to the right stick of state.
 * Expects gyro in rad/s and accel in g, in the controller frame (x right, y up, z towards the player).
 * Call it once on the state about to be sent, after all inputs are merged into it:
 * applying it twice adds the gyro twice.
 */
CHIAKI_EXPORT void chiaki_gyro_aim_apply(const ChiakiGyroAim *aim, ChiakiControllerState *state);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_GYROAIM_H
