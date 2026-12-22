#include "host/oiria_host.hpp"
#include "host/enums_oiria_host.h"
#include "esp_log.h"
/* Syscall boundary. A package does not include these drivers.
   motion_svc.h is C. The extern "C" keeps the link from mangling it. */
extern "C" {
#include "hardware/drivers/accel/motion_svc.h"
}
#include "hardware/drivers/heartMonitor/hr_metrics.h"

static const char* TAG = "oiria";

static int read_motion(float* out, int n)
{
    motion_snap_t s;
    if (n < 4) return -1;
    motion_get(&s);
    out[0] = s.x_g;
    out[1] = s.y_g;
    out[2] = s.z_g;
    out[3] = (float)s.steps;
    return 4;
}

static int read_hr(float* out, int n)
{
    uint8_t bpm = 0, spo2 = 0;
    if (n < 2) return -1;
    hr_metrics_recent(&bpm, 1, &spo2, nullptr);
    out[0] = (float)bpm;
    out[1] = (float)spo2;
    return 2;
}

static int read_range(float* out, int n)
{
    if (n < 1) return -1;
    out[0] = (float)motion_range();
    return 1;
}

static int write_motion(int value)
{
    return motion_set_rate(value) == ESP_OK ? 0 : -1;
}

static int write_hr(int value)
{
    (void)value;
    ESP_LOGE(TAG, "heart rate has no write");
    return -1;
}

static int write_range(int value)
{
    return motion_set_range(value) == ESP_OK ? 0 : -1;
}

typedef int (*read_fn)(float* out, int n);
typedef int (*write_fn)(int value);

static const read_fn k_read[OIRIA_SENSOR_COUNT] = {
    read_motion,
    read_hr,
    read_range
};
static const write_fn k_write[OIRIA_SENSOR_COUNT] = {
    write_motion,
    write_hr,
    write_range
};
static_assert(sizeof(k_read) / sizeof(k_read[0]) == OIRIA_SENSOR_COUNT, "sensor read table");
static_assert(sizeof(k_write) / sizeof(k_write[0]) == OIRIA_SENSOR_COUNT, "sensor write table");

extern "C" int oiria_sensor_read(int id, float* out, int n)
{
    AppBase* a = oiria::caller();
    if (!a || !oiria::need(a, AppCapability::USES_SENSOR) || !out || n < 1) return -1;
    if (id < 0 || id >= OIRIA_SENSOR_COUNT) {
        ESP_LOGE(TAG, "sensor %d", id);
        return -1;
    }
    return k_read[id](out, n);
}

extern "C" int oiria_sensor_write(int id, int value)
{
    AppBase* a = oiria::caller();
    if (!a || !oiria::need(a, AppCapability::USES_SENSOR)) return -1;
    if (id < 0 || id >= OIRIA_SENSOR_COUNT) {
        ESP_LOGE(TAG, "sensor %d", id);
        return -1;
    }
    return k_write[id](value);
}
