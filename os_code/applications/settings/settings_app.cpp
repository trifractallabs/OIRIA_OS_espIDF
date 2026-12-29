#include "settings_app.hpp"
#include "os_code/applications/ship/app_win.hpp"
#include "os_code/core/com/os_conf.h"
#include "ble_link.h"
#include "wake_sub.h"
#include <cstddef>
#include <cstdio>
#include <cstring>

enum Ty : uint8_t {
    TY_PHONE, TY_SLEEP, TY_AWAKE,
    TY_BOOL, TY_U8, TY_U16, TY_U32, TY_I8, TY_FT,
    TY_CLOCK, TY_VOLT, TY_WIFI, TY_BLE, TY_POWER
};

struct Item {
    const char* label;
    Ty ty;
    uint16_t off;
    int16_t step;
    int16_t lo;
    int16_t hi;
    uint8_t ro;
};

#define OFF(f) ((uint16_t)offsetof(EnvConfig, f))

static const Item k_items[] = {
    {"phone",     TY_PHONE, 0, 0, 0, 0, 0},
    {"sleep",     TY_SLEEP, 0, 0, 0, 0, 0},
    {"awake",     TY_AWAKE, 0, 0, 0, 0, 0},
    {"bright",    TY_U8,  OFF(brightness), 16, 0, 255, 0},
    {"fps",       TY_U16, OFF(fpsTarget), 5, 5, 120, 0},
    {"frame",     TY_U16, OFF(framethrottle_target), 1, 1, 60, 0},
    {"throttle",  TY_BOOL, OFF(UseFrameThrottle), 0, 0, 0, 0},
    {"24h",       TY_BOOL, (uint16_t)(OFF(displayTime) + offsetof(s_displayTime, use24h_time)), 0, 0, 0, 0},
    {"gamma",     TY_FT,  OFF(screenGamma), 1, 5, 30, 0},
    {"cpu",       TY_U16, OFF(cpuMhzTarget), 40, 40, 240, 0},
    {"cpu min",   TY_U16, OFF(cpuMhzMin), 40, 40, 240, 0},
    {"cpu max",   TY_U16, OFF(cpuMhzMax), 40, 40, 240, 0},
    {"scale",     TY_BOOL, OFF(enableCpuScaling), 0, 0, 0, 0},
    {"overclock", TY_BOOL, OFF(overclockUnlocked), 0, 0, 0, 0},
    {"hr log",    TY_U16, OFF(hrStorageBytes), 0, 64, 1024, 0},
    {"charge",    TY_U8,  OFF(chargeEnabled), 1, 0, 1, 0},
    {"temp off",  TY_FT,  OFF(tempOffset), 5, -100, 100, 0},
    {"headless",  TY_BOOL, OFF(headless), 0, 0, 0, 0},
    {"debug",     TY_BOOL, OFF(debugMode), 0, 0, 0, 0},
    {"safe",      TY_BOOL, OFF(safeMode), 0, 0, 0, 0},
    {"factory",   TY_BOOL, OFF(factoryMode), 0, 0, 0, 0},
    {"clock",     TY_CLOCK, 0, 0, 0, 0, 1},
    {"battery",   TY_U8,  OFF(batteryPercent), 0, 0, 0, 1},
    {"charging",  TY_BOOL, OFF(charging), 0, 0, 0, 1},
    {"soc",       TY_I8,  OFF(chargeSoc), 0, 0, 0, 1},
    {"in V",      TY_VOLT, OFF(inputVoltage), 0, 0, 0, 1},
    {"sys V",     TY_VOLT, OFF(systemVoltage), 0, 0, 0, 1},
    {"cpu C",     TY_VOLT, OFF(cpuTemp), 0, 0, 0, 1},
    {"die C",     TY_VOLT, OFF(temperature), 0, 0, 0, 1},
    {"user C",    TY_VOLT, OFF(userTemperature), 0, 0, 0, 1},
    {"load",      TY_U8,  OFF(cpuLoadPercent), 0, 0, 0, 1},
    {"sd",        TY_BOOL, OFF(hasMicroSD), 0, 0, 0, 1},
    {"sd kB",     TY_U32, OFF(extStorageSizeKb), 0, 0, 0, 1},
    {"flash kB",  TY_U32, OFF(flashSizeKb), 0, 0, 0, 1},
    {"free kB",   TY_U32, OFF(freeSpaceKb), 0, 0, 0, 1},
    {"panel",     TY_U16, OFF(screen_dim_w), 0, 0, 0, 1},
    {"clamp",     TY_U16, OFF(clamped_screen_dim_w), 0, 0, 0, 1},
    {"boots",     TY_U32, OFF(bootCount), 0, 0, 0, 1},
    {"crash",     TY_U32, OFF(lastCrashCode), 0, 0, 0, 1},
    {"fw",        TY_U32, OFF(firmwareVersion), 0, 0, 0, 1},
    {"hid",       TY_U8,  OFF(CurrentHIDTarget), 0, 0, 0, 1},
    {"wifi",      TY_WIFI, 0, 0, 0, 0, 1},
    {"ble",       TY_BLE, 0, 0, 0, 0, 1},
    {"power",     TY_POWER, 0, 0, 0, 0, 1},
};

static const int k_n = (int)(sizeof k_items / sizeof k_items[0]);
static const int k_vis = 12;

static uint8_t* base()
{
    return (uint8_t*)&v_env;
}

static int hr_step(int dir)
{
    static const uint16_t tab[] = {64, 128, 256, 512, 1024};
    uint16_t* p = (uint16_t*)(base() + OFF(hrStorageBytes));
    int i = 0;
    int n = 5;
    for (i = 0; i < n; i++) if (*p <= tab[i]) break;
    if (i >= n) i = n - 1;
    i += dir;
    if (i < 0) i = 0;
    if (i >= n) i = n - 1;
    *p = tab[i];
    return 0;
}

static int add_int(uint8_t* p, int width, int dir, int step, int lo, int hi)
{
    int v = 0;
    if (width == 1) v = *p;
    else if (width == 2) v = *(uint16_t*)p;
    else v = (int)*(uint32_t*)p;
    v += dir * step;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    if (width == 1) *p = (uint8_t)v;
    else if (width == 2) *(uint16_t*)p = (uint16_t)v;
    else *(uint32_t*)p = (uint32_t)v;
    return 0;
}

SettingsApp::SettingsApp(const ApplicationConfig& cfg) : AppBase(cfg) {}

void SettingsApp::show()
{
    int i;
    update_display_time(&v_env.displayTime);
    if (sel < top) top = sel;
    if (sel >= top + k_vis) top = sel - k_vis + 1;
    if (top < 0) top = 0;
    snprintf(title_txt, sizeof title_txt, "settings");
    for (i = 0; i < k_vis; i++) {
        int src = top + i;
        const Item* it;
        uint8_t* p;
        shown[i][0] = 0;
        if (src >= k_n) {
            if (lab[i]) lab[i]->text = shown[i];
            continue;
        }
        it = &k_items[src];
        p = base() + it->off;
        switch (it->ty) {
        case TY_PHONE: snprintf(shown[i], 40, "phone"); break;
        case TY_SLEEP: snprintf(shown[i], 40, "sleep %ds", sleep_sec); break;
        case TY_AWAKE: snprintf(shown[i], 40, "awake %s", awake ? "on" : "off"); break;
        case TY_BOOL:  snprintf(shown[i], 40, "%s %s", it->label, (*p) ? "on" : "off"); break;
        case TY_U8:    snprintf(shown[i], 40, "%s %u", it->label, *p); break;
        case TY_I8:    snprintf(shown[i], 40, "%s %d", it->label, (int)*(int8_t*)p); break;
        case TY_U16:
            if (!strcmp(it->label, "panel"))
                snprintf(shown[i], 40, "panel %ux%u", v_env.screen_dim_w, v_env.screen_dim_h);
            else if (!strcmp(it->label, "clamp"))
                snprintf(shown[i], 40, "clamp %ux%u", v_env.clamped_screen_dim_w, v_env.clamped_screen_dim_h);
            else
                snprintf(shown[i], 40, "%s %u", it->label, *(uint16_t*)p);
            break;
        case TY_U32:
            if (!strcmp(it->label, "sd kB"))
                snprintf(shown[i], 40, "sd kB %ld", (long)*(int32_t*)p);
            else
                snprintf(shown[i], 40, "%s %lu", it->label, (unsigned long)*(uint32_t*)p);
            break;
        case TY_FT:    snprintf(shown[i], 40, "%s %.1f", it->label, (double)*(float*)p); break;
        case TY_VOLT:  snprintf(shown[i], 40, "%s %.1f", it->label, (double)*(float*)p); break;
        case TY_CLOCK:
            snprintf(shown[i], 40, "%02u:%02u:%02u",
                     v_env.displayTime.hh, v_env.displayTime.mm, v_env.displayTime.ss);
            break;
        case TY_WIFI:  snprintf(shown[i], 40, "wifi %d", g_wifi_credentials_count); break;
        case TY_BLE:   snprintf(shown[i], 40, "ble %d", g_ble_profiles_count); break;
        case TY_POWER: {
            const os_conf_extras_t* ex = os_conf_get();
            const char* name = "normal";
            if (ex && ex->power_mode == OS_POWER_DEEP_SLEEP) name = "deep";
            else if (ex && ex->power_mode == OS_POWER_STAY_AWAKE) name = "stay";
            snprintf(shown[i], 40, "power %s", name);
            break;
        }
        }
        if (lab[i]) lab[i]->text = shown[i];
    }
    if (title) title->text = title_txt;
    if (list) list->value = sel - top;
    if (win) win->dirty = true;
}

int SettingsApp::bump(int dir)
{
    const Item* it;
    uint8_t* p;
    if (sel < 0 || sel >= k_n) return 0;
    it = &k_items[sel];
    if (it->ro) return 0;
    p = base() + it->off;
    if (it->ty == TY_PHONE) {
        appManager::instance().close_current_and_open("PhoneApp");
        return 1;
    }
    if (it->ty == TY_SLEEP) {
        sleep_sec += dir * 5;
        if (sleep_sec < 5) sleep_sec = 5;
        if (sleep_sec > 60) sleep_sec = 60;
        ble_link_set_sleep_window((uint8_t)sleep_sec);
        return 0;
    }
    if (it->ty == TY_AWAKE) {
        awake = !awake;
        wake_request_stay(awake);
        return 0;
    }
    if (it->ty == TY_BOOL) {
        *p = *p ? 0 : 1;
        return 0;
    }
    if (it->ty == TY_FT) {
        float* f = (float*)p;
        int t = (int)(*f * 10.0f + (*f >= 0 ? 0.5f : -0.5f));
        t += dir * it->step;
        if (t < it->lo) t = it->lo;
        if (t > it->hi) t = it->hi;
        *f = (float)t / 10.0f;
        return 0;
    }
    if (!strcmp(it->label, "hr log")) {
        hr_step(dir);
        return 0;
    }
    if (it->ty == TY_U8) add_int(p, 1, dir, it->step, it->lo, it->hi);
    else if (it->ty == TY_U16) {
        add_int(p, 2, dir, it->step, it->lo, it->hi);
        if (!strcmp(it->label, "cpu") || !strcmp(it->label, "cpu min") || !strcmp(it->label, "cpu max"))
            os_conf_apply_power();
    }
    return 0;
}

int SettingsApp::row_at(int y) const
{
    int origin = (win ? win->currentPhysY : 0) + 16;
    if (y < origin) return -1;
    return top + (y - origin) / 14;
}

void SettingsApp::on_start()
{
    ui_widget_t* box;
    int w, i;
    win = ship_open(this, "settings", 2);
    w = win->Currentcfg.win_width ? win->Currentcfg.win_width : 240;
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
    show();
}

void SettingsApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    int dir = 0;
    if (!ev) return;
    if (ev->source_device_type == HIDInputDeviceType::Mouse && ev->key == 0) {
        if (ev->action == KeyAction::Tap) {
            anchor_y = ev->y;
            last_y = ev->y;
            moved = 0;
            return;
        }
        if (ev->action == KeyAction::PositionDelta) {
            int dy = ev->y - last_y;
            last_y = ev->y;
            if (dy > 8 || dy < -8) moved = 1;
            if (dy <= -14 && sel + 1 < k_n) sel++;
            else if (dy >= 14 && sel > 0) sel--;
            show();
            return;
        }
        if (ev->action == KeyAction::Release) {
            int row;
            if (moved) return;
            if (ev->y - anchor_y > 12 || anchor_y - ev->y > 12) return;
            row = row_at(ev->y);
            if (row < 0 || row >= k_n) return;
            sel = row;
            if (bump(1)) return;
            show();
            return;
        }
    }
    if (ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP && sel > 0) sel--;
    else if (ev->key == KEY_DOWN && sel + 1 < k_n) sel++;
    else if (ev->key == KEY_RIGHT || ev->key == KEY_ENTER) dir = 1;
    else if (ev->key == KEY_LEFT) dir = -1;
    else return;
    if (dir && bump(dir)) return;
    show();
}

void register_settings()
{
    AppManifest m;
    m.name = "SettingsApp";
    m.display_name = "Settings";
    m.description = "The live config, and the meters next to it";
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
