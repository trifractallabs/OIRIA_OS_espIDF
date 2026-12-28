#pragma once
/* Watch face. One window, one widget tree: a digit clock and a step count.
   The menu lists it because it registers. It is not hardcoded into the menu. */
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include "os_code/core/window_env/ui/ui_widget.h"
#include <memory>

class Window;

class FaceApp : public AppBase {
public:
    explicit FaceApp(const ApplicationConfig& cfg);
    void tick_app(uint32_t delta_ms) override;
    void on_start() override;
    void on_stop() override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* clock = nullptr;
    ui_widget_t* steps = nullptr;
    ui_widget_t* arc = nullptr;
    char clock_txt[8];
    char steps_txt[16];
    uint32_t acc = 0;

    void refresh();
};

void register_face();
