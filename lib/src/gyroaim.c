// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#define _USE_MATH_DEFINES

#include <chiaki/gyroaim.h>

#include <math.h>

#define RAD_TO_DEG (180.0f / (float)M_PI)
#define FULL_STICK_DEG_S 120.0f
#define CUTOFF_DEG_S 1.0f
#define TIGHTENING_DEG_S 3.0f
#define L2_THRESHOLD 16
#define MIN_GRAVITY_G 0.5f
// Player space yaw, as described in Jibb Smart's "Player Space Gyro (and alternatives) explained"
// on gyrowiki.jibbsmart.com: lets a slightly rolled controller still turn at full speed.
#define YAW_RELAX_FACTOR 1.41f

CHIAKI_EXPORT void chiaki_gyro_aim_init(ChiakiGyroAim *aim)
{
	aim->activation = CHIAKI_GYRO_AIM_OFF;
	aim->sensitivity = 1.0f;
	aim->anti_deadzone = 0.15f;
	aim->invert_y = false;
}

static bool is_active(const ChiakiGyroAim *aim, const ChiakiControllerState *state)
{
	switch(aim->activation)
	{
		case CHIAKI_GYRO_AIM_ALWAYS:
			return true;
		case CHIAKI_GYRO_AIM_WHILE_L2:
			return state->l2_state >= L2_THRESHOLD;
		case CHIAKI_GYRO_AIM_WHILE_L1:
			return (state->buttons & CHIAKI_CONTROLLER_BUTTON_L1) != 0;
		default:
			return false;
	}
}

static float yaw_deg_s(const ChiakiControllerState *state)
{
	float gravity = sqrtf(state->accel_x * state->accel_x
			+ state->accel_y * state->accel_y
			+ state->accel_z * state->accel_z);
	if(gravity < MIN_GRAVITY_G)
		return state->gyro_y * RAD_TO_DEG;
	float world_yaw = (state->gyro_y * state->accel_y + state->gyro_z * state->accel_z) / gravity;
	float max_yaw = sqrtf(state->gyro_y * state->gyro_y + state->gyro_z * state->gyro_z);
	float yaw = fminf(fabsf(world_yaw) * YAW_RELAX_FACTOR, max_yaw);
	return copysignf(yaw, world_yaw) * RAD_TO_DEG;
}

static int16_t clamp_stick(float v)
{
	v = roundf(v);
	if(v > INT16_MAX)
		return INT16_MAX;
	if(v < INT16_MIN)
		return INT16_MIN;
	return (int16_t)v;
}

CHIAKI_EXPORT void chiaki_gyro_aim_apply(const ChiakiGyroAim *aim, ChiakiControllerState *state)
{
	if(!is_active(aim, state))
		return;

	// Turning left and tilting up are positive, stick left and up are negative.
	float x = -yaw_deg_s(state);
	float y = -state->gyro_x * RAD_TO_DEG;
	if(aim->invert_y)
		y = -y;

	float speed = sqrtf(x * x + y * y);
	if(!(speed >= CUTOFF_DEG_S)) // also catches NaN
		return;
	float deflection = speed * aim->sensitivity / FULL_STICK_DEG_S;
	float stick = aim->anti_deadzone + (1.0f - aim->anti_deadzone) * fminf(deflection, 1.0f);
	if(speed < TIGHTENING_DEG_S)
		stick *= speed / TIGHTENING_DEG_S;
	x *= stick / speed;
	y *= stick / speed;

	state->right_x = clamp_stick(state->right_x + x * INT16_MAX);
	state->right_y = clamp_stick(state->right_y + y * INT16_MAX);
}
