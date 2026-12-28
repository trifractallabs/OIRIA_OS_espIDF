#include "app_win.hpp"
#include "motion_svc.h"
#include "hardware/drivers/audio/audio.h"
#include <cstdio>

/* Clock, stopwatch, and a countdown. The old watch also wrote the ULP
   alarm block. That block is not the clock this tree keeps. While this
   app is open, a match on the minute beeps once. */

enum { W_CLOCK = 0, W_SPLIT, W_COUNT, W_N };

class WatchApp : public AppBase {
public:
    explicit WatchApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* title = nullptr;
    ui_widget_t* body = nullptr;
    char title_txt[16];
    char body_txt[48];
    int mode = W_CLOCK;
    int running = 0;
    uint32_t acc = 0;
    uint32_t elapsed = 0;
    uint32_t left_ms = 5 * 60 * 1000;
    int alarm_min = -1;
    int beeped = -1;

    void show();
};

void WatchApp::show()
{
    const s_displayTime* t = &v_env.displayTime;
    const char* names[] = { "clock", "split", "timer" };
    unsigned sec, m, h;
    if (!win) return;
    snprintf(title_txt, sizeof title_txt, "%s", names[mode]);
    if (mode == W_CLOCK) {
        snprintf(body_txt, sizeof body_txt, "%02u:%02u:%02u\n%lu steps",
                 t->hh, t->mm, t->ss, (unsigned long)motion_steps());
    } else if (mode == W_SPLIT) {
        sec = elapsed / 1000;
        snprintf(body_txt, sizeof body_txt, "%02u:%02u.%u  %s",
                 sec / 60, sec % 60, (elapsed % 1000) / 100,
                 running ? "run" : "stop");
    } else {
        sec = left_ms / 1000;
        h = sec / 3600;
        m = (sec / 60) % 60;
        snprintf(body_txt, sizeof body_txt, "%02u:%02u:%02u  %s",
                 h, m, sec % 60, running ? "run" : "set");
    }
    if (title) title->text = title_txt;
    if (body) body->text = body_txt;
    win->dirty = true;
}

void WatchApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "watch", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    title = ui_w_label(box, title_txt);
    body = ui_w_label(box, body_txt);
    ship_label(title, 16, 24, 200, 16);
    ship_label(body, 16, 56, 200, 48);
    if (body) body->font = UI_FONT_16;
    win->root = box;
    show();
}

void WatchApp::on_stop()
{
    title = nullptr;
    body = nullptr;
    ship_close(win);
}

void WatchApp::tick_app(uint32_t dt)
{
    const s_displayTime* t = &v_env.displayTime;
    int minute;
    acc += dt;
    if (running && mode == W_SPLIT) elapsed += dt;
    if (running && mode == W_COUNT) {
        if (dt >= left_ms) {
            left_ms = 0;
            running = 0;
            audio_tone(880);
        } else {
            left_ms -= dt;
        }
    }
    minute = t->hh * 60 + t->mm;
    if (alarm_min >= 0 && minute == alarm_min && beeped != minute) {
        beeped = minute;
        audio_tone(660);
    }
    if (acc < 200) return;
    acc = 0;
    update_display_time(&v_env.displayTime);
    show();
}

void WatchApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP) {
        mode = (mode + 1) % W_N;
        running = 0;
    } else if (ev->key == KEY_ENTER) {
        running = !running;
    } else if (ev->key == KEY_DOWN) {
        if (mode == W_COUNT && !running) left_ms += 60 * 1000;
        if (mode == W_CLOCK) alarm_min = (alarm_min + 1) % (24 * 60);
    } else if (ev->key == KEY_LEFT) {
        if (mode == W_SPLIT) elapsed = 0;
        if (mode == W_COUNT) left_ms = 60 * 1000;
    } else {
        return;
    }
    show();
}

void register_watch()
{
    AppManifest m;
    m.name = "WatchApp";
    m.display_name = "Watch";
    m.description = "Clock, split, and countdown";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 5;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<WatchApp>(cfg);
    };
    appManager::instance().register_app(m);
}
