#include "motion_svc.h"
#include "bma400_driver.h"
#include "i2c_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>
#include "freertos/semphr.h"

static SemaphoreHandle_t s_mu;
static int s_locked;
static TaskHandle_t s_owner;
static int s_hz = 25;
static int s_range_g = 2;
static volatile int s_period_ms = 40;

static uint8_t odr_for(int hz) {
    if (hz <= 12) return BMA400_ODR_12_5HZ;
    if (hz <= 25) return BMA400_ODR_25HZ;
    if (hz <= 50) return BMA400_ODR_50HZ;
    if (hz <= 100) return BMA400_ODR_100HZ;
    return BMA400_ODR_200HZ;
}
static uint8_t range_for(int g) {
    if (g <= 2) return BMA400_RANGE_2G;
    if (g <= 4) return BMA400_RANGE_4G;
    if (g <= 8) return BMA400_RANGE_8G;
    return BMA400_RANGE_16G;
}
static int period_for(int hz) {
    if (hz <= 12) return 80;
    if (hz <= 25) return 40;
    if (hz <= 50) return 20;
    if (hz <= 100) return 10;
    return 5;
}

/*
 * 25 Hz poll. Gravity is a slow average of the vector. The step signal
 * is the magnitude of (sample - gravity). A peak over 0.15 g, then a
 * drop, with at least 250 ms since the last step, counts as one.
 * 250 ms is 4 steps in one second. A sprint is about that. Faster is
 * the same foot counted twice.
 * Orientation is the axis with the largest gravity component.
 * Light sleep freezes this loop. The chip's counter covers that gap.
 */
static const char* TAG = "motion";
static bma400_dev_t s_dev;
static motion_snap_t s_snap;
static int s_run;
static volatile int s_hold;
static int s_parked;
static int s_chip_steps;
static uint32_t s_chip_mark;

/* 4 steps in one second. A sprint is about that. */
static const int STEP_MIN_GAP_MS = 250;

static float mag(float x, float y, float z) { return sqrtf(x*x + y*y + z*z); }

const char* motion_up_str(motion_up_t u) {
    switch (u) {
        case MOTION_UP_X: return "+x";
        case MOTION_UP_Y: return "+y";
        case MOTION_UP_Z: return "+z";
        case MOTION_UP_NEG_X: return "-x";
        case MOTION_UP_NEG_Y: return "-y";
        case MOTION_UP_NEG_Z: return "-z";
        default: return "?";
    }
}

static motion_up_t which_up(float x, float y, float z) {
    float ax = fabsf(x), ay = fabsf(y), az = fabsf(z);
    if (ax >= ay && ax >= az) return x >= 0 ? MOTION_UP_X : MOTION_UP_NEG_X;
    if (ay >= ax && ay >= az) return y >= 0 ? MOTION_UP_Y : MOTION_UP_NEG_Y;
    return z >= 0 ? MOTION_UP_Z : MOTION_UP_NEG_Z;
}

static void task(void* arg) {
    (void)arg;
    float gx = 0, gy = 0, gz = 1;
    float prev = 0;
    int rising = 0;
    TickType_t last_step = 0;
    while (s_run) {
        bma400_g_t g;
        if (s_hold) {
            vTaskDelay(pdMS_TO_TICKS(s_period_ms));
            continue;
        }
        if (bma400_read_g(&s_dev, &g) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(40));
            continue;
        }
        /* Slow gravity estimate. */
        gx = gx * 0.95f + g.x_g * 0.05f;
        gy = gy * 0.95f + g.y_g * 0.05f;
        gz = gz * 0.95f + g.z_g * 0.05f;
        float lx = g.x_g - gx, ly = g.y_g - gy, lz = g.z_g - gz;
        float lin = mag(lx, ly, lz);

        /* Peak with a refractory gap. */
        if (!rising && lin > 0.15f && prev < 0.15f) rising = 1;
        if (rising && lin < 0.08f) {
            TickType_t now = xTaskGetTickCount();
            if ((now - last_step) >= pdMS_TO_TICKS(STEP_MIN_GAP_MS)) {
                s_snap.steps++;
                last_step = now;
            }
            rising = 0;
        }
        prev = lin;

        s_snap.x_g = g.x_g; s_snap.y_g = g.y_g; s_snap.z_g = g.z_g;
        s_snap.lin_g = lin;
        s_snap.pitch_deg = atan2f(gx, sqrtf(gy*gy + gz*gz)) * (180.0f / 3.14159265f);
        s_snap.roll_deg = atan2f(gy, gz) * (180.0f / 3.14159265f);
        s_snap.up = which_up(gx, gy, gz);
        s_snap.moving = lin > 0.05f;
        vTaskDelay(pdMS_TO_TICKS(s_period_ms));
    }
    vTaskDelete(NULL);
}

esp_err_t motion_start(void) {
    if (s_run) return ESP_OK;
    i2c_master_bus_handle_t bus = i2c_bus_get();
    if (!bus) return ESP_ERR_NOT_FOUND;
    esp_err_t e = bma400_init(&s_dev, bus, GPIO_NUM_NC, GPIO_NUM_NC);
    if (e != ESP_OK) return e;
    bma400_configure(&s_dev, BMA400_RANGE_2G, BMA400_ODR_25HZ);
    bma400_set_mode(&s_dev, BMA400_STATE_NORMAL);
    memset(&s_snap, 0, sizeof(s_snap));
    s_run = 1;
    xTaskCreate(task, "motion", 3072, NULL, 3, NULL);
    if (bma400_step_counter_on(&s_dev) == ESP_OK) s_chip_steps = 1;
    else ESP_LOGW(TAG, "chip step counter off; light sleep will drop steps");
    ESP_LOGI(TAG, "started");
    return ESP_OK;
}

esp_err_t motion_sleep_enter(void)
{
    int wait_ms;
    esp_err_t err;
    if (!s_run || !s_chip_steps) return ESP_ERR_INVALID_STATE;
    if (s_parked) return ESP_OK;
    s_hold = 1;
    /* The poller may be inside one read. Wait it out before changing mode. */
    wait_ms = s_period_ms * 2;
    if (wait_ms < 40) wait_ms = 40;
    vTaskDelay(pdMS_TO_TICKS(wait_ms));
    err = bma400_step_count(&s_dev, &s_chip_mark);
    if (err != ESP_OK) {
        s_hold = 0;
        return err;
    }
    err = bma400_set_mode(&s_dev, BMA400_STATE_LOW_POWER);
    if (err != ESP_OK) {
        s_hold = 0;
        return err;
    }
    s_parked = 1;
    ESP_LOGI(TAG, "parked, chip steps %u", (unsigned)s_chip_mark);
    return ESP_OK;
}

esp_err_t motion_sleep_leave(void)
{
    uint32_t now = 0;
    uint32_t delta;
    esp_err_t err;
    if (!s_parked) return ESP_ERR_INVALID_STATE;
    err = bma400_step_count(&s_dev, &now);
    if (err == ESP_OK) {
        delta = (now - s_chip_mark) & 0x00FFFFFFu;
        s_snap.steps += delta;
        ESP_LOGI(TAG, "sleep added %u steps", (unsigned)delta);
    }
    bma400_set_mode(&s_dev, BMA400_STATE_NORMAL);
    s_parked = 0;
    s_hold = 0;
    return err;
}

void motion_get(motion_snap_t* out) { if (out) *out = s_snap; }
uint32_t motion_steps(void) { return s_snap.steps; }

esp_err_t motion_lock(void) {
    if (!s_mu) s_mu = xSemaphoreCreateMutex();
    if (xSemaphoreTake(s_mu, pdMS_TO_TICKS(200)) != pdTRUE) return ESP_ERR_TIMEOUT;
    s_locked = 1;
    s_owner = xTaskGetCurrentTaskHandle();
    return ESP_OK;
}
esp_err_t motion_unlock(void) {
    if (!s_locked) return ESP_OK;
    if (s_owner != xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    s_locked = 0;
    s_owner = NULL;
    if (s_mu) xSemaphoreGive(s_mu);
    return ESP_OK;
}
int motion_locked(void) { return s_locked; }

static esp_err_t apply(void) {
    uint8_t r = range_for(s_range_g);
    uint8_t o = odr_for(s_hz);
    esp_err_t e = bma400_configure(&s_dev, r, o);
    if (e != ESP_OK) return e;
    s_period_ms = period_for(s_hz);
    return bma400_set_mode(&s_dev, BMA400_STATE_NORMAL);
}

esp_err_t motion_set_rate(int hz) {
    if (s_locked && s_owner != xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    s_hz = hz;
    return apply();
}
esp_err_t motion_set_range(int range_g) {
    if (s_locked && s_owner != xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    s_range_g = range_g;
    return apply();
}
int motion_rate(void) { return s_hz; }
int motion_range(void) { return s_range_g; }
