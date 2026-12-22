#pragma once
/* Which sensor stream oiria_sensor_read / oiria_sensor_write select.
   This is not a second copy of the motion or heart-rate enums. */
typedef enum {
    OIRIA_SENSOR_MOTION = 0, /* read: x, y, z in g, then steps. write: rate in Hz */
    OIRIA_SENSOR_HR     = 1, /* read: bpm, then spo2. write is refused */
    OIRIA_SENSOR_RANGE  = 2, /* read: current range in g. write: range in g */
    OIRIA_SENSOR_COUNT
} oiria_sensor_t;
