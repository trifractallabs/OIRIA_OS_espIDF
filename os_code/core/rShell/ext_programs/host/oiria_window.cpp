#include "host/oiria_host.hpp"
#include "os_code/core/window_env/MWenv.hpp"
#include "os_code/core/window_env/Canvas.hpp"
#include "os_code/core/window_env/ui/ui_font.h"
#include <cstdlib>
#include <cstring>
#include <string>

/* The compositor holds the window-manager lock for the whole frame.
   These calls take the same lock, so a clear cannot free bytes a draw is reading.
   The lock is recursive. registerWindow takes it again. */

namespace oiria {

std::shared_ptr<Window> window_of(AppBase* app)
{
    if (!app || !need(app, AppCapability::NEEDS_WINDOW)) return nullptr;
    return app->get_main_window();
}

std::shared_ptr<Canvas> canvas_of(AppBase* app)
{
    auto w = window_of(app);
    CanvasCfg cfg;
    if (!w) return nullptr;
    auto c = w->GetCanvas();
    if (c) return c;
    cfg.x = 0;
    cfg.y = 0;
    cfg.width = w->wi_sizing.Width ? w->wi_sizing.Width : w->Currentcfg.win_width;
    cfg.height = w->wi_sizing.Height ? w->wi_sizing.Height : w->Currentcfg.win_height;
    if (cfg.width < 1) cfg.width = oiria_host_limits_t::win_min;
    if (cfg.height < 1) cfg.height = oiria_host_limits_t::win_min;
    cfg.parentWindow = w.get();
    return w->AddCanvas(cfg);
}

void release_window(AppBase* app)
{
    std::shared_ptr<Window> w;
    if (!app) return;
    w = app->get_main_window();
    if (!w) return;
    WindowManager::getInstance().unregisterWindow(w);
}

}

static s_bounds_16u bounds_of(int x, int y, int w, int h)
{
    s_bounds_16u b;
    int side = oiria_host_limits_t::bitmap_side;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > side) w = side;
    if (h > side) h = side;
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
    return -1;
}

static void* bytes_copy(const void* src, size_t n)
{
    void* p = malloc(n);
    if (!p) return nullptr;
    memcpy(p, src, n);
    return p;
}

static int keep(const std::shared_ptr<Canvas>& c, fb_shape_t* s, void* copy)
{
    int idx;
    if (!c || !s || !copy) {
        free(copy);
        if (c && s) {
            idx = shape_index(c, s);
            if (idx >= 0) c->RemoveShape((uint16_t)idx);
        }
        return -1;
    }
    s->data = copy;
    return shape_index(c, s);
}

extern "C" int oiria_win_open(int w, int h)
{
    AppBase* a = oiria::caller();
    WindowCfg cfg;
    std::shared_ptr<Window> win;
    if (!a || !oiria::need(a, AppCapability::NEEDS_WINDOW)) return -1;
    WindowManager::Lock frame(WindowManager::getInstance());
    if (a->get_main_window()) return 0;
    if (w < oiria_host_limits_t::win_min)
        w = v_env.screen_dim_w ? v_env.screen_dim_w : oiria_host_limits_t::panel_w;
    if (h < oiria_host_limits_t::win_min)
        h = v_env.screen_dim_h ? v_env.screen_dim_h : oiria_host_limits_t::panel_h;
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
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w) return -1;
    w->SetText(text ? text : "");
    return 0;
}

extern "C" int oiria_win_text_append(const char* text)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w || !text) return -1;
    w->AppendText(std::string(text));
    return 0;
}

extern "C" int oiria_win_text_clear(void)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w) return -1;
    w->ClearText();
    return 0;
}

extern "C" int oiria_win_oml(const char* src)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w || !src) return -1;
    return w->SetOml(src, strlen(src)) == ESP_OK ? 0 : -1;
}

extern "C" int oiria_win_resize(int w, int h)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto win = oiria::window_of(oiria::caller());
    if (!win || w < 1 || h < 1) return -1;
    win->set_size((uint16_t)w, (uint16_t)h);
    return 0;
}

extern "C" int oiria_win_move(int x, int y)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto win = oiria::window_of(oiria::caller());
    if (!win || x < 0 || y < 0) return -1;
    win->set_position((uint16_t)x, (uint16_t)y, false);
    return 0;
}

extern "C" int oiria_win_layer(int layer)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto win = oiria::window_of(oiria::caller());
    if (!win || layer < 0 || layer > oiria_host_limits_t::layer_max) return -1;
    win->set_layer((uint8_t)layer);
    return 0;
}

extern "C" int oiria_win_show(void)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w) return -1;
    w->show();
    return 0;
}

extern "C" int oiria_win_hide(void)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w) return -1;
    w->hide();
    return 0;
}

extern "C" int oiria_win_bounds(int* x, int* y, int* w, int* h)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto win = oiria::window_of(oiria::caller());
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
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w || face < 0 || face >= UI_FACE_COUNT) return -1;
    w->app_font = ui_font_face((ui_font_face_t)face);
    w->app_font_set = 1;
    w->w_font_info = w->app_font;
    w->dirty = true;
    return 0;
}

extern "C" int oiria_win_colors(uint16_t bg, uint16_t text, uint16_t border)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto w = oiria::window_of(oiria::caller());
    if (!w) return -1;
    w->style.bg = bg;
    w->style.fg = text;
    w->style.border = border;
    w->win_internal_color_background = bg;
    w->win_internal_color_text = text;
    w->win_internal_color_border = border;
    w->bgPrimaryColor = bg;
    w->Currentcfg.BgColor = bg;
    w->Currentcfg.WinTextColor = text;
    w->Currentcfg.BorderColor = border;
    w->dirty = true;
    return 0;
}

extern "C" int oiria_canvas_clear(void)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) return -1;
    c->ClearShapes();
    return 0;
}

extern "C" int oiria_gfx_rect(int x, int y, int w, int h, uint16_t color)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) return -1;
    return shape_index(c, c->AddShape(SHAPE_RECT, bounds_of(x, y, w, h), color, 0));
}

extern "C" int oiria_gfx_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    int pts[4] = { x0, y0, x1, y1 };
    int x = x0 < x1 ? x0 : x1;
    int y = y0 < y1 ? y0 : y1;
    int w = (x0 > x1 ? x0 : x1) - x;
    int h = (y0 > y1 ? y0 : y1) - y;
    void* copy = bytes_copy(pts, sizeof(pts));
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (!c) {
        free(copy);
        return -1;
    }
    return keep(c, c->AddShape(SHAPE_LINE, bounds_of(x, y, w, h), color, 0), copy);
}

extern "C" int oiria_gfx_circle(int cx, int cy, int r, uint16_t color)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c || r < 1 || r > oiria_host_limits_t::bitmap_side / 2) return -1;
    return shape_index(c, c->AddShape(SHAPE_CIRCLE, bounds_of(cx - r, cy - r, r * 2, r * 2), color, 0));
}

extern "C" int oiria_gfx_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color)
{
    int pts[6] = { x0, y0, x1, y1, x2, y2 };
    int minx = x0, miny = y0, maxx = x0, maxy = y0;
    void* copy;
    if (x1 < minx) minx = x1;
    if (x2 < minx) minx = x2;
    if (y1 < miny) miny = y1;
    if (y2 < miny) miny = y2;
    if (x1 > maxx) maxx = x1;
    if (x2 > maxx) maxx = x2;
    if (y1 > maxy) maxy = y1;
    if (y2 > maxy) maxy = y2;
    copy = bytes_copy(pts, sizeof(pts));
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) {
        free(copy);
        return -1;
    }
    return keep(c,
                c->AddShape(SHAPE_TRIANGLE, bounds_of(minx, miny, maxx - minx + 1, maxy - miny + 1), color, 0),
                copy);
}

extern "C" int oiria_gfx_ngon(int cx, int cy, int r, int sides, uint16_t color)
{
    int rec[2];
    void* copy;
    if (r < 1 || r > oiria_host_limits_t::bitmap_side / 2) return -1;
    if (sides < 3 || sides > oiria_host_limits_t::ngon_max) return -1;
    rec[0] = FB_NGON_REGULAR;
    rec[1] = sides;
    copy = bytes_copy(rec, sizeof(rec));
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) {
        free(copy);
        return -1;
    }
    return keep(c, c->AddShape(SHAPE_NGON, bounds_of(cx - r, cy - r, r * 2, r * 2), color, 0), copy);
}

extern "C" int oiria_gfx_text(int x, int y, int w, int h, uint16_t color, const char* text)
{
    char* copy;
    size_t n;
    if (!text) return -1;
    n = strlen(text);
    if ((int)n > oiria_host_limits_t::text_bytes) n = (size_t)oiria_host_limits_t::text_bytes;
    copy = (char*)malloc(n + 1);
    if (!copy) return -1;
    memcpy(copy, text, n);
    copy[n] = 0;
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) {
        free(copy);
        return -1;
    }
    return keep(c, c->AddShape(SHAPE_TEXT, bounds_of(x, y, w, h), color, 0), copy);
}

extern "C" int oiria_gfx_bitmap(int x, int y, int w, int h, const uint16_t* px)
{
    size_t n;
    void* copy;
    if (!px || w < 1 || h < 1) return -1;
    if (w > oiria_host_limits_t::bitmap_side || h > oiria_host_limits_t::bitmap_side) return -1;
    n = (size_t)w * (size_t)h * sizeof(uint16_t);
    copy = bytes_copy(px, n);
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) {
        free(copy);
        return -1;
    }
    return keep(c, c->AddShape(SHAPE_BITMAP, bounds_of(x, y, w, h), 0, 0), copy);
}

extern "C" int oiria_gfx_slider(int x, int y, int w, int h, int value, int maxv, uint16_t color)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) return -1;
    return shape_index(c, c->AddSlider(bounds_of(x, y, w, h), value, maxv, color, 0));
}

extern "C" int oiria_gfx_field(int x, int y, int w, int h, const char* text, uint16_t color)
{
    WindowManager::Lock frame(WindowManager::getInstance());
    auto c = oiria::canvas_of(oiria::caller());
    if (!c) return -1;
    return shape_index(c, c->AddField(bounds_of(x, y, w, h), text ? text : "", color, 0));
}

