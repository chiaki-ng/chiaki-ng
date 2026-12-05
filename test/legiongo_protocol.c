// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <legiongo_protocol.h>
#include <munit.h>

static void write_be_i16(uint8_t *report, size_t offset, int16_t value)
{
    uint16_t raw = (uint16_t)value;
    report[offset] = (uint8_t)(raw >> 8);
    report[offset + 1] = (uint8_t)raw;
}

static MunitResult decode_right_controller(const MunitParameter params[], void *data)
{
    uint8_t report[64] = {0};
    LegionGoProtocolMotion motion;
    (void)params;
    (void)data;

    report[0] = 0x04;
    report[2] = 0x74;
    write_be_i16(report, 35, -1111);
    write_be_i16(report, 37, -2222);
    write_be_i16(report, 39, -3333);
    write_be_i16(report, 48, 1000);
    write_be_i16(report, 50, 2000);
    write_be_i16(report, 52, -3000);
    write_be_i16(report, 54, 400);
    write_be_i16(report, 56, 500);
    write_be_i16(report, 58, -600);

    munit_assert_true(legiongo_protocol_decode(report, sizeof(report), &motion));
    munit_assert_double_equal(-4.24, motion.accel_x, 4);
    munit_assert_double_equal(6.36, motion.accel_y, 4);
    munit_assert_double_equal(2.12, motion.accel_z, 4);
    munit_assert_double_equal(-0.5325, motion.gyro_x, 4);
    munit_assert_double_equal(0.639, motion.gyro_y, 4);
    munit_assert_double_equal(0.426, motion.gyro_z, 4);
    return MUNIT_OK;
}

static MunitResult decode_left_when_right_is_absent(const MunitParameter params[], void *data)
{
    uint8_t report[64] = {0};
    LegionGoProtocolMotion motion;
    (void)params;
    (void)data;

    report[0] = 0x04;
    report[2] = 0x74;
    write_be_i16(report, 35, 1000);
    write_be_i16(report, 37, 2000);
    write_be_i16(report, 39, -3000);
    write_be_i16(report, 41, 400);
    write_be_i16(report, 43, 500);
    write_be_i16(report, 45, -600);

    munit_assert_true(legiongo_protocol_decode(report, sizeof(report), &motion));
    munit_assert_double_equal(-2.12, motion.accel_x, 4);
    munit_assert_double_equal(6.36, motion.accel_y, 4);
    munit_assert_double_equal(-4.24, motion.accel_z, 4);
    munit_assert_double_equal(-0.426, motion.gyro_x, 4);
    munit_assert_double_equal(0.639, motion.gyro_y, 4);
    munit_assert_double_equal(-0.5325, motion.gyro_z, 4);
    return MUNIT_OK;
}

static MunitResult rejects_unknown_or_short_reports(const MunitParameter params[], void *data)
{
    uint8_t report[64] = {0};
    LegionGoProtocolMotion motion;
    (void)params;
    (void)data;

    report[0] = 0x04;
    report[2] = 0x74;
    munit_assert_false(legiongo_protocol_decode(report, 59, &motion));
    report[0] = 0x05;
    munit_assert_false(legiongo_protocol_decode(report, sizeof(report), &motion));
    report[0] = 0x04;
    report[2] = 0x00;
    munit_assert_false(legiongo_protocol_decode(report, sizeof(report), &motion));
    return MUNIT_OK;
}

MunitTest tests_legiongo_protocol[] = {
    {"/decode/right-controller", decode_right_controller, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/decode/left-fallback", decode_left_when_right_is_absent, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {"/decode/rejects-invalid", rejects_unknown_or_short_reports, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL},
    {NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL}
};
