#include "host/oiria_host.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char* TAG = "oiria";
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task[oiria_host_limits_t::caller_tasks];
static AppBase* s_stack[oiria_host_limits_t::caller_tasks][oiria_host_limits_t::caller_depth];
static int s_depth[oiria_host_limits_t::caller_tasks];
static int s_skip[oiria_host_limits_t::caller_tasks];

static int slot_of(TaskHandle_t t, int create)
{
    int free_i = -1;
    for (int i = 0; i < oiria_host_limits_t::caller_tasks; ++i) {
        if (s_task[i] == t) return i;
        if (!s_task[i] && free_i < 0) free_i = i;
    }
    if (!create || free_i < 0) return -1;
    s_task[free_i] = t;
    s_depth[free_i] = 0;
    s_skip[free_i] = 0;
    return free_i;
}

extern "C" void oiria_caller_push(void* app)
{
    int failed = 0;
    if (!app) return;
    taskENTER_CRITICAL(&s_mux);
    int i = slot_of(xTaskGetCurrentTaskHandle(), 1);
    if (i < 0) failed = 1;
    else if (s_depth[i] >= oiria_host_limits_t::caller_depth) {
        s_skip[i]++;
        failed = 2;
    } else {
        s_stack[i][s_depth[i]++] = static_cast<AppBase*>(app);
    }
    taskEXIT_CRITICAL(&s_mux);
    if (failed == 1) ESP_LOGW(TAG, "caller table full");
    if (failed == 2) ESP_LOGW(TAG, "caller depth full");
}

extern "C" void oiria_caller_pop(void)
{
    taskENTER_CRITICAL(&s_mux);
    int i = slot_of(xTaskGetCurrentTaskHandle(), 0);
    if (i >= 0 && s_skip[i] > 0) s_skip[i]--;
    else if (i >= 0 && s_depth[i] > 0) s_depth[i]--;
    if (i >= 0 && s_depth[i] == 0 && s_skip[i] == 0) s_task[i] = nullptr;
    taskEXIT_CRITICAL(&s_mux);
}

namespace oiria {

AppBase* caller()
{
    AppBase* a = nullptr;
    taskENTER_CRITICAL(&s_mux);
    int i = slot_of(xTaskGetCurrentTaskHandle(), 0);
    if (i >= 0 && s_depth[i] > 0) a = s_stack[i][s_depth[i] - 1];
    taskEXIT_CRITICAL(&s_mux);
    return a;
}

int need(AppBase* app, AppCapability cap)
{
    if (!app) {
        ESP_LOGW(TAG, "call with no app");
        return 0;
    }
    return app->require_capability(cap, "oiria") ? 1 : 0;
}

}

extern "C" void oiria_host_release(void* app)
{
    AppBase* a = static_cast<AppBase*>(app);
    if (!a) return;
    oiria::release_window(a);
    oiria::drop_files(a);
    oiria::drop_input(a);
    oiria::drop_link(a);
}
