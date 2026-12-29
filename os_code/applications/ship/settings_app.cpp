#include "app_win.hpp"
#include "ble_link.h"
#include "wake_sub.h"
#include <cstdio>

/* The knobs that exist. Phone opens the link screen. Sleep is the
   bluetooth heartbeat. Awake holds the idle policy. Brightness is the
   stored level. The clock and the battery are only shown. */

static const int k_vis = 8;
static const int k_n = 7;
static const int k_bright[] = {25, 50, 75, 100};
static const int k_sleep[] = {5, 15, 30, 60};

class SettingsApp : public AppBase {
public:
    explicit SettingsApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* title = nullptr;
    ui_widget_t* list = nullptr;
    ui_widget_t* lab[k_vis] = {};
    char title_txt[16];
    char shown[k_vis][36];
    int sel = 0;
    int bright_i = 1;
    int sleep_i = 1;
    int awake = 0;
    int anchor_y = 0;
    int last_y = 0;
    int moved = 0;
    uint32_t acc = 0;

    void show();
    int activate();
    int row_at(int y) const;
};

void SettingsApp::show()
{
    const s_displayTime* t = &v_env.displayTime;
    int i;
    snprintf(title_txt, sizeof title_txt, "settings");
    snprintf(shown[0], sizeof shown[0], "phone");
    snprintf(shown[1], sizeof shown[1], "sleep %ds", k_sleep[sleep_i]);
    snprintf(shown[2], sizeof shown[2], "awake %s", awake ? "on" : "off");
    snprintf(shown[3], sizeof shown[3], "bright %d", k_bright[bright_i]);
    snprintf(shown[4], sizeof shown[4], "%02u:%02u", t->hh, t->mm);
    snprintf(shown[5], sizeof shown[5], "battery %u%%", (unsigned)v_env.batteryPercent);
    snprintf(shown[6], sizeof shown[6], "debug %s", v_env.debugMode ? "on" : "off");
    shown[7][0] = 0;
    for (i = 0; i < k_vis; i++)
        if (lab[i]) lab[i]->text = shown[i];
    if (title) title->text = title_txt;
    if (list) list->value = sel;
    if (win) win->dirty = true;
}

int SettingsApp::activate()
{
    if (sel == 0) {
        appManager::instance().close_current_and_open("PhoneApp");
        return 1;
    }
    if (sel == 1) {
        sleep_i = (sleep_i + 1) % 4;
        ble_link_set_sleep_window((uint8_t)k_sleep[sleep_i]);
    } else if (sel == 2) {
        awake = !awake;
        wake_request_stay(awake);
    } else if (sel == 3) {
        bright_i = (bright_i + 1) % 4;
        v_env.brightness = (uint8_t)k_bright[bright_i];
    } else if (sel == 6) {
        v_env.debugMode = !v_env.debugMode;
    }
    return 0;
}

int SettingsApp::row_at(int y) const
{
    int top = (win ? win->currentPhysY : 0) + 16;
    if (y < top) return -1;
    return (y - top) / 14;
}

void SettingsApp::on_start()
{
    ui_widget_t* box;
    int w, i, b;
    win = ship_open(this, "settings", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
    b = v_env.brightness;
    bright_i = 0;
    for (i = 0; i < 4; i++)
        if (k_bright[i] <= b) bright_i = i;
    box = ui_w_box(nullptr, w, win->Currentcfg.win_height);
    title = ui_w_label(box, title_txt);
    ship_label(title, 2, 0, w - 4, 14);
    list = ui_w_list(box, k_vis);
    if (list) {
        list->x = 0;
        list->y = 16;
        list->w = (int16_t)w;
        list->h = (int16_t)(k_vis * 14);
    }
    for (i = 0; i < k_vis; i++) lab[i] = ui_w_label(list, shown[i]);
    win->root = box;
    update_display_time(&v_env.displayTime);
    show();
}

void SettingsApp::on_stop()
{
    title = nullptr;
    list = nullptr;
    ship_close(win);
}

void SettingsApp::tick_app(uint32_t dt)
{
    acc += dt;
    if (acc < 1000) return;
    acc = 0;
    update_display_time(&v_env.displayTime);
    show();
}

void SettingsApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev) return;
    if (ev->source_device_type == HIDInputDeviceType::Mouse && ev->key == 0) {
        if (ev->action == KeyAction::Tap) {
            anchor_y = ev->y;
            last_y = ev->y;
            moved = 0;
            return;
        }
        if (ev->action == KeyAction::PositionDelta) {
            if (ev->y - last_y > 6 || last_y - ev->y > 6) moved = 1;
            last_y = ev->y;
            return;
        }
        if (ev->action == KeyAction::Release) {
            int row;
            if (moved) return;
            if (ev->y - anchor_y > 12 || anchor_y - ev->y > 12) return;
            row = row_at(ev->y);
            if (row < 0 || row >= k_n) return;
            sel = row;
            if (activate()) return;
            show();
            return;
        }
    }
    if (ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP) sel = (sel + k_n - 1) % k_n;
    else if (ev->key == KEY_DOWN) sel = (sel + 1) % k_n;
    else if (ev->key == KEY_ENTER) {
        if (activate()) return;
    } else return;
    show();
}

void register_settings()
{
    AppManifest m;
    m.name = "SettingsApp";
    m.display_name = "Settings";
    m.description = "Phone, sleep, brightness, clock";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 2;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<SettingsApp>(cfg);
    };
    appManager::instance().register_app(m);
}
