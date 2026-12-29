#include "os_code/core/com/idle.h"
#include "hardware/drivers/touch/cst816.h"
#include "esp_timer.h"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/window_env/Canvas.hpp"
#include "os_code/middle_layer/input/input_handler.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"

static int16_t px = -32, py = -32;
static int visible = 0;
static uint32_t last_ms = 0;
static int sent_touch = 0;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void to_app(int16_t x, int16_t y, KeyAction action, uint16_t key)
{
    InputEvent ev{};
    ev.timestamp = now_ms();
    ev.source_device_type = HIDInputDeviceType::Mouse;
    ev.action = action;
    ev.key = key;
    ev.x = x;
    ev.y = y;
    appManager::instance().route_input_to_focused(ev);
}

static std::shared_ptr<Window> first_win;
static uint16_t first_id = 0;
static uint32_t first_ms = 0;

void touch_interact_init(void)
{
    px = -32; py = -32; visible = 0;
    first_win.reset();
    first_id = 0;
    first_ms = 0;
    last_ms = 0;
    sent_touch = 0;
}

void touch_interact_point(int16_t x, int16_t y, int down)
{
    idle_note();
    if (!down) return;
    uint32_t t = now_ms();
    last_ms = t;
    visible = 1;
    px = x; py = y;

    std::shared_ptr<Window> win;
    uint16_t id = WindowManager::getInstance().hit_element(x, y, &win);

    /* Zone on the window's canvas maps to a key, mouse delta, or macro. */
    if (win && win->GetCanvas()) {
        int ox = 0, oy = 0, ww = 0, wh = 0;
        win->get_physical_bounds(ox, oy, ww, wh);
        int zi = win->GetCanvas()->ZoneAt(x - ox, y - oy);
        if (zi >= 0) {
            const InputZone* z = win->GetCanvas()->GetZone(zi);
            if (z) {
                InputEvent ev{};
                ev.timestamp = t;
                ev.source_device_type = HIDInputDeviceType::Mouse;
                if (z->kind == ZoneKind::Key) {
                    ev.key = z->key;
                    ev.action = KeyAction::Tap;
                } else if (z->kind == ZoneKind::Mouse) {
                    ev.action = KeyAction::PositionDelta;
                    ev.delta = z->dx;
                } else {
                    ev.key = z->macro_n ? z->macro[0] : 0;
                    ev.action = KeyAction::Tap;
                }
                if (ProcInputQueTarget)
                    xQueueSend(ProcInputQueTarget, &ev, 0);
                /* On-screen HID owns this point. Converted event goes to
                   the target focus. Raw XY is discarded. */
                if (appManager::instance().is_using_onscreen_hid()) {
                    sent_touch = 0;
                    appManager::instance().route_input_to_focused(ev);
                    first_win = win;
                    first_id = id;
                    first_ms = t;
                    return;
                }
            }
        }
    }

    /* Raw pointer path. Suppressed while an on-screen HID is active. */
    if (appManager::instance().is_using_onscreen_hid()) {
        sent_touch = 0;
        first_win = win;
        first_id = id;
        first_ms = t;
        return;
    }

    /* A slider or a field takes the point before a tap selects anything. */
    int took = WindowManager::getInstance().pointer_control(x, y, 1);
    if (!took && win && win->GetCanvas()) {
        int ox = 0, oy = 0, ww = 0, wh = 0;
        win->get_physical_bounds(ox, oy, ww, wh);
        took = win->GetCanvas()->ControlPoint(x - ox, y - oy, 1);
    }
    if (took) {
        sent_touch = 0;
        first_win = win;
        first_id = id;
        first_ms = t;
        return;
    }

    sent_touch = 1;
    to_app(x, y, KeyAction::Tap, 0);

    /* double tap on the same element */
    if (first_win && first_id && (t - first_ms) <= 500 && id && id == first_id && win == first_win) {
        if (win && win->window_highlighted) {
            WindowManager::getInstance().focus_widget(win, id);
        } else if (win) {
            WindowManager::getInstance().raise_to_front(win);
        }
        first_win.reset();
        first_id = 0;
        return;
    }

    /* single click: just reposition. non-focused panel comes forward */
    if (win && !win->window_highlighted) {
        WindowManager::getInstance().raise_to_front(win);
    }
    first_win = win;
    first_id = id;
    first_ms = t;
}

void touch_interact_drag(int16_t x, int16_t y)
{
    if (appManager::instance().is_using_onscreen_hid()) return;
    last_ms = now_ms();
    visible = 1;
    px = x;
    py = y;
    if (WindowManager::getInstance().pointer_control(x, y, 0)) return;
    if (sent_touch) to_app(x, y, KeyAction::PositionDelta, 0);
    std::shared_ptr<Window> win;
    WindowManager::getInstance().hit_element(x, y, &win);
    if (!win || !win->GetCanvas()) return;
    int ox = 0, oy = 0, ww = 0, wh = 0;
    win->get_physical_bounds(ox, oy, ww, wh);
    win->GetCanvas()->ControlPoint(x - ox, y - oy, 0);
}

void touch_interact_lift(void)
{
    if (!sent_touch) return;
    sent_touch = 0;
    to_app(px, py, KeyAction::Release, 0);
}

void touch_interact_gesture(int gesture, int16_t x, int16_t y)
{
    uint32_t t = now_ms();
    last_ms = t;
    visible = 1;
    const int step = 24;
    switch (gesture) {
        case CST816_GESTURE_SWIPE_UP:    py -= step; to_app(x, y, KeyAction::Tap, KEY_UP); break;
        case CST816_GESTURE_SWIPE_DOWN:  py += step; to_app(x, y, KeyAction::Tap, KEY_DOWN); break;
        case CST816_GESTURE_SWIPE_LEFT:  px -= step; to_app(x, y, KeyAction::Tap, KEY_LEFT); break;
        case CST816_GESTURE_SWIPE_RIGHT: px += step; to_app(x, y, KeyAction::Tap, KEY_RIGHT); break;
        case CST816_GESTURE_SINGLE:
            px = x; py = y;
            break;
        case CST816_GESTURE_DOUBLE: {
            px = x; py = y;
            std::shared_ptr<Window> win;
            uint16_t id = WindowManager::getInstance().hit_element(x, y, &win);
            if (win && win->window_highlighted && id)
                WindowManager::getInstance().focus_widget(win, id);
            else if (win) WindowManager::getInstance().raise_to_front(win);
            break;
        }
        case CST816_GESTURE_LONG: {
            px = x; py = y;
            InputEvent ev{};
            ev.timestamp = t;
            ev.source_device_type = HIDInputDeviceType::Mouse;
            ev.action = KeyAction::Hold;
            if (ProcInputQueTarget) xQueueSend(ProcInputQueTarget, &ev, 0);
            break;
        }
        default:
            return;
    }
    if (px < 0) px = 0;
    if (py < 0) py = 0;
}

void touch_interact_pointer(int16_t* x, int16_t* y, int* vis)
{
    uint32_t t = now_ms();
    if (visible && last_ms && (t - last_ms) > 8000) visible = 0;
    if (first_id && (t - first_ms) > 500) {
        first_win.reset();
        first_id = 0;
    }
    if (x) *x = px;
    if (y) *y = py;
    if (vis) *vis = visible;
}
