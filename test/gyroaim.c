// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#define _USE_MATH_DEFINES

#include <munit.h>

#include <chiaki/gyroaim.h>

#include <math.h>
#include <stdlib.h>

#define DEG(d) ((float)((d) * M_PI / 180.0))
#define assert_near(v, expected) munit_assert_int(abs((int)(v) - (expected)), <=, 1)

static ChiakiGyroAim aim_always(void)
{
	ChiakiGyroAim aim;
	chiaki_gyro_aim_init(&aim);
	aim.activation = CHIAKI_GYRO_AIM_ALWAYS;
	aim.anti_deadzone = 0.0f;
	return aim;
}

/* Held flat, face buttons up. */
static ChiakiControllerState flat_state(float yaw_deg_s, float pitch_deg_s)
{
	ChiakiControllerState state;
	chiaki_controller_state_set_idle(&state);
	state.accel_x = 0.0f;
	state.accel_y = 1.0f;
	state.accel_z = 0.0f;
	state.gyro_x = DEG(pitch_deg_s);
	state.gyro_y = DEG(yaw_deg_s);
	state.gyro_z = 0.0f;
	return state;
}

static MunitResult test_defaults(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim;
	chiaki_gyro_aim_init(&aim);
	munit_assert_int(aim.activation, ==, CHIAKI_GYRO_AIM_OFF);
	munit_assert_float(aim.sensitivity, ==, 1.0f);
	munit_assert_float(aim.anti_deadzone, ==, 0.15f);
	munit_assert_false(aim.invert_y);
	return MUNIT_OK;
}

static MunitResult test_off_leaves_stick(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.activation = CHIAKI_GYRO_AIM_OFF;
	ChiakiControllerState state = flat_state(60.0f, 60.0f);
	state.right_x = 1234;
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 1234);
	munit_assert_int16(state.right_y, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_turn_left_moves_stick_left(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(60.0f, 0.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	// 60 of the 120 deg/s that give full stick
	assert_near(state.right_x, -16384);
	munit_assert_int16(state.right_y, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_tilt_up_moves_stick_up(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(0.0f, 60.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 0);
	assert_near(state.right_y, -16384);

	aim.invert_y = true;
	state = flat_state(0.0f, 60.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_y, 16384);
	return MUNIT_OK;
}

static MunitResult test_sensitivity(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.sensitivity = 2.0f;
	ChiakiControllerState state = flat_state(-30.0f, 0.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, 16384);
	return MUNIT_OK;
}

static MunitResult test_while_l2(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.activation = CHIAKI_GYRO_AIM_WHILE_L2;
	ChiakiControllerState state = flat_state(60.0f, 0.0f);
	state.l2_state = 15;
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 0);

	state.l2_state = 16;
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, -16384);
	state.right_x = 0;

	state.l2_state = 255;
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, -16384);
	return MUNIT_OK;
}

static MunitResult test_while_l1(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.activation = CHIAKI_GYRO_AIM_WHILE_L1;
	ChiakiControllerState state = flat_state(60.0f, 0.0f);
	state.l2_state = 255;
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 0);

	state.buttons = CHIAKI_CONTROLLER_BUTTON_L1;
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, -16384);
	return MUNIT_OK;
}

static MunitResult test_noise_is_ignored(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.anti_deadzone = 0.15f;
	ChiakiControllerState state = flat_state(0.6f, -0.6f);
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 0);
	munit_assert_int16(state.right_y, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_slow_turn_is_tightened(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(1.5f, 0.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	// half the tightening threshold counts half: 0.75 of 120 deg/s
	assert_near(state.right_x, -205);
	return MUNIT_OK;
}

static MunitResult test_tightening_includes_anti_deadzone(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.anti_deadzone = 0.15f;
	ChiakiControllerState state = flat_state(1.5f, 0.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	// (0.15 + 0.85 * 0.0125) * 0.5: hand tremor stays below the game's deadzone
	assert_near(state.right_x, -2632);
	return MUNIT_OK;
}

static MunitResult test_anti_deadzone(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	aim.anti_deadzone = 0.15f;
	ChiakiControllerState state = flat_state(12.0f, 0.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	// 0.15 + 0.85 * 0.1
	assert_near(state.right_x, -7700);

	// radial, not per axis: a diagonal keeps its direction
	state = flat_state(12.0f, 12.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, state.right_y);
	munit_assert_int16(state.right_x, >, -7700);
	return MUNIT_OK;
}

static MunitResult test_adds_to_stick_and_clamps(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(-60.0f, 0.0f);
	state.right_x = 10000;
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, 26384);

	state = flat_state(-240.0f, 0.0f);
	state.right_x = 30000;
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 32767);

	state = flat_state(240.0f, 0.0f);
	state.right_x = -30000;
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, -32768);
	return MUNIT_OK;
}

static MunitResult test_upright_yaw_follows_gravity(const MunitParameter params[], void *user)
{
	// A phone held up in front of the player: its z axis points up.
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state;
	chiaki_controller_state_set_idle(&state);
	state.accel_x = state.accel_y = 0.0f;
	state.accel_z = 1.0f;
	state.gyro_z = DEG(60.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, -16384);
	return MUNIT_OK;
}

static MunitResult test_without_accel_uses_local_yaw(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state;
	chiaki_controller_state_set_idle(&state);
	state.accel_x = state.accel_y = state.accel_z = 0.0f;
	state.gyro_y = DEG(60.0f);
	state.gyro_z = DEG(60.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, -16384);
	return MUNIT_OK;
}

static MunitResult test_tilted_yaw_is_relaxed(const MunitParameter params[], void *user)
{
	// Rolled 30 degrees, turning about the world's vertical.
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state;
	chiaki_controller_state_set_idle(&state);
	state.accel_x = 0.5f;
	state.accel_y = 0.866f;
	state.accel_z = 0.0f;
	state.gyro_x = DEG(30.0f);
	state.gyro_y = DEG(51.96f);
	chiaki_gyro_aim_apply(&aim, &state);
	// the relax factor lifts 45 deg/s of world yaw to the 51.96 of the y and z axes
	assert_near(state.right_x, -14188);
	return MUNIT_OK;
}

static MunitResult test_gravity_is_normalized(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(60.0f, 0.0f);
	state.accel_y = 0.6f;
	chiaki_gyro_aim_apply(&aim, &state);
	assert_near(state.right_x, -16384);
	return MUNIT_OK;
}

static MunitResult test_roll_is_not_yaw(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(0.0f, 0.0f);
	state.gyro_z = DEG(60.0f);
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 0);
	munit_assert_int16(state.right_y, ==, 0);
	return MUNIT_OK;
}

static MunitResult test_nan_is_ignored(const MunitParameter params[], void *user)
{
	ChiakiGyroAim aim = aim_always();
	ChiakiControllerState state = flat_state(0.0f, 0.0f);
	state.gyro_y = NAN;
	state.right_x = 1234;
	chiaki_gyro_aim_apply(&aim, &state);
	munit_assert_int16(state.right_x, ==, 1234);
	munit_assert_int16(state.right_y, ==, 0);
	return MUNIT_OK;
}

MunitTest tests_gyro_aim[] = {
	{ "/defaults", test_defaults, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/off_leaves_stick", test_off_leaves_stick, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/turn_left_moves_stick_left", test_turn_left_moves_stick_left, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/tilt_up_moves_stick_up", test_tilt_up_moves_stick_up, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/sensitivity", test_sensitivity, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/while_l2", test_while_l2, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/while_l1", test_while_l1, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/noise_is_ignored", test_noise_is_ignored, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/slow_turn_is_tightened", test_slow_turn_is_tightened, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/tightening_includes_anti_deadzone", test_tightening_includes_anti_deadzone, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/anti_deadzone", test_anti_deadzone, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/adds_to_stick_and_clamps", test_adds_to_stick_and_clamps, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/upright_yaw_follows_gravity", test_upright_yaw_follows_gravity, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/without_accel_uses_local_yaw", test_without_accel_uses_local_yaw, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/tilted_yaw_is_relaxed", test_tilted_yaw_is_relaxed, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/gravity_is_normalized", test_gravity_is_normalized, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/roll_is_not_yaw", test_roll_is_not_yaw, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/nan_is_ignored", test_nan_is_ignored, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
