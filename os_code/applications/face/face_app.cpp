#include "os_code/applications/face/face_app.hpp"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "motion_svc.h"
#include <cstdio>

FaceApp::FaceApp(const ApplicationConfig& cfg) : AppBase(cfg)
{
    clock_txt[0] = 0;
    steps_txt[0] = 0;
}

void FaceApp::refresh()
{
    const s_displayTime* t = &v_env.displayTime;
    uint32_t n = motion_steps();
    if (!win || !win->root) return;
    snprintf(clock_txt, sizeof clock_txt, "%02u:%02u", t->hh, t->mm);
    snprintf(steps_txt, sizeof steps_txt, "%lu steps", (unsigned long)n);
    if (clock) clock->text = clock_txt;
    if (steps) steps->text = steps_txt;
    if (arc) {
        arc->maxv = 1000;
        arc->value = (int32_t)(n % 1000);
    }
    win->dirty = true;
}

void FaceApp::on_start()
{
    WindowCfg cfg;
    uint16_t w = v_env.screen_dim_w ? v_env.screen_dim_w : 240;
    uint16_t h = v_env.screen_dim_h ? v_env.screen_dim_h : 280;
    ui_widget_t* box;
    cfg.Posx = 0;
    cfg.Posy = 0;
    cfg.Layer = 2;
    cfg.win_width = w;
    cfg.win_height = h;
    cfg.ShowNameAtTopOfWindow = false;
    cfg.BgColor = 0x0000;
    cfg.WinTextColor = 0xFFFF;
    cfg.backgroundType = BgFillType::Solid;
    win = std::make_shared<Window>(cfg, "face");
    box = ui_w_box(nullptr, w, h);
    if (box) {
        box->style = ui_style_dark();
        clock = ui_w_label(box, clock_txt);
        steps = ui_w_label(box, steps_txt);
        arc = ui_w_arc(box, 0, 1000, 40);
        if (clock) {
            clock->font = UI_FONT_DIGITS;
            clock->x = 24;
            clock->y = 48;
            clock->w = 160;
            clock->h = 24;
        }
        if (steps) {
            steps->x = 24;
            steps->y = 88;
            steps->w = 160;
            steps->h = 16;
        }
        if (arc) {
            arc->x = 56;
            arc->y = 120;
        }
        ui_w_set_owner(box, win.get(), nullptr);
    }
    win->root = box;
    WindowManager::getInstance().registerWindow(win);
    bind_main_window(win);
    refresh();
}

void FaceApp::on_stop()
{
    clock = nullptr;
    steps = nullptr;
    arc = nullptr;
    if (win) {
        WindowManager::getInstance().unregisterWindow(win);
        win.reset();
    }
}

void FaceApp::tick_app(uint32_t delta_ms)
{
    acc += delta_ms;
    if (acc < 1000) return;
    acc = 0;
    update_display_time(&v_env.displayTime);
    refresh();
}

void register_face()
{
    AppManifest m;
    m.name = "FaceApp";
    m.display_name = "Face";
    m.description = "Clock and step count";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 1;
    m.is_system_app = true;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<FaceApp>(cfg);
    };
    appManager::instance().register_app(m);
}
