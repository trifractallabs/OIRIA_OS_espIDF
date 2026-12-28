#pragma once
/* Shared window for the remade apps. The menu lists whoever registers.
   GPIO 1 is the backlight. GPIO 4 is the panel data pin. 10-13 are the
   panel bus. An app must not drive those. */
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "os_code/middle_layer/input/input_handler.hpp"

inline bool ship_panel_pin(int pin)
{
    return pin == 1 || pin == 4 || (pin >= 10 && pin <= 13);
}

inline std::shared_ptr<Window> ship_open(AppBase* app, const char* name, int layer)
{
    WindowCfg cfg;
    uint16_t w = v_env.screen_dim_w ? v_env.screen_dim_w : 240;
    uint16_t h = v_env.screen_dim_h ? v_env.screen_dim_h : 280;
    cfg.Posx = 0;
    cfg.Posy = 0;
    cfg.Layer = (uint8_t)layer;
    cfg.win_width = w;
    cfg.win_height = h;
    cfg.ShowNameAtTopOfWindow = false;
    cfg.BgColor = 0x0000;
    cfg.WinTextColor = 0xFFFF;
    cfg.backgroundType = BgFillType::Solid;
    auto win = std::make_shared<Window>(cfg, name);
    WindowManager::getInstance().registerWindow(win);
    app->bind_main_window(win);
    return win;
}

inline void ship_close(std::shared_ptr<Window>& win)
{
    if (!win) return;
    WindowManager::getInstance().unregisterWindow(win);
    win.reset();
}

inline void ship_label(ui_widget_t* w, int x, int y, int wid, int h)
{
    if (!w) return;
    w->x = (int16_t)x;
    w->y = (int16_t)y;
    w->w = (int16_t)wid;
    w->h = (int16_t)h;
}
