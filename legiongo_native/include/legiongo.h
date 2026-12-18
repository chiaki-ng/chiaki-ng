// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef _LEGIONGO_H
#define _LEGIONGO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

typedef struct legiongo_t LegionGo;

typedef enum {
    LEGIONGO_EVENT_MOTION,
    LEGIONGO_EVENT_CONNECTION,
    LEGIONGO_EVENT_ERROR
} LegionGoEventType;

typedef struct legiongo_motion_t {
    float accel_x, accel_y, accel_z;
    float gyro_x, gyro_y, gyro_z;
    uint64_t timestamp_us;
} LegionGoMotion;

typedef struct legiongo_event_t {
    LegionGoEventType type;
    union {
        LegionGoMotion motion;
        bool connected;
    };
} LegionGoEvent;

typedef void (*LegionGoEventCb)(LegionGoEvent *event, void *user);

LegionGo *legiongo_new(void);
void legiongo_free(LegionGo *legiongo);
void legiongo_read(LegionGo *legiongo, LegionGoEventCb cb, void *user);

#ifdef __cplusplus
}
#endif

#endif
