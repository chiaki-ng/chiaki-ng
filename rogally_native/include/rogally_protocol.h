// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef _ROGALLY_PROTOCOL_H
#define _ROGALLY_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float accel_x, accel_y, accel_z;  // m/s²
    float gyro_x, gyro_y, gyro_z;     // rad/s
} RogallyProtocolMotion;

/* Convert raw WinRT accelerometer reading (m/s²) to Chiaki motion struct.
 * Returns true on success. */
bool rogally_protocol_accel(double ax, double ay, double az,
                            RogallyProtocolMotion *motion);

/* Convert raw WinRT gyrometer reading (degrees/s) to Chiaki motion struct.
 * Returns true on success. */
bool rogally_protocol_gyro(double gx, double gy, double gz,
                           RogallyProtocolMotion *motion);

/* Combined: fill both accel and gyro at once. */
bool rogally_protocol_motion(double ax, double ay, double az,
                             double gx, double gy, double gz,
                             RogallyProtocolMotion *motion);

#ifdef __cplusplus
}
#endif

#endif