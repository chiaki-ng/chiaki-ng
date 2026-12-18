// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef _LEGIONGO_PROTOCOL_H
#define _LEGIONGO_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct legiongo_protocol_motion_t {
    float accel_x, accel_y, accel_z;
    float gyro_x, gyro_y, gyro_z;
} LegionGoProtocolMotion;

bool legiongo_protocol_decode(const uint8_t *report, size_t report_size,
                              LegionGoProtocolMotion *motion);

#ifdef __cplusplus
}
#endif

#endif
