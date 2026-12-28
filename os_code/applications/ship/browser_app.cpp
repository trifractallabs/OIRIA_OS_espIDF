#include "app_win.hpp"
#include "hardware/drivers/sd_card/fs/fs_http.h"
#include "esp_err.h"
#include <cstdio>

/* Fetches one bookmark to /sdcard/page.txt and shows the start of it.
   The old browser tried to turn HTML into a widget tree. This one shows
   the bytes. Left and right pick the bookmark. */

static const char* k_marks[] = {
    "http://example.com/",
    "https://example.com/",
};

class BrowserApp : public AppBase {
public:
    explicit BrowserApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t) override {}
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* body = nullptr;
    char text[280];
    int which = 0;

    void show(const char* msg);
    void fetch();
};

void BrowserApp::show(const char* msg)
{
    snprintf(text, sizeof text, "%s\n%s", k_marks[which], msg ? msg : "");
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void BrowserApp::fetch()
{
    FILE* f;
    size_t n;
    esp_err_t err = fs_http_get(k_marks[which], "/sdcard/page.txt");
    if (err != ESP_OK) {
        show(esp_err_to_name(err));
        return;
    }
    f = fopen("/sdcard/page.txt", "r");
    if (!f) {
        show("saved, cannot read");
        return;
    }
    n = fread(text, 1, 180, f);
    text[n] = 0;
    fclose(f);
    if (body) body->text = text;
    if (win) win->dirty = true;
}

void BrowserApp::on_start()
{
    ui_widget_t* box;
    win = ship_open(this, "browser", 2);
    box = ui_w_box(nullptr, win->Currentcfg.win_width, win->Currentcfg.win_height);
    body = ui_w_label(box, text);
    ship_label(body, 8, 16, 220, 220);
    win->root = box;
    show("enter fetches");
}

void BrowserApp::on_stop()
{
    body = nullptr;
    ship_close(win);
}

void BrowserApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    int n = (int)(sizeof k_marks / sizeof k_marks[0]);
    if (!ev || ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_RIGHT) which = (which + 1) % n;
    else if (ev->key == KEY_LEFT) which = (which + n - 1) % n;
    else if (ev->key == KEY_ENTER) {
        fetch();
        return;
    } else {
        return;
    }
    show("enter fetches");
}

void register_browser()
{
    AppManifest m;
    m.name = "BrowserApp";
    m.display_name = "Browser";
    m.description = "Fetch a bookmark and show the start";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT) |
                     static_cast<uint32_t>(AppCapability::USES_WIRELESS) |
                     static_cast<uint32_t>(AppCapability::USES_SD_CARD);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 1;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<BrowserApp>(cfg);
    };
    appManager::instance().register_app(m);
}
