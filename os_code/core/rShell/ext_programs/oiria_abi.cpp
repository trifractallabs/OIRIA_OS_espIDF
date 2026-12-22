#include "oiria_abi.h"
#include "os_code/core/rShell/rshell_appFramework.hpp"
#include "os_code/core/rShell/rshell_appmanager.hpp"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/window_env/Canvas.hpp"
#include "os_code/core/window_env/ui/ui_font.h"
#include "hardware/drivers/image/img.h"
extern "C" {
#include "hardware/drivers/accel/motion_svc.h"
}
#include "hardware/drivers/heartMonitor/hr_metrics.h"
#include "os_code/middle_layer/input/input_handler.hpp"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

static const char* TAG = "oiria";

struct caller_frame {
    TaskHandle_t task;
    AppBase* stack[4];
    int n;
};

static caller_frame s_frames[8];
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static caller_frame* frame_for(TaskHandle_t t, int create)
{
    caller_frame* free_f = nullptr;
    for (int i = 0; i < 8; ++i) {
        if (s_frames[i].task == t) return &s_frames[i];
        if (!s_frames[i].task && !free_f) free_f = &s_frames[i];
    }
    if (!create || !free_f) return nullptr;
    free_f->task = t;
    free_f->n = 0;
    return free_f;
}

extern "C" void oiria_caller_push(void* app)
{
    if (!app) return;
    taskENTER_CRITICAL(&s_mux);
    caller_frame* f = frame_for(xTaskGetCurrentTaskHandle(), 1);
    if (f && f->n < 4) f->stack[f->n++] = static_cast<AppBase*>(app);
    taskEXIT_CRITICAL(&s_mux);
}

extern "C" void oiria_caller_pop(void)
{
    taskENTER_CRITICAL(&s_mux);
    caller_frame* f = frame_for(xTaskGetCurrentTaskHandle(), 0);
    if (f && f->n > 0) f->n--;
    if (f && f->n == 0) f->task = nullptr;
    taskEXIT_CRITICAL(&s_mux);
}

static AppBase* caller()
{
    AppBase* a = nullptr;
    taskENTER_CRITICAL(&s_mux);
    caller_frame* f = frame_for(xTaskGetCurrentTaskHandle(), 0);
    if (f && f->n > 0) a = f->stack[f->n - 1];
    taskEXIT_CRITICAL(&s_mux);
    return a;
}

static int need(AppBase* a, AppCapability cap)
{
    if (!a) return 0;
    return a->require_capability(cap, "oiria") ? 1 : 0;
}

static std::shared_ptr<Window> window_of(AppBase* a)
{
    if (!a || !need(a, AppCapability::NEEDS_WINDOW)) return nullptr;
    return a->get_main_window();
}

static std::shared_ptr<Canvas> canvas_of(AppBase* a)
{
    auto w = window_of(a);
    if (!w) return nullptr;
    auto c = w->GetCanvas();
    if (c) return c;
    CanvasCfg cfg;
    cfg.x = 0;
    cfg.y = 0;
    cfg.width = w->wi_sizing.Width ? w->wi_sizing.Width : w->Currentcfg.win_width;
    cfg.height = w->wi_sizing.Height ? w->wi_sizing.Height : w->Currentcfg.win_height;
    if (cfg.width < 1) cfg.width = 64;
    if (cfg.height < 1) cfg.height = 64;
    cfg.parentWindow = w.get();
    c = w->AddCanvas(cfg);
    return c;
}

struct held {
    AppBase* app;
    void* ptr;
};

static held s_held[64];

static void hold(AppBase* a, void* p)
{
    if (!p) return;
    for (int i = 0; i < 64; ++i) {
        if (!s_held[i].ptr) {
            s_held[i].app = a;
            s_held[i].ptr = p;
            return;
        }
    }
    free(p);
}

static void drop_held(AppBase* a)
{
    for (int i = 0; i < 64; ++i) {
        if (s_held[i].app == a && s_held[i].ptr) {
            free(s_held[i].ptr);
            s_held[i].ptr = nullptr;
            s_held[i].app = nullptr;
        }
    }
}

static s_bounds_16u bounds_of(int x, int y, int w, int h)
{
    s_bounds_16u b;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > 4096) w = 4096;
    if (h > 4096) h = 4096;
    b.x = (uint16_t)x;
    b.y = (uint16_t)y;
    b.w = (uint16_t)w;
    b.h = (uint16_t)h;
    return b;
}

static int shape_index(const std::shared_ptr<Canvas>& c, fb_shape_t* s)
{
    fb_shape_buffer_t* buf;
    if (!c || !s) return -1;
    buf = c->GetShapeBuffer();
    if (!buf || !buf->shapes) return -1;
    for (uint16_t i = 0; i < buf->count; ++i)
        if (&buf->shapes[i] == s) return (int)i;
    return (int)buf->count - 1;
}

extern "C" int oiria_win_open(int w, int h)
{
    AppBase* a = caller();
    WindowCfg cfg;
    std::shared_ptr<Window> win;
    if (!a || !need(a, AppCapability::NEEDS_WINDOW)) return -1;
    if (a->get_main_window()) return 0;
    if (w < 16) w = v_env.screen_dim_w ? v_env.screen_dim_w : 240;
    if (h < 16) h = v_env.screen_dim_h ? v_env.screen_dim_h : 280;
    cfg.win_width = (uint16_t)w;
    cfg.win_height = (uint16_t)h;
    cfg.ShowNameAtTopOfWindow = true;
    strncpy(cfg.name, a->get_app_name() ? a->get_app_name() : "app", sizeof(cfg.name) - 1);
    win = std::make_shared<Window>(cfg, cfg.name);
    if (!win) return -1;
    if (!WindowManager::getInstance().registerWindow(win)) return -1;
    a->bind_main_window(win);
    return 0;
}

extern "C" int oiria_win_text(const char* text)
{
    auto w = window_of(caller());
    if (!w) return -1;
    w->SetText(text ? text : "");
    return 0;
}

extern "C" int oiria_win_text_append(const char* text)
{
    auto w = window_of(caller());
    if (!w || !text) return -1;
    w->AppendText(std::string(text));
    return 0;
}

extern "C" int oiria_win_text_clear(void)
{
    auto w = window_of(caller());
    if (!w) return -1;
    w->ClearText();
    return 0;
}

extern "C" int oiria_win_oml(const char* src)
{
    auto w = window_of(caller());
    esp_err_t e;
    if (!w || !src) return -1;
    e = w->SetOml(src, strlen(src));
    return e == ESP_OK ? 0 : -1;
}

extern "C" int oiria_win_resize(int w, int h)
{
    auto win = window_of(caller());
    if (!win || w < 1 || h < 1) return -1;
    win->set_size((uint16_t)w, (uint16_t)h);
    return 0;
}

extern "C" int oiria_win_move(int x, int y)
{
    auto win = window_of(caller());
    if (!win || x < 0 || y < 0) return -1;
    win->set_position((uint16_t)x, (uint16_t)y, false);
    return 0;
}

extern "C" int oiria_win_layer(int layer)
{
    auto win = window_of(caller());
    if (!win || layer < 0 || layer > 255) return -1;
    win->set_layer((uint8_t)layer);
    return 0;
}

extern "C" int oiria_win_show(void)
{
    auto w = window_of(caller());
    if (!w) return -1;
    w->show();
    return 0;
}

extern "C" int oiria_win_hide(void)
{
    auto w = window_of(caller());
    if (!w) return -1;
    w->hide();
    return 0;
}

extern "C" int oiria_win_bounds(int* x, int* y, int* w, int* h)
{
    auto win = window_of(caller());
    int sx, sy, sw, sh;
    if (!win) return -1;
    win->get_physical_bounds(sx, sy, sw, sh);
    if (x) *x = sx;
    if (y) *y = sy;
    if (w) *w = sw;
    if (h) *h = sh;
    return 0;
}

extern "C" int oiria_win_font(int face)
{
    auto w = window_of(caller());
    if (!w || face < 0 || face >= UI_FACE_COUNT) return -1;
    w->app_font = ui_font_face((ui_font_face_t)face);
    w->app_font_set = 1;
    w->w_font_info = w->app_font;
    w->dirty = true;
    return 0;
}

extern "C" int oiria_canvas_clear(void)
{
    AppBase* a = caller();
    auto c = canvas_of(a);
    if (!c) return -1;
    drop_held(a);
    c->ClearShapes();
    return 0;
}

extern "C" int oiria_gfx_rect(int x, int y, int w, int h, uint16_t color)
{
    auto c = canvas_of(caller());
    fb_shape_t* s;
    if (!c) return -1;
    s = c->AddShape(SHAPE_RECT, bounds_of(x, y, w, h), color, 0);
    return shape_index(c, s);
}

extern "C" int oiria_gfx_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    auto c = canvas_of(caller());
    int x = x0 < x1 ? x0 : x1;
    int y = y0 < y1 ? y0 : y1;
    int w = (x0 > x1 ? x0 : x1) - x;
    int h = (y0 > y1 ? y0 : y1) - y;
    fb_shape_t* s;
    if (!c) return -1;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    s = c->AddShape(SHAPE_LINE, bounds_of(x, y, w, h), color, 0);
    return shape_index(c, s);
}

extern "C" int oiria_gfx_circle(int cx, int cy, int r, uint16_t color)
{
    auto c = canvas_of(caller());
    fb_shape_t* s;
    if (!c || r < 1) return -1;
    s = c->AddShape(SHAPE_CIRCLE, bounds_of(cx - r, cy - r, r * 2, r * 2), color, 0);
    return shape_index(c, s);
}

extern "C" int oiria_gfx_text(int x, int y, int w, int h, uint16_t color, const char* text)
{
    AppBase* a = caller();
    auto c = canvas_of(a);
    fb_shape_t* s;
    char* copy;
    size_t n;
    if (!c || !text) return -1;
    n = strlen(text);
    if (n > 240) n = 240;
    copy = (char*)malloc(n + 1);
    if (!copy) return -1;
    memcpy(copy, text, n);
    copy[n] = 0;
    s = c->AddShape(SHAPE_TEXT, bounds_of(x, y, w, h), color, 0);
    if (!s) {
        free(copy);
        return -1;
    }
    s->data = copy;
    hold(a, copy);
    return shape_index(c, s);
}

extern "C" int oiria_gfx_bitmap(int x, int y, int w, int h, const uint16_t* px)
{
    AppBase* a = caller();
    auto c = canvas_of(a);
    size_t n;
    uint16_t* copy;
    fb_shape_t* s;
    if (!c || !px || w < 1 || h < 1) return -1;
    if (w > 320 || h > 320) return -1;
    n = (size_t)w * (size_t)h;
    copy = (uint16_t*)malloc(n * sizeof(uint16_t));
    if (!copy) return -1;
    memcpy(copy, px, n * sizeof(uint16_t));
    s = c->AddShape(SHAPE_BITMAP, bounds_of(x, y, w, h), 0, 0);
    if (!s) {
        free(copy);
        return -1;
    }
    s->data = copy;
    hold(a, copy);
    return shape_index(c, s);
}

extern "C" int oiria_gfx_slider(int x, int y, int w, int h, int value, int maxv, uint16_t color)
{
    auto c = canvas_of(caller());
    fb_shape_t* s;
    if (!c) return -1;
    s = c->AddSlider(bounds_of(x, y, w, h), value, maxv, color, 0);
    return shape_index(c, s);
}

extern "C" int oiria_gfx_field(int x, int y, int w, int h, const char* text, uint16_t color)
{
    auto c = canvas_of(caller());
    fb_shape_t* s;
    if (!c) return -1;
    s = c->AddField(bounds_of(x, y, w, h), text ? text : "", color, 0);
    return shape_index(c, s);
}

static int path_ok(const char* path, int write)
{
    if (!path || path[0] != '/' || strstr(path, "..")) return 0;
    if (strncmp(path, "/sdcard/", 8) == 0 || strcmp(path, "/sdcard") == 0) return 1;
    if (!write && (strncmp(path, "/sys/", 5) == 0 || strcmp(path, "/sys") == 0)) return 1;
    return 0;
}

extern "C" int oiria_image_load(const char* path, uint16_t* dest, int dw, int dh)
{
    AppBase* a = caller();
    if (!a || !need(a, AppCapability::USES_SD_CARD)) return -1;
    if (!path_ok(path, 0) || !dest || dw < 1 || dh < 1 || dw > 320 || dh > 320) return -1;
    return img_load(path, dest, dw, dh) ? 0 : -1;
}

struct last_in {
    AppBase* app;
    oiria_input_t ev;
    uint32_t seq;
    uint32_t seen;
};

static last_in s_in[8];

extern "C" void oiria_input_note(void* app, uint16_t key, uint8_t action, uint8_t source,
                                 int32_t delta, uint16_t x, uint16_t y)
{
    AppBase* a = static_cast<AppBase*>(app);
    last_in* slot = nullptr;
    if (!a) return;
    for (int i = 0; i < 8; ++i) {
        if (s_in[i].app == a) { slot = &s_in[i]; break; }
        if (!s_in[i].app && !slot) slot = &s_in[i];
    }
    if (!slot) slot = &s_in[0];
    slot->app = a;
    slot->ev.key = key;
    slot->ev.action = action;
    slot->ev.source = source;
    slot->ev.delta = delta;
    slot->ev.x = x;
    slot->ev.y = y;
    slot->seq++;
}

extern "C" int oiria_input_poll(oiria_input_t* ev)
{
    AppBase* a = caller();
    if (!a || !need(a, AppCapability::TAKES_INPUT) || !ev) return -1;
    for (int i = 0; i < 8; ++i) {
        if (s_in[i].app != a) continue;
        if (s_in[i].seen == s_in[i].seq) return 0;
        *ev = s_in[i].ev;
        s_in[i].seen = s_in[i].seq;
        return 1;
    }
    return 0;
}

extern "C" int oiria_input_send(uint16_t key, int action, int32_t delta)
{
    AppBase* a = caller();
    InputEvent ev;
    if (!a || !need(a, AppCapability::SENDS_INPUT)) return -1;
    if (!ProcInputQueTarget) return -1;
    ev.key = key;
    ev.delta = delta;
    ev.timestamp = (uint32_t)(esp_timer_get_time() / 1000);
    ev.source_device_type = HIDInputDeviceType::Virtual;
    ev.target = HIDTarget::toTask;
    switch (action) {
    case 1: ev.action = KeyAction::Hold; break;
    case 2: ev.action = KeyAction::Release; break;
    case 3: ev.action = KeyAction::Repeat; break;
    case 4: ev.action = KeyAction::PositionDelta; break;
    default: ev.action = KeyAction::Tap; break;
    }
    if (xQueueSend(ProcInputQueTarget, &ev, 0) != pdTRUE) return -1;
    return 0;
}

extern "C" int oiria_sensor_read(int id, float* out, int n)
{
    AppBase* a = caller();
    if (!a || !need(a, AppCapability::USES_SENSOR) || !out || n < 1) return -1;
    if (id == 0) {
        motion_snap_t s;
        if (n < 4) return -1;
        motion_get(&s);
        out[0] = s.x_g;
        out[1] = s.y_g;
        out[2] = s.z_g;
        out[3] = (float)s.steps;
        return 4;
    }
    if (id == 1) {
        uint8_t bpm = 0, spo2 = 0;
        if (n < 2) return -1;
        hr_metrics_recent(&bpm, 1, &spo2, nullptr);
        out[0] = (float)bpm;
        out[1] = (float)spo2;
        return 2;
    }
    return -1;
}

extern "C" int oiria_sensor_write(int id, int a, int b)
{
    AppBase* app = caller();
    (void)b;
    if (!app || !need(app, AppCapability::USES_SENSOR)) return -1;
    if (id == 0) return motion_set_rate(a) == ESP_OK ? 0 : -1;
    if (id == 1) return motion_set_range(a) == ESP_OK ? 0 : -1;
    return -1;
}

struct file_slot {
    FILE* f;
    AppBase* app;
};

static file_slot s_files[8];

extern "C" int oiria_file_open(const char* path, int write)
{
    AppBase* a = caller();
    FILE* f;
    int slot = -1;
    if (!a || !need(a, AppCapability::USES_SD_CARD)) return -1;
    if (!path_ok(path, write)) return -1;
    for (int i = 0; i < 8; ++i)
        if (!s_files[i].f) { slot = i; break; }
    if (slot < 0) return -1;
    f = fopen(path, write ? "r+b" : "rb");
    if (!f && write) f = fopen(path, "w+b");
    if (!f) return -1;
    s_files[slot].f = f;
    s_files[slot].app = a;
    return slot;
}

extern "C" int oiria_file_read(int fd, void* buf, int n)
{
    AppBase* a = caller();
    if (!a || fd < 0 || fd >= 8 || s_files[fd].app != a || !s_files[fd].f || !buf || n < 1)
        return -1;
    return (int)fread(buf, 1, (size_t)n, s_files[fd].f);
}

extern "C" int oiria_file_write(int fd, const void* buf, int n)
{
    AppBase* a = caller();
    if (!a || !need(a, AppCapability::USES_SD_CARD)) return -1;
    if (fd < 0 || fd >= 8 || s_files[fd].app != a || !s_files[fd].f || !buf || n < 1)
        return -1;
    return (int)fwrite(buf, 1, (size_t)n, s_files[fd].f);
}

extern "C" int oiria_file_close(int fd)
{
    AppBase* a = caller();
    if (!a || fd < 0 || fd >= 8 || s_files[fd].app != a || !s_files[fd].f) return -1;
    fclose(s_files[fd].f);
    s_files[fd].f = nullptr;
    s_files[fd].app = nullptr;
    return 0;
}

extern "C" int oiria_file_list(const char* dir, char* out, int cap)
{
    AppBase* a = caller();
    DIR* d;
    struct dirent* de;
    int wr = 0;
    if (!a || !need(a, AppCapability::USES_SD_CARD) || !out || cap < 2) return -1;
    if (!path_ok(dir, 0)) return -1;
    d = opendir(dir);
    if (!d) return -1;
    out[0] = 0;
    while ((de = readdir(d)) != nullptr) {
        int n;
        if (de->d_name[0] == '.') continue;
        n = snprintf(out + wr, (size_t)cap - (size_t)wr, "%s\n", de->d_name);
        if (n < 0 || n >= cap - wr) break;
        wr += n;
    }
    closedir(d);
    return wr;
}

extern "C" int oiria_gpio_write(int pin, int level)
{
    AppBase* a = caller();
    if (!a || pin < 0 || pin > 48 || (level != 0 && level != 1)) return -1;
    if (!a->claim_gpio(pin)) return -1;
    return gpio_set_level((gpio_num_t)pin, level) == ESP_OK ? 0 : -1;
}

extern "C" int oiria_wake_subscribe(int reason)
{
    AppBase* a = caller();
    if (!a) return -1;
    return a->subscribe_wake(reason) ? 0 : -1;
}
