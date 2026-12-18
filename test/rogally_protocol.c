// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <rogally_protocol.h>
#include <munit.h>
#include <math.h>

static MunitResult test_accel_passthrough(const MunitParameter params[], void *data) {
    RogallyProtocolMotion m = {};
    munit_assert_true(rogally_protocol_accel(1.0, -2.0, 9.81, &m));
    munit_assert_double_equal(m.accel_x, 1.0, 6);
    munit_assert_double_equal(m.accel_y, -2.0, 6);
    munit_assert_double_equal(m.accel_z, 9.81, 6);
    munit_assert_double_equal(m.gyro_x, 0.0, 6);
    munit_assert_double_equal(m.gyro_y, 0.0, 6);
    munit_assert_double_equal(m.gyro_z, 0.0, 6);
    return MUNIT_OK;
}

static MunitResult test_gyro_deg_to_rad(const MunitParameter params[], void *data) {
    RogallyProtocolMotion m = {};
    const double deg_to_rad = 0.017453292519943295;
    munit_assert_true(rogally_protocol_gyro(90.0, -180.0, 45.0, &m));
    munit_assert_double_equal(m.gyro_x, 90.0 * deg_to_rad, 6);
    munit_assert_double_equal(m.gyro_y, -180.0 * deg_to_rad, 6);
    munit_assert_double_equal(m.gyro_z, 45.0 * deg_to_rad, 6);
    munit_assert_double_equal(m.accel_x, 0.0, 6);
    munit_assert_double_equal(m.accel_y, 0.0, 6);
    munit_assert_double_equal(m.accel_z, 0.0, 6);
    return MUNIT_OK;
}

static MunitResult test_combined_motion(const MunitParameter params[], void *data) {
    RogallyProtocolMotion m = {};
    const double deg_to_rad = 0.017453292519943295;
    munit_assert_true(rogally_protocol_motion(0.5, -0.3, 9.8,
                                              30.0, -90.0, 15.0, &m));
    munit_assert_double_equal(m.accel_x, 0.5, 6);
    munit_assert_double_equal(m.accel_y, -0.3, 6);
    munit_assert_double_equal(m.accel_z, 9.8, 6);
    munit_assert_double_equal(m.gyro_x, 30.0 * deg_to_rad, 6);
    munit_assert_double_equal(m.gyro_y, -90.0 * deg_to_rad, 6);
    munit_assert_double_equal(m.gyro_z, 15.0 * deg_to_rad, 6);
    return MUNIT_OK;
}

static MunitResult test_nan_rejected(const MunitParameter params[], void *data) {
    RogallyProtocolMotion m = {};
    munit_assert_false(rogally_protocol_accel(NAN, 0, 0, &m));
    munit_assert_false(rogally_protocol_gyro(0, INFINITY, 0, &m));
    munit_assert_false(rogally_protocol_motion(0,0,0, NAN,0,0, &m));
    return MUNIT_OK;
}

MunitTest tests_rogally_protocol[] = {
    {"/accel/passthrough", test_accel_passthrough, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/gyro/deg-to-rad", test_gyro_deg_to_rad, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/motion/combined", test_combined_motion, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/invalid/nan-rejected", test_nan_rejected, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL}
};