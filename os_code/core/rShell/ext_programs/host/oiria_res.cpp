#include "host/oiria_host.hpp"
/* Syscall boundary. A package does not include the GPIO driver.
   claim_gpio checks RAW_GPIO_ACCESS. This is the write. */
#include "driver/gpio.h"
#include "ulp/wake_bits.h"
#include "esp_log.h"

static const char* TAG = "oiria";

extern "C" int oiria_gpio_write(int pin, int level)
{
    AppBase* a = oiria::caller();
    if (!a || pin < 0 || pin > oiria_host_limits_t::gpio_max) return -1;
    if (level != 0 && level != 1) return -1;
    if (!a->claim_gpio(pin)) return -1;
    return gpio_set_level((gpio_num_t)pin, level) == ESP_OK ? 0 : -1;
}

extern "C" int oiria_wake_subscribe(int reason)
{
    AppBase* a = oiria::caller();
    if (!a) return -1;
    if (reason <= WAKE_REASON_UNKNOWN || reason >= WAKE_REASON_COUNT) {
        ESP_LOGE(TAG, "wake reason %d", reason);
        return -1;
    }
    return a->subscribe_wake(reason) ? 0 : -1;
}

extern "C" int oiria_wireless(void)
{
    AppBase* a = oiria::caller();
    if (!a) return -1;
    return a->request_wireless("wireless") ? 0 : -1;
}
