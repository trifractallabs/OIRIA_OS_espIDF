#include "app_win.hpp"
#include "ble_link.h"
#include <cstdio>

/* The phone screen. Bluetooth is the watch link, already named Oiria.
   USB is the serial terminal on the cable. Enter opens the one selected. */

static const int k_vis = 6;

class PhoneApp : public AppBase {
public:
    explicit PhoneApp(const ApplicationConfig& cfg) : AppBase(cfg) {}
    void on_start() override;
    void on_stop() override;
    void tick_app(uint32_t dt) override;
    void receive_event_input(const void* event) override;

private:
    std::shared_ptr<Window> win;
    ui_widget_t* title = nullptr;
    ui_widget_t* list = nullptr;
    ui_widget_t* lab[k_vis] = {};
    char title_txt[24];
    char shown[k_vis][36];
    int sel = 0;
    int anchor_y = 0;
    int last_y = 0;
    int moved = 0;
    int ble_on = 0;
    int usb_on = 0;
    uint32_t acc = 0;

    void show();
    void open_sel();
    int row_at(int y) const;
};

void PhoneApp::show()
{
    const char* state = "pick bluetooth or usb";
    if (ble_link_connected()) state = "phone connected";
    else if (usb_on || appManager::instance().isConnectedToSerialMonitor)
        state = "usb terminal on";
    else if (ble_on) state = "look for Oiria";
    snprintf(title_txt, sizeof title_txt, "phone");
    snprintf(shown[0], sizeof shown[0], "bluetooth");
    snprintf(shown[1], sizeof shown[1], "usb terminal");
    snprintf(shown[2], sizeof shown[2], "%s", state);
    shown[3][0] = 0;
    shown[4][0] = 0;
    shown[5][0] = 0;
    for (int i = 0; i < k_vis; i++)
        if (lab[i]) lab[i]->text = shown[i];
    if (title) title->text = title_txt;
    if (list) list->value = sel;
    if (win) win->dirty = true;
}

void PhoneApp::open_sel()
{
    if (sel == 0) {
        ble_link_start();
        ble_on = 1;
    } else if (sel == 1) {
        appManager::instance().start_serial_terminal();
        usb_on = 1;
    }
}

int PhoneApp::row_at(int y) const
{
    int top = (win ? win->currentPhysY : 0) + 16;
    if (y < top) return -1;
    return (y - top) / 14;
}

void PhoneApp::on_start()
{
    ui_widget_t* box;
    int w, i;
    win = ship_open(this, "phone", 2);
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
    if (ble_link_connected()) ble_on = 1;
    show();
}

void PhoneApp::on_stop()
{
    title = nullptr;
    list = nullptr;
    ship_close(win);
}

void PhoneApp::tick_app(uint32_t dt)
{
    acc += dt;
    if (acc < 1000) return;
    acc = 0;
    show();
}

void PhoneApp::receive_event_input(const void* event)
{
    const InputEvent* ev = static_cast<const InputEvent*>(event);
    if (!ev) return;
    if (ev->source_device_type == HIDInputDeviceType::Mouse && ev->key == 0) {
        if (ev->action == KeyAction::Tap) {
            anchor_y = ev->y;
            last_y = ev->y;
            moved = 0;
            return;
        }
        if (ev->action == KeyAction::PositionDelta) {
            if (ev->y - last_y > 6 || last_y - ev->y > 6) moved = 1;
            last_y = ev->y;
            return;
        }
        if (ev->action == KeyAction::Release) {
            int row;
            if (moved) return;
            if (ev->y - anchor_y > 12 || anchor_y - ev->y > 12) return;
            row = row_at(ev->y);
            if (row < 0 || row > 1) return;
            sel = row;
            open_sel();
            show();
            return;
        }
    }
    if (ev->action != KeyAction::Tap) return;
    if (ev->key == KEY_UP) sel = sel == 0 ? 1 : 0;
    else if (ev->key == KEY_DOWN) sel = sel == 0 ? 1 : 0;
    else if (ev->key == KEY_ENTER) open_sel();
    else return;
    show();
}

void register_phone()
{
    AppManifest m;
    m.name = "PhoneApp";
    m.display_name = "Phone";
    m.description = "Open bluetooth or the usb terminal";
    m.capabilities = static_cast<uint32_t>(AppCapability::NEEDS_WINDOW) |
                     static_cast<uint32_t>(AppCapability::TAKES_INPUT) |
                     static_cast<uint32_t>(AppCapability::USES_WIRELESS);
    m.stack_size_bytes = 8192;
    m.priority = 4;
    m.tick_rate_hz = 2;
    m.create = [](const ApplicationConfig& cfg) {
        return std::make_shared<PhoneApp>(cfg);
    };
    appManager::instance().register_app(m);
}
