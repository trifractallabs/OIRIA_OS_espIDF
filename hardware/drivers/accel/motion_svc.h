#pragma once
/*
 * Background motion service on the BMA400.
 * Why: steps, which way is up, tilt, and how hard you are moving
 * are one sample stream. Apps should not each poll the chip.
 * How: a task reads pose at 25 Hz. Steps are not counted here.
 * The chip counts them. This task reads that register once a second.
 * Light sleep freezes this task. The chip keeps counting, and
 * motion_sleep_leave reads the register again.
 */
#include "esp_err.h"
#include <stdint.h>

typedef enum {
    MOTION_UP_X = 0,
    MOTION_UP_Y,
    MOTION_UP_Z,
    MOTION_UP_NEG_X,
    MOTION_UP_NEG_Y,
    MOTION_UP_NEG_Z
} motion_up_t;

typedef struct {
    float x_g, y_g, z_g;     /* raw, includes gravity */
    float lin_g;             /* magnitude with gravity removed */
    float pitch_deg;         /* tilt forward/back */
    float roll_deg;          /* tilt left/right */
    motion_up_t up;          /* which way is up */
    uint32_t steps;
    int moving;              /* lin_g above a small threshold */
} motion_snap_t;

esp_err_t motion_start(void);
void      motion_get(motion_snap_t* out);
uint32_t  motion_steps(void);
const char* motion_up_str(motion_up_t u);

/* Park the poller and drop the chip to low-power. Its step counter
   stays on. motion_sleep_leave reads the new total and starts the poller. */
esp_err_t motion_sleep_enter(void);
esp_err_t motion_sleep_leave(void);

/* Lock holds the rate and range. A set while locked returns INVALID_STATE
   unless you hold the lock. Unlock releases it. */
esp_err_t motion_lock(void);
esp_err_t motion_unlock(void);
int       motion_locked(void);

/* hz: 12, 25, 50, 100, 200. range_g: 2, 4, 8, 16. */
esp_err_t motion_set_rate(int hz);
esp_err_t motion_set_range(int range_g);
int       motion_rate(void);
int       motion_range(void);
