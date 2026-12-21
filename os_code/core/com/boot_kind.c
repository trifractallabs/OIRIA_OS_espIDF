#include "boot_kind.h"
#include "wake_sub.h"
#include "idle.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "nvs.h"
#include "driver/gpio.h"
#include "hardware/wiring/wiring.h"
#include "hardware/drivers/devices_i2c/i2c_bus.h"
#include "hardware/drivers/accel/bma400_driver.h"
#include "hardware/drivers/heartMonitor/heartrate_sensor.h"
#include <string.h>

static const char* TAG = "boot_kind";

#define BOOT_APPS 8
#define BOOT_NAME 24
/* Not the rshell namespace. That one is the boot role. */
#define APPSLEEP_NS "appsleep"
#define APPSLEEP_KEY "list"

static RTC_DATA_ATTR uint8_t s_hibernate;
static RTC_DATA_ATTR uint8_t s_n;
static RTC_DATA_ATTR char s_names[BOOT_APPS][BOOT_NAME];
static wake_reason_t s_reason = WAKE_REASON_UNKNOWN;
static int s_from_light;

typedef struct {
    uint8_t hibernate;
    uint8_t n;
    char names[BOOT_APPS][BOOT_NAME];
} appsleep_rec_t;

static int read_rec(appsleep_rec_t* rec)
{
    nvs_handle_t h;
    size_t sz = sizeof(*rec);
    esp_err_t e;
    if (nvs_open(APPSLEEP_NS, NVS_READONLY, &h) != ESP_OK) return 0;
    e = nvs_get_blob(h, APPSLEEP_KEY, rec, &sz);
    nvs_close(h);
    if (e != ESP_OK || sz != sizeof(*rec)) return 0;
    if (rec->n > BOOT_APPS) rec->n = BOOT_APPS;
    return 1;
}

static void write_rec(const appsleep_rec_t* rec)
{
    nvs_handle_t h;
    if (nvs_open(APPSLEEP_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "appsleep nvs not opened");
        return;
    }
    if (nvs_set_blob(h, APPSLEEP_KEY, rec, sizeof(*rec)) != ESP_OK ||
        nvs_commit(h) != ESP_OK) {
        ESP_LOGW(TAG, "appsleep nvs not written");
    }
    nvs_close(h);
}

int boot_button_held(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << ENCODER0_SW_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    return gpio_get_level(ENCODER0_SW_PIN) == 0;
}

static int is_periodic(const wake_check_t* w)
{
    if (!w) return 0;
    if (w->reasons & (WAKE_MSG_BUTTON | WAKE_MSG_SHAKE | WAKE_MSG_ALARM | WAKE_MSG_POWER))
        return 0;
    if (w->primary == WAKE_REASON_PERIODIC || w->primary == WAKE_REASON_TIMER ||
        w->primary == WAKE_REASON_ULP)
        return 1;
    return (w->reasons & (WAKE_MSG_PERIODIC | WAKE_MSG_TIMER | WAKE_MSG_ULP)) != 0;
}

void boot_note_app(const char* name)
{
    if (!name || !name[0]) return;
    for (int i = 0; i < s_n; ++i) {
        if (strncmp(s_names[i], name, BOOT_NAME) == 0) return;
    }
    if (s_n >= BOOT_APPS) return;
    memset(s_names[s_n], 0, BOOT_NAME);
    strncpy(s_names[s_n], name, BOOT_NAME - 1);
    s_n++;
}

void boot_forget_app(const char* name)
{
    if (!name) return;
    for (int i = 0; i < s_n; ++i) {
        if (strncmp(s_names[i], name, BOOT_NAME) != 0) continue;
        if (i + 1 < s_n)
            memmove(s_names[i], s_names[i + 1], (size_t)(s_n - i - 1) * BOOT_NAME);
        s_n--;
        return;
    }
}

void boot_names_load(void)
{
    appsleep_rec_t rec;
    int i;
    /* Deep sleep kept the RTC copy. NVS is only for a power loss. */
    if (s_n != 0) return;
    if (!read_rec(&rec) || !rec.hibernate) return;
    s_hibernate = 1;
    for (i = 0; i < rec.n; ++i) boot_note_app(rec.names[i]);
}

void boot_names_commit(const char* const* names, int n, int hibernate)
{
    appsleep_rec_t rec;
    int i;
    memset(&rec, 0, sizeof(rec));
    rec.hibernate = hibernate ? 1 : 0;
    if (n < 0) n = 0;
    if (n > BOOT_APPS) n = BOOT_APPS;
    for (i = 0; i < n; ++i) {
        if (!names || !names[i] || !names[i][0]) continue;
        memset(rec.names[rec.n], 0, BOOT_NAME);
        strncpy(rec.names[rec.n], names[i], BOOT_NAME - 1);
        rec.n++;
    }
    write_rec(&rec);
    s_n = 0;
    memset(s_names, 0, sizeof(s_names));
    s_hibernate = rec.hibernate;
    /* Shutdown must not reopen, so the RTC list stays empty.
       Hibernate reopens, so the RTC list matches the NVS copy. */
    if (!hibernate) return;
    for (i = 0; i < rec.n; ++i) boot_note_app(rec.names[i]);
}

void boot_names_set_flag(int hibernate)
{
    appsleep_rec_t rec;
    if (!read_rec(&rec)) {
        memset(&rec, 0, sizeof(rec));
        rec.n = s_n;
        memcpy(rec.names, s_names, sizeof(rec.names));
    }
    rec.hibernate = hibernate ? 1 : 0;
    write_rec(&rec);
    s_hibernate = rec.hibernate;
}

void boot_mark_hibernate(void) { s_hibernate = 1; }
void boot_clear_hibernate(void)
{
    /* One-shot. Leaving the NVS flag set would reopen after a power loss. */
    s_hibernate = 0;
    boot_names_set_flag(0);
}

static void sensors_once(void)
{
    i2c_master_bus_handle_t bus = i2c_bus_get();
    bma400_dev_t bma;
    bma400_g_t g;
    memset(&bma, 0, sizeof(bma));
    if (!bus) {
        ESP_LOGW(TAG, "no i2c, sensors skipped");
        return;
    }
    if (bma400_init(&bma, bus, GPIO_NUM_NC, GPIO_NUM_NC) == ESP_OK &&
        bma400_set_mode(&bma, BMA400_STATE_LOW_POWER) == ESP_OK &&
        bma400_read_g(&bma, &g) == ESP_OK) {
        ESP_LOGI(TAG, "accel %.2f %.2f %.2f", g.x_g, g.y_g, g.z_g);
        bma400_set_mode(&bma, BMA400_STATE_SLEEP);
    }
    max30102_wake_sample();
}

static void sleep_deep_again(void)
{
    /* Do not commit here. Apps were not started, and an empty list
       would replace the names a real shutdown or hibernate stored. */
    esp_sleep_enable_timer_wakeup(5ULL * 60ULL * 1000000ULL);
#ifdef CONFIG_ULP_COPROC_ENABLED
    esp_sleep_enable_ulp_wakeup();
#endif
    esp_deep_sleep_start();
}

wake_reason_t boot_on_wake(int from_light)
{
    wake_check_t w;
    int held;
    int periodic;
    boot_names_load();
    w = boot_check_why_awake();
    held = boot_button_held();
    periodic = is_periodic(&w) && !held;
    s_from_light = from_light;
    s_reason = held && periodic ? WAKE_REASON_BUTTON_PUSH : w.primary;
    ESP_LOGI(TAG, "%s %s hibernate=%d apps=%u",
             wake_reason_name(s_reason), from_light ? "light" : "reset",
             s_hibernate, s_n);
    if (!from_light && periodic) {
        sensors_once();
        ESP_LOGI(TAG, "periodic: sensors done, state machine not entered");
        sleep_deep_again();
    } else if (from_light && periodic) {
        wake_dispatch_listeners(&w);
    } else if (from_light) {
        if (held) {
            idle_note();
            wake_request_stay(1);
        }
        wake_dispatch(&w);
    }
    return s_reason;
}

int boot_wants_restore(void)
{
    if (s_from_light || s_hibernate == 0) return 0;
    if (s_reason == WAKE_REASON_UNKNOWN || s_reason == WAKE_REASON_PERIODIC ||
        s_reason == WAKE_REASON_TIMER || s_reason == WAKE_REASON_ULP)
        return 0;
    return 1;
}

int boot_app_count(void) { return s_n; }

const char* boot_app_name(int i)
{
    if (i < 0 || i >= s_n) return "";
    return s_names[i];
}
