#include "os_code/applications/menu/menu_app.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/rShell/enviroment/env_vars.h"
#include "os_code/middle_layer/input/input_handler.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include <cstdio>

static const char* TAG = "menu";

/* 6x8 glyphs at size 2 are 16 px. The panel is 280 tall. Title, gap, and
   the hint line leave room for eight rows. */
static constexpr int k_rows = 8;
/* The error line stays up long enough to read, then the hint returns. */
static constexpr uint32_t k_error_ms = 2000;

static MenuApp* s_menu = nullptr;
static char s_pending[64];

void menu_fail(const char* msg)
{
    snprintf(s_pending, sizeof(s_pending), "%s", (msg && msg[0]) ? msg : "did not start");
    if (s_menu) s_menu->note_fail(s_pending);
}

MenuApp::MenuApp(const ApplicationConfig& cfg) : AppBase(cfg) {}

void MenuApp::note_fail(const char* msg)
{
    error = (msg && msg[0]) ? msg : "did not start";
    error_ms = (uint32_t)(esp_timer_get_time() / 1000);
    on_draw();
}

void MenuApp::rebuild()
{
    std::string keep;
    int i;
    if (selected >= 0 && selected < (int)names.size()) keep = names[(size_t)selected];
    names.clear();
    labels.clear();
    for (const auto& a : appManager::instance().list_registered_apps()) {
        if (a.name.empty() || a.name == "MenuApp") continue;
        names.push_back(a.name);
        labels.push_back(a.display_name.empty() ? a.name : a.display_name);
    }
    selected = 0;
    if (keep.empty()) return;
    for (i = 0; i < (int)names.size(); ++i) {
        if (names[(size_t)i] == keep) {
            selected = i;
            return;
        }
    }
}

void MenuApp::on_start()
{
    WindowCfg cfg;
    uint16_t w = v_env.screen_dim_w ? v_env.screen_dim_w : 240;
    uint16_t h = v_env.screen_dim_h ? v_env.screen_dim_h : 280;
    s_menu = this;
    cfg.Posx = 0;
    cfg.Posy = 0;
    cfg.Layer = 1;
    cfg.win_width = w;
    cfg.win_height = h;
    cfg.WrapText = true;
    cfg.ShowNameAtTopOfWindow = false;
    cfg.TextSizeMult = 1;
    cfg.BgColor = 0x0021;
    cfg.WinTextColor = 0xFFFF;
    cfg.backgroundType = BgFillType::Solid;
    win = std::make_shared<Window>(cfg, "menu");
    WindowManager::getInstance().registerWindow(win);
    bind_main_window(win);
    rebuild();
    if (s_pending[0]) note_fail(s_pending);
    else on_draw();
}

void MenuApp::on_stop()
{
    if (s_menu == this) s_menu = nullptr;
    if (win) {
        WindowManager::getInstance().unregisterWindow(win);
        win.reset();
    }
}

void MenuApp::launch()
{
    std::string target;
    OpenAppResult opened;
    if (names.empty() || selected < 0 || selected >= (int)names.size()) return;
    target = names[(size_t)selected];
    opened = appManager::instance().open_app(target);
    if (opened) return;
    if (opened.status == AppOpStatus::NotFound) note_fail("not found");
    else note_fail("did not start");
}

void MenuApp::on_draw()
{
    std::string text;
    int n;
    int start;
    int i;
    uint32_t now;
    if (!win) return;
    rebuild();
    n = names.empty() ? 1 : (int)labels.size();
    if (selected >= n) selected = 0;
    start = 0;
    if (selected >= k_rows) start = selected - k_rows + 1;
    text = "<|size=2|><|color=0xFFFF|>apps<|n|>";
    if (names.empty()) {
        text += (selected == 0) ? "<|color=0xFDFC|>> (none)<|n|>" : "  (none)<|n|>";
    }
    for (i = start; i < (int)labels.size() && i < start + k_rows; ++i) {
        text += (i == selected) ? "<|color=0xFDFC|>> " : "<|color=0xFFFF|>  ";
        text += labels[(size_t)i];
        text += "<|n|>";
    }
    now = (uint32_t)(esp_timer_get_time() / 1000);
    text += "<|size=1|>";
    if (!error.empty() && (now - error_ms) < k_error_ms) {
        text += "<|color=0xF800|>";
        text += error;
    } else {
        if (!error.empty() && (now - error_ms) >= k_error_ms) {
            error.clear();
            s_pending[0] = 0;
        }
        text += "<|color=0xFDFC|>up/down  enter";
    }
    win->SetText(text);
    win->dirty = true;
}

void MenuApp::tick_app(uint32_t delta_ms)
{
    static uint32_t acc = 0;
    acc += delta_ms;
    if (acc < 200) return;
    acc = 0;
    on_draw();
}

void MenuApp::receive_event_input(const void* event)
{
    const InputEvent* ev;
    int n;
    if (!event || should_stop_) return;
    ev = static_cast<const InputEvent*>(event);
    if (ev->action != KeyAction::Tap) return;
    n = names.empty() ? 1 : (int)names.size();
    switch (ev->key) {
    case KEY_UP:
        selected = (selected + n - 1) % n;
        break;
    case KEY_DOWN:
        selected = (selected + 1) % n;
        break;
    case KEY_ENTER:
        launch();
        break;
    case KEY_BACK:
        return;
    default:
        return;
    }
    on_draw();
}

void register_menu()
{
    AppManifest m;
    m.name = "MenuApp";
    m.display_name = "Menu";
    m.description = "Lists the apps that are registered";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT);
    m.stack_size_bytes = 8192;
    m.priority = 5;
    m.tick_rate_hz = 5;
    m.is_system_app = true;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<MenuApp>(cfg);
    };
    appManager::instance().register_app(m);
}
