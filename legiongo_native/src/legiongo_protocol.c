// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <legiongo_protocol.h>

#define LEGIONGO_REPORT_ID 0x04
#define LEGIONGO_MOTION_TAG 0x74
#define LEGIONGO_MOTION_TAG_OFFSET 2
#define LEGIONGO_LEFT_DATA_BEGIN 35
#define LEGIONGO_LEFT_DATA_END 47
#define LEGIONGO_RIGHT_DATA_BEGIN 48
#define LEGIONGO_RIGHT_DATA_END 60
#define LEGIONGO_MIN_REPORT_SIZE LEGIONGO_RIGHT_DATA_END

/* High-quality report fields use signed big-endian samples. */
#define LEGIONGO_ACCEL_SCALE 0.00212f
#define LEGIONGO_GYRO_SCALE 0.001065f

static int16_t read_be_i16(const uint8_t *report, size_t offset)
{
    uint16_t value = (uint16_t)(((uint16_t)report[offset] << 8) |
                                (uint16_t)report[offset + 1]);
    if(value <= INT16_MAX)
        return (int16_t)value;
    return (int16_t)(-(int32_t)(UINT16_MAX - value) - 1);
}

static bool has_motion_data(const uint8_t *report, size_t begin, size_t end)
{
    for(size_t i = begin; i < end; i++)
    {
        if(report[i] != 0)
            return true;
    }
    return false;
}

bool legiongo_protocol_decode(const uint8_t *report, size_t report_size,
                              LegionGoProtocolMotion *motion)
{
    if(!report || !motion || report_size < LEGIONGO_MIN_REPORT_SIZE ||
       report[0] != LEGIONGO_REPORT_ID ||
       report[LEGIONGO_MOTION_TAG_OFFSET] != LEGIONGO_MOTION_TAG)
        return false;

    if(has_motion_data(report, LEGIONGO_RIGHT_DATA_BEGIN, LEGIONGO_RIGHT_DATA_END))
    {
        motion->accel_x = -read_be_i16(report, 50) * LEGIONGO_ACCEL_SCALE;
        motion->accel_y = -read_be_i16(report, 52) * LEGIONGO_ACCEL_SCALE;
        motion->accel_z = read_be_i16(report, 48) * LEGIONGO_ACCEL_SCALE;
        motion->gyro_x = -read_be_i16(report, 56) * LEGIONGO_GYRO_SCALE;
        motion->gyro_y = -read_be_i16(report, 58) * LEGIONGO_GYRO_SCALE;
        motion->gyro_z = read_be_i16(report, 54) * LEGIONGO_GYRO_SCALE;
        return true;
    }

    if(has_motion_data(report, LEGIONGO_LEFT_DATA_BEGIN, LEGIONGO_LEFT_DATA_END))
    {
        motion->accel_x = -read_be_i16(report, 35) * LEGIONGO_ACCEL_SCALE;
        motion->accel_y = -read_be_i16(report, 39) * LEGIONGO_ACCEL_SCALE;
        motion->accel_z = -read_be_i16(report, 37) * LEGIONGO_ACCEL_SCALE;
        motion->gyro_x = -read_be_i16(report, 41) * LEGIONGO_GYRO_SCALE;
        motion->gyro_y = -read_be_i16(report, 45) * LEGIONGO_GYRO_SCALE;
        motion->gyro_z = -read_be_i16(report, 43) * LEGIONGO_GYRO_SCALE;
        return true;
    }

    return false;
}
