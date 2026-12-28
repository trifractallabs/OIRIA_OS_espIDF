#include "app_win.hpp"
#include "siggen_play.h"
#include "hr_metrics.h"
#include "hr_live.h"
#include "ble_link.h"
#include "motion_svc.h"
#include "hardware/drivers/audio/audio.h"
#include "os_code/core/rs_vm/vm/rs_vm.hpp"
#include "os_code/core/rs_vm/vm/rs_vm_parse.hpp"
#include <cstdio>
#include <cstring>

/* Output on GPIO 35. GPIO 4 is the panel data pin, and the old default
   would have driven it. 35 is an unused pin on this board, and it is
   not an ADC, so the scope does not sample it. */

static const int k_sig_pin = 35;

class SigGenApp : public AppBase {
public:
    explicit SigGenApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char text[80];
    int wave = 0;
    uint32_t hz = 440;
    int on = 0;
    void apply();
    void show();
};

void SigGenApp::apply()
{
    if (ship_panel_pin(k_sig_pin)) {
        on = 0;
        return;
    }
    if (on) siggen_play(wave, hz, 50, k_sig_pin, 40);
    else siggen_play_stop();
}

void SigGenApp::show()
{
    static const char* names[] = { "sine", "square", "tri", "saw", "noise" };
    snprintf(text, sizeof text, "%s\n%lu Hz  pin %d\n%s",
             names[wave], (unsigned long)hz, k_sig_pin, on ? "on" : "off");
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void SigGenApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "siggen", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 16, 40, 200, 64);
    win->root = box;
    show();
}
void SigGenApp::on_stop()
{
    siggen_play_stop();
    body = nullptr;
    ship_close(win);
}
void SigGenApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP) hz = hz < 4000 ? hz * 2 : 4000;
    else if (ev->key == KEY_DOWN && hz > 55) hz /= 2;
    else if (ev->key == KEY_RIGHT) wave = (wave + 1) % 5;
    else if (ev->key == KEY_ENTER) {
        on = !on;
        apply();
    } else return;
    if (on && ev->key != KEY_ENTER) apply();
    show();
}

class ScopeApp : public AppBase {
public:
    explicit ScopeApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override { body = nullptr; ship_close(win); }
    void tick_app(uint32_t) override {}
    void receive_event_input(const void*) override {}
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
};

void ScopeApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "scope", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, "scope pin is the backlight\nnot sampled");
    ship_label(body, 12, 48, 210, 48);
    win->root = box;
    win->dirty = true;
}

class HealthApp : public AppBase {
public:
    explicit HealthApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    ui_widget_t* spark = nullptr;
    char text[80];
    int16_t samples[16];
    uint32_t acc = 0;
    int live = 0;
    void show();
};

void HealthApp::show()
{
    uint8_t bpm[16];
    uint8_t spo2 = 0;
    int n = hr_metrics_recent(bpm, 16, &spo2, nullptr);
    int i;
    for (i = 0; i < 16; i++) samples[i] = i < n ? bpm[i] : 0;
    snprintf(text, sizeof text, "%s\n%d bpm  spo2 %u\nlive %s",
             n ? "log" : "no samples", n ? bpm[n - 1] : 0, spo2,
             live ? hr_live_state_name(hr_live_state()) : "off");
    if (body) body->text = text;
    if (spark) {
        spark->samples = samples;
        spark->sample_n = 16;
    }
    if (win) win->dirty = true;
}

void HealthApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "health", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    spark = ui_w_create(UI_W_SPARK, box);
    ship_label(body, 12, 24, 210, 64);
    ship_label(spark, 12, 100, 200, 40);
    win->root = box;
    show();
}
void HealthApp::on_stop()
{
    if (live) hr_live_discard();
    body = nullptr;
    spark = nullptr;
    ship_close(win);
}
void HealthApp::tick_app(uint32_t dt)
{
    acc += dt;
    if (acc < 1000) return;
    acc = 0;
    show();
}
void HealthApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap || ev->key != KEY_ENTER) return;
    if (!live) {
        live = hr_live_start() == ESP_OK;
    } else {
        hr_live_stop();
        live = 0;
    }
    show();
}

class SettingsApp : public AppBase {
public:
    explicit SettingsApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override { body = nullptr; ship_close(win); }
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void*) override {}
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char text[120];
    uint32_t acc = 0;
    void show();
};

void SettingsApp::show()
{
    const s_displayTime* t = &v_env.displayTime;
    snprintf(text, sizeof text, "%02u:%02u:%02u\nlink %s\n%lu steps\nOiria",
             t->hh, t->mm, t->ss,
             ble_link_connected() ? "up" : "down",
             (unsigned long)motion_steps());
    if (body) body->text = text;
    if (win) win->dirty = true;
}
void SettingsApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "settings", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 16, 32, 200, 80);
    win->root = box;
    show();
}
void SettingsApp::tick_app(uint32_t dt)
{
    acc += dt;
    if (acc < 1000) return;
    acc = 0;
    update_display_time(&v_env.displayTime);
    show();
}

class KeyboardApp : public AppBase {
public:
    explicit KeyboardApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override { body = nullptr; ship_close(win); }
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char line[32];
    char shown[64];
    int at = 0;
    int pick = 0;
    void show();
};

void KeyboardApp::show()
{
    char ch = pick == 26 ? ' ' : (char)('a' + pick);
    snprintf(shown, sizeof shown, "%s\n[%c]", line, ch);
    if (body) body->text = shown;
    if (win) win->dirty = true;
}
void KeyboardApp::on_start()
{
    ui_widget_t* box;
    line[0] = 0;
    win = ship_open(this, "keys", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, line);
    ship_label(body, 12, 40, 210, 48);
    if (body) body->font = UI_FONT_16;
    win->root = box;
    show();
}
void KeyboardApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_RIGHT) pick = (pick + 1) % 27;
    else if (ev->key == KEY_LEFT) pick = (pick + 26) % 27;
    else if (ev->key == KEY_ENTER && at < 30) {
        line[at++] = pick == 26 ? ' ' : (char)('a' + pick);
        line[at] = 0;
    } else if (ev->key == KEY_BACK && at > 0) {
        line[--at] = 0;
    } else return;
    show();
}

class ToplethosApp : public AppBase {
public:
    explicit ToplethosApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    rsvm_t* vm = nullptr;
    char text[96];
    int which = 0;
    void run();
};

void ToplethosApp::run()
{
    static const char* src[] = {
        "print(1 + 2);",
        "print(\"oi\");",
    };
    rsvm_parse_err_t err;
    rsvm_status_t st;
    memset(&err, 0, sizeof err);
    rsvm_init(vm);
    st = rsvm_eval(vm, src[which], &err);
    if (st == RSVM_OK) snprintf(text, sizeof text, "ok\n%s", src[which]);
    else snprintf(text, sizeof text, "err %d\n%s", (int)st, err.message);
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void ToplethosApp::on_start()
{
    ui_widget_t* box;
    vm = new rsvm_t();
    win = ship_open(this, "toplethos", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 12, 36, 210, 64);
    win->root = box;
    run();
}
void ToplethosApp::on_stop()
{
    delete vm;
    vm = nullptr;
    body = nullptr;
    ship_close(win);
}
void ToplethosApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_RIGHT || ev->key == KEY_LEFT) which = 1 - which;
    else if (ev->key != KEY_ENTER) return;
    run();
}

class DuckyApp : public AppBase {
public:
    explicit DuckyApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override { body = nullptr; ship_close(win); }
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;
private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char text[64];
    void type_hi();
};

void DuckyApp::type_hi()
{
    const char* s = "hi";
    if (!is_usb_hid_enabled()) {
        snprintf(text, sizeof text, "usb hid is off");
        return;
    }
    for (int i = 0; s[i]; i++) {
        uint8_t code = (uint8_t)(0x04 + (s[i] - 'a'));
        hid_send_key(code, true);
        hid_send_key(code, false);
    }
    snprintf(text, sizeof text, "typed hi");
}

void DuckyApp::on_start()
{
    ui_widget_t* box;
    snprintf(text, sizeof text, "enter types hi");
    win = ship_open(this, "ducky", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 12, 48, 210, 32);
    win->root = box;
    win->dirty = true;
}
void DuckyApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap || ev->key != KEY_ENTER) return;
    type_hi();
    if (body) body->text = text;
    if (win) win->dirty = true;
}

static void reg_tool(const char* name, const char* title, const char* what,
                     uint32_t caps, const AppManifest::EntryPoint& make)
{
    AppManifest m;
    m.name = name;
    m.display_name = title;
    m.description = what;
    m.capabilities = caps;
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 2;
    m.create = make;
    appManager::instance().register_app(m);
}

void register_siggen()
{
    reg_tool("SigGenApp", "SigGen", "Tone on GPIO 35, not the panel",
             (uint32_t)AppCapability::NEEDS_WINDOW | (uint32_t)AppCapability::TAKES_INPUT |
             (uint32_t)AppCapability::RAW_GPIO_ACCESS,
             [](const ApplicationConfig& c) { return std::make_shared<SigGenApp>(c); });
}
void register_scope()
{
    reg_tool("ScopeApp", "Scope", "Does not sample the backlight",
             (uint32_t)AppCapability::NEEDS_WINDOW,
             [](const ApplicationConfig& c) { return std::make_shared<ScopeApp>(c); });
}
void register_health()
{
    reg_tool("HealthApp", "Health", "The heart log, and a live session",
             (uint32_t)AppCapability::NEEDS_WINDOW | (uint32_t)AppCapability::TAKES_INPUT |
             (uint32_t)AppCapability::USES_SENSOR,
             [](const ApplicationConfig& c) { return std::make_shared<HealthApp>(c); });
}
void register_settings()
{
    reg_tool("SettingsApp", "Settings", "Time, link, steps",
             (uint32_t)AppCapability::NEEDS_WINDOW,
             [](const ApplicationConfig& c) { return std::make_shared<SettingsApp>(c); });
}
void register_keyboard()
{
    reg_tool("KeyboardApp", "Keyboard", "Pick letters",
             (uint32_t)AppCapability::NEEDS_WINDOW | (uint32_t)AppCapability::TAKES_INPUT,
             [](const ApplicationConfig& c) { return std::make_shared<KeyboardApp>(c); });
}
void register_toplethos()
{
    reg_tool("ToplethosApp", "Toplethos", "Run one short line",
             (uint32_t)AppCapability::NEEDS_WINDOW | (uint32_t)AppCapability::TAKES_INPUT,
             [](const ApplicationConfig& c) { return std::make_shared<ToplethosApp>(c); });
}
void register_ducky()
{
    reg_tool("DuckyApp", "Ducky", "Types hi if USB HID is already on",
             (uint32_t)AppCapability::NEEDS_WINDOW | (uint32_t)AppCapability::TAKES_INPUT,
             [](const ApplicationConfig& c) { return std::make_shared<DuckyApp>(c); });
}
