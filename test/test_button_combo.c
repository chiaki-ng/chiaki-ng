// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>
#include <chiaki/controller.h>

#include "buttoncombo.h"

static MunitResult test_button_combo_mask(const MunitParameter params[], void *user_data)
{
	uint64_t mask = 0;
	mask = chiaki_button_combo_add_button(mask, CHIAKI_CONTROLLER_BUTTON_CROSS);
	mask = chiaki_button_combo_add_button(mask, CHIAKI_CONTROLLER_BUTTON_MOON);
	mask = chiaki_button_combo_add_button(mask, CHIAKI_CONTROLLER_BUTTON_BOX);

	munit_assert_uint64(mask, ==,
			CHIAKI_CONTROLLER_BUTTON_CROSS |
			CHIAKI_CONTROLLER_BUTTON_MOON |
			CHIAKI_CONTROLLER_BUTTON_BOX);
	return MUNIT_OK;
}

static MunitResult test_button_combo_requires_all_buttons(const MunitParameter params[], void *user_data)
{
	const uint64_t mask = CHIAKI_CONTROLLER_BUTTON_CROSS | CHIAKI_CONTROLLER_BUTTON_BOX;
	const uint64_t emit = CHIAKI_CONTROLLER_BUTTON_PS;
	uint64_t result = UINT64_C(0xdeadbeef);

	munit_assert_false(chiaki_button_combo_apply(CHIAKI_CONTROLLER_BUTTON_CROSS, mask, emit, &result));
	munit_assert_uint64(result, ==, UINT64_C(0xdeadbeef));

	munit_assert_true(chiaki_button_combo_apply(mask, mask, emit, &result));
	munit_assert_uint64(result, ==, emit);

	const uint64_t other_button = CHIAKI_CONTROLLER_BUTTON_MOON;
	munit_assert_true(chiaki_button_combo_apply(mask | other_button, mask, emit, &result));
	munit_assert_uint64(result, ==, other_button | emit);
	return MUNIT_OK;
}

static MunitResult test_button_combo_requires_configuration(const MunitParameter params[], void *user_data)
{
	uint64_t result = 0;

	munit_assert_false(chiaki_button_combo_apply(CHIAKI_CONTROLLER_BUTTON_CROSS, 0,
			CHIAKI_CONTROLLER_BUTTON_PS, &result));
	munit_assert_false(chiaki_button_combo_apply(CHIAKI_CONTROLLER_BUTTON_CROSS,
			CHIAKI_CONTROLLER_BUTTON_CROSS, 0, &result));
	return MUNIT_OK;
}

static MunitResult test_button_combo_includes_trigger_buttons(const MunitParameter params[], void *user_data)
{
	const uint64_t l2_mask = CHIAKI_CONTROLLER_ANALOG_BUTTON_L2;
	const uint64_t r2_mask = CHIAKI_CONTROLLER_ANALOG_BUTTON_R2;

	munit_assert_uint64(chiaki_button_combo_input_mask(0, 11, 0), ==, l2_mask);
	munit_assert_uint64(chiaki_button_combo_input_mask(0, 0, 11), ==, r2_mask);
	munit_assert_uint64(chiaki_button_combo_input_mask(CHIAKI_CONTROLLER_BUTTON_CROSS, 10, 10), ==,
			CHIAKI_CONTROLLER_BUTTON_CROSS);
	return MUNIT_OK;
}

static MunitResult test_button_combo_buffers_inputs_until_match_or_release(
		const MunitParameter params[], void *user_data)
{
	const uint64_t mask = CHIAKI_CONTROLLER_BUTTON_SHARE | CHIAKI_CONTROLLER_BUTTON_OPTIONS;
	const uint64_t masks[] = { mask };
	const uint64_t emitted[] = { CHIAKI_CONTROLLER_BUTTON_PS };
	uint64_t pending = 0;
	uint64_t consumed = 0;

	ChiakiButtonComboUpdateResult update = chiaki_button_combo_update(
			CHIAKI_CONTROLLER_BUTTON_SHARE, masks, emitted, 1, &pending, &consumed);
	munit_assert_uint64(update.outgoing_buttons, ==, 0);
	munit_assert_uint64(update.released_buttons, ==, 0);
	munit_assert_uint64(pending, ==, CHIAKI_CONTROLLER_BUTTON_SHARE);

	update = chiaki_button_combo_update(mask, masks, emitted, 1, &pending, &consumed);
	munit_assert_uint64(update.outgoing_buttons, ==, CHIAKI_CONTROLLER_BUTTON_PS);
	munit_assert_uint64(update.fired_inputs, ==, mask);
	munit_assert_uint64(pending, ==, 0);
	munit_assert_uint64(consumed, ==, mask);

	update = chiaki_button_combo_update(CHIAKI_CONTROLLER_BUTTON_OPTIONS, masks, emitted, 1, &pending, &consumed);
	munit_assert_uint64(update.released_buttons, ==, 0);
	munit_assert_uint64(update.outgoing_buttons, ==, 0);

	pending = 0;
	consumed = 0;
	update = chiaki_button_combo_update(CHIAKI_CONTROLLER_BUTTON_SHARE, masks, emitted, 1, &pending, &consumed);
	munit_assert_uint64(update.outgoing_buttons, ==, 0);
	update = chiaki_button_combo_update(0, masks, emitted, 1, &pending, &consumed);
	munit_assert_uint64(update.released_buttons, ==, CHIAKI_CONTROLLER_BUTTON_SHARE);
	return MUNIT_OK;
}

MunitTest tests_button_combo[] = {
	{
		"/mask_uses_controller_bitflags",
		test_button_combo_mask,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/requires_all_buttons",
		test_button_combo_requires_all_buttons,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/requires_configuration",
		test_button_combo_requires_configuration,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/includes_trigger_buttons",
		test_button_combo_includes_trigger_buttons,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/buffers_inputs_until_match_or_release",
		test_button_combo_buffers_inputs_until_match_or_release,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
