#pragma once
/* The launcher. The rows are the app registry, which is the packages
   admitted from /sdcard/apps plus any firmware app that registered.
   There is no hardcoded app name. */
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include <memory>
#include <string>
#include <vector>

class Window;

class MenuApp : public AppBase {
public:
    explicit MenuApp(const ApplicationConfig& cfg);
    void tick_app(uint32_t delta_ms) override;
    void receive_event_input(const void* event) override;
    void on_draw() override;
    void on_start() override;
    void on_stop() override;

    void note_fail(const char* msg);

private:
    std::shared_ptr<Window> win;
    std::vector<std::string> names;
    std::vector<std::string> labels;
    int selected = 0;
    std::string error;
    uint32_t error_ms = 0;

    void rebuild();
    void launch();
};

void register_menu();
/* Shown on the menu if it is running. A failed /app open uses this. */
void menu_fail(const char* msg);
