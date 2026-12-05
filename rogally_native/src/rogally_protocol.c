// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <rogally_protocol.h>
#include <math.h>

static const float DEG_TO_RAD = 0.017453292519943295f;

static bool is_valid_float(double v) {
    return !isnan(v) && !isinf(v);
}

bool rogally_protocol_accel(double ax, double ay, double az,
                            RogallyProtocolMotion *motion)
{
    if (!motion || !is_valid_float(ax) || !is_valid_float(ay) || !is_valid_float(az))
        return false;

    motion->accel_x = (float)ax;
    motion->accel_y = (float)ay;
    motion->accel_z = (float)az;
    motion->gyro_x = 0.0f;
    motion->gyro_y = 0.0f;
    motion->gyro_z = 0.0f;
    return true;
}

bool rogally_protocol_gyro(double gx, double gy, double gz,
                           RogallyProtocolMotion *motion)
{
    if (!motion || !is_valid_float(gx) || !is_valid_float(gy) || !is_valid_float(gz))
        return false;

    motion->gyro_x = (float)gx * DEG_TO_RAD;
    motion->gyro_y = (float)gy * DEG_TO_RAD;
    motion->gyro_z = (float)gz * DEG_TO_RAD;
    motion->accel_x = 0.0f;
    motion->accel_y = 0.0f;
    motion->accel_z = 0.0f;
    return true;
}

bool rogally_protocol_motion(double ax, double ay, double az,
                             double gx, double gy, double gz,
                             RogallyProtocolMotion *motion)
{
    if (!motion ||
        !is_valid_float(ax) || !is_valid_float(ay) || !is_valid_float(az) ||
        !is_valid_float(gx) || !is_valid_float(gy) || !is_valid_float(gz))
        return false;

    motion->accel_x = (float)ax;
    motion->accel_y = (float)ay;
    motion->accel_z = (float)az;
    motion->gyro_x = (float)gx * DEG_TO_RAD;
    motion->gyro_y = (float)gy * DEG_TO_RAD;
    motion->gyro_z = (float)gz * DEG_TO_RAD;
    return true;
}