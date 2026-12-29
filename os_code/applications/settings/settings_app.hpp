#pragma once
/* Settings. Its own app, the same split as the face and the menu.
   The rows are the fields in v_env, plus the phone link and the sleep
   window, which are not stored there. A row you can change takes enter.
   A row that is only a meter does not. */
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include "os_code/core/window_env/ui/ui_widget.h"
#include <memory>

class Window;

class SettingsApp : public AppBase {
public:
    explicit SettingsApp(const ApplicationConfig& cfg);
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* title = nullptr;
    ui_widget_t* list = nullptr;
    ui_widget_t* lab[12] = {};
    char title_txt[16];
    char shown[12][40];
    int sel = 0;
    int top = 0;
    int sleep_sec = 15;
    int awake = 0;
    int anchor_y = 0;
    int last_y = 0;
    int moved = 0;
    uint32_t acc = 0;

    void show();
    int bump(int dir);
    int row_at(int y) const;
};

void register_settings();
