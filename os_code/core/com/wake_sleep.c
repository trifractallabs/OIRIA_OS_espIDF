#include "wake_sub.h"
#include "idle.h"
#include "boot_kind.h"
#include "os_code/core/rShell/apps_sleep.h"
#include "os_code/core/com/ble_link.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"
#include "motion_svc.h"

#if __has_include("esp_wifi.h")
#include "esp_wifi.h"
#define WAKE_HAS_WIFI 1
#endif

static const char* TAG = "wake";

static int radio_up(void)
{
    if (ble_link_connected()) return 1;
#ifdef WAKE_HAS_WIFI
    wifi_mode_t mode = WIFI_MODE_NULL;
    if (esp_wifi_get_mode(&mode) == ESP_OK && mode != WIFI_MODE_NULL) return 1;
#endif
    return 0;
}

esp_err_t wake_sleep_if_idle(void)
{
    esp_err_t e;
    if (!wake_wants_sleep()) return ESP_ERR_INVALID_STATE;
    if (radio_up()) {
        ESP_LOGW(TAG, "radio is up, not sleeping");
        return ESP_ERR_INVALID_STATE;
    }
    /* Flash and PSRAM sit on VDD_SPI. Leave it on or the framebuffer is gone. */
    esp_sleep_pd_config(ESP_PD_DOMAIN_VDDSDIO, ESP_PD_OPTION_ON);
    esp_sleep_enable_timer_wakeup(5ULL * 60ULL * 1000000ULL);
#ifdef CONFIG_ULP_COPROC_ENABLED
    esp_sleep_enable_ulp_wakeup();
#endif
    esp_sleep_enable_gpio_wakeup();
    uart_set_wakeup_threshold(UART_NUM_0, 3);
    esp_sleep_enable_uart_wakeup(UART_NUM_0);
    /* LORA_DIO1 is still the panel pin. Not armed.
       Light sleep. Apps stay in RAM. Deep-sleep commit is not this path. */
    ESP_LOGI(TAG, "light sleep");
    esp_task_wdt_delete(NULL);
    apps_pause_sleepable(1);
    int parked = motion_sleep_enter() == ESP_OK;
    e = esp_light_sleep_start();
    if (parked) motion_sleep_leave();
    apps_pause_sleepable(0);
    esp_task_wdt_add(NULL);
    if (e == ESP_ERR_SLEEP_REJECT) {
        ESP_LOGW(TAG, "sleep rejected, a wake source is already active");
        idle_note();
    }
    return e;
}

void wake_service_return(void)
{
    wake_on_cpu_return();
    wake_sleep_if_idle();
}

void wake_after_light(void)
{
    boot_on_wake(1);
}
