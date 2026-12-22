#include "host/oiria_host.hpp"
#include "os_code/middle_layer/input/input_handler.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* TAG = "oiria";
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

/* Same order as KeyAction. Index is the value a package passes.
   Unknown is not sent. Press is an alias of Tap, so it is not a slot. */
static const KeyAction k_action[] = {
    KeyAction::Tap,
    KeyAction::Hold,
    KeyAction::Release,
    KeyAction::Repeat,
    KeyAction::PositionDelta
};
static_assert(static_cast<int>(KeyAction::Tap) == 0, "tap");
static_assert(static_cast<int>(KeyAction::Hold) == 1, "hold");
static_assert(static_cast<int>(KeyAction::Release) == 2, "release");
static_assert(static_cast<int>(KeyAction::Repeat) == 3, "repeat");
static_assert(static_cast<int>(KeyAction::PositionDelta) == 4, "delta");
static_assert(static_cast<int>(KeyAction::Unknown) == 5, "unknown stays off the send table");
static_assert(sizeof(k_action) / sizeof(k_action[0]) == static_cast<size_t>(KeyAction::Unknown),
              "action table");

static AppBase* s_app[oiria_host_limits_t::input_slots];
static InputEvent s_ev[oiria_host_limits_t::input_slots];
static uint32_t s_seq[oiria_host_limits_t::input_slots];
static uint32_t s_seen[oiria_host_limits_t::input_slots];

namespace oiria {

void input_note(AppBase* app, const InputEvent& ev)
{
    int free_i = -1;
    int full = 0;
    if (!app) return;
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < oiria_host_limits_t::input_slots; ++i) {
        if (s_app[i] == app) {
            s_ev[i] = ev;
            s_seq[i]++;
            taskEXIT_CRITICAL(&s_mux);
            return;
        }
        if (!s_app[i] && free_i < 0) free_i = i;
    }
    if (free_i < 0) full = 1;
    else {
        s_app[free_i] = app;
        s_ev[free_i] = ev;
        s_seq[free_i] = 1;
        s_seen[free_i] = 0;
    }
    taskEXIT_CRITICAL(&s_mux);
    if (full) ESP_LOGW(TAG, "input table full");
}

void drop_input(AppBase* app)
{
    if (!app) return;
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < oiria_host_limits_t::input_slots; ++i) {
        if (s_app[i] != app) continue;
        s_app[i] = nullptr;
        s_seq[i] = 0;
        s_seen[i] = 0;
    }
    taskEXIT_CRITICAL(&s_mux);
}

}

extern "C" int oiria_input_poll(uint16_t* key, uint8_t* action, uint8_t* source, int32_t* delta)
{
    AppBase* a = oiria::caller();
    InputEvent ev;
    int found = 0;
    if (!a || !oiria::need(a, AppCapability::TAKES_INPUT)) return -1;
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < oiria_host_limits_t::input_slots; ++i) {
        if (s_app[i] != a) continue;
        if (s_seen[i] == s_seq[i]) break;
        ev = s_ev[i];
        s_seen[i] = s_seq[i];
        found = 1;
        break;
    }
    taskEXIT_CRITICAL(&s_mux);
    if (!found) return 0;
    if (key) *key = ev.key;
    if (action) *action = (uint8_t)ev.action;
    if (source) *source = (uint8_t)ev.source_device_type;
    if (delta) *delta = ev.delta;
    return 1;
}

extern "C" int oiria_input_send(uint16_t key, int action, int32_t delta)
{
    AppBase* a = oiria::caller();
    InputEvent ev;
    if (!a || !oiria::need(a, AppCapability::SENDS_INPUT)) return -1;
    if (action < 0 || action >= (int)(sizeof(k_action) / sizeof(k_action[0]))) {
        ESP_LOGE(TAG, "input action %d", action);
        return -1;
    }
    if (!ProcInputQueTarget) return -1;
    ev.key = key;
    ev.action = k_action[action];
    ev.delta = delta;
    ev.timestamp = (uint32_t)(esp_timer_get_time() / 1000);
    ev.source_device_type = HIDInputDeviceType::Virtual;
    ev.target = HIDTarget::toTask;
    if (xQueueSend(ProcInputQueTarget, &ev, 0) != pdTRUE) return -1;
    return 0;
}
