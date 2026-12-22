#include "Canvas.hpp"
#include "ui/ui_font.h"
#include "MWenv.hpp" // Window

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "hardware/drivers/lcd/fonts/font_avr_classics.h"
#include "hardware/drivers/lcd/fb/fb_draw.h"
#include "hardware/drivers/lcd/fb/fb_draw_ptext.hpp"
#include "ui/ui_widgets.h"
#include "ui/ui_style.h"
#include <string.h>
#include <stdlib.h>

static const char* TAG = "Canvas";

/* Once per type. Draw runs every frame, so a log on each shape floods the UART. */
static void log_shape_once(unsigned t)
{
    static uint32_t logged;
    if (t < 32) {
        uint32_t bit = 1u << t;
        if (logged & bit) return;
        logged |= bit;
    }
    ESP_LOGW(TAG, "shape type %u not drawn", t);
}

/* SHAPE_NGON data is fb_ngon_data_t, then the payload. Not a second geometry type. */
static void log_ngon_once(const char* msg, int n)
{
    static int logged;
    if (logged) return;
    logged = 1;
    ESP_LOGW(TAG, "%s %d", msg, n);
}

static void draw_ngon_regular(const fb_shape_t* shape, const s_bounds_16u& screen, int sides)
{
    int radius = screen.w / 2;
    if (sides < 3 || sides > 255) {
        log_ngon_once("ngon sides", sides);
        return;
    }
    fb_ngon(screen.x + radius, screen.y + radius,
            radius, (uint8_t)sides, plain, shape->color, shape->color);
}

static void draw_ngon_points(Window* w, const fb_shape_t* shape, const int* p)
{
    int n = p[1];
    int x0, y0, xp, yp;
    if (n < 3 || n > FB_NGON_POINTS_MAX) {
        log_ngon_once("ngon points", n);
        return;
    }
    w->LocalToScreen(p[2], p[3], x0, y0);
    w->LocalToScreen(p[4], p[5], xp, yp);
    for (int i = 2; i < n; ++i) {
        int xn, yn;
        w->LocalToScreen(p[2 + i * 2], p[2 + i * 2 + 1], xn, yn);
        fb_triangle(x0, y0, xp, yp, xn, yn, plain, shape->color, shape->color);
        xp = xn;
        yp = yn;
    }
}

static void draw_ngon(Window* w, const fb_shape_t* shape, const s_bounds_16u& screen)
{
    const int* p;
    if (!w || !shape || !shape->data) return;
    p = (const int*)shape->data;
    switch (p[0]) {
    case FB_NGON_REGULAR:
        draw_ngon_regular(shape, screen, p[1]);
        break;
    case FB_NGON_POINTS:
        draw_ngon_points(w, shape, p);
        break;
    default:
        log_ngon_once("ngon data", p[0]);
        break;
    }
}

/* Slider value/max, or a field's line. Owned by the canvas. */
struct CanvasCtrl {
    int16_t value;
    int16_t maxv;
    uint8_t focused;
    char    text[32];
};

static CanvasCtrl* ctrl_new(int value, int max, const char* text)
{
    CanvasCtrl* c = (CanvasCtrl*)calloc(1, sizeof(CanvasCtrl));
    if (!c) return nullptr;
    c->value = (int16_t)value;
    c->maxv = (int16_t)(max > 0 ? max : 1);
    if (text) {
        strncpy(c->text, text, 31);
        c->text[31] = 0;
    }
    return c;
}

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

Canvas::Canvas(const CanvasCfg& cfg)
    : m_cfg(cfg)
    , m_parentWindow(cfg.parentWindow)
    , m_shapeBuffer(nullptr)
    , m_maxShapes(FB_MAX_SHAPES)
    , m_dirty(true)
    , m_world(nullptr)
    , m_auto_draw_world(true)
{
    // Default camera: world (0,0) → canvas top-left, 1:1 pixels
    m_cam.origin = {0.f, 0.f};
    m_cam.scale = 1.f;
    m_cam.offset_x = cfg.x;
    m_cam.offset_y = cfg.y;

    m_shapeBuffer = (fb_shape_buffer_t*)heap_caps_malloc(
        sizeof(fb_shape_buffer_t),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (!m_shapeBuffer) {
        ESP_LOGE(TAG, "Failed to allocate shape buffer!");
        return;
    }

    if (!fb_shapes_init(m_shapeBuffer, m_maxShapes)) {
        ESP_LOGE(TAG, "Failed to initialize shapes!");
        heap_caps_free(m_shapeBuffer);
        m_shapeBuffer = nullptr;
        return;
    }

    ESP_LOGI(TAG, "Canvas created with parent window at %p", m_parentWindow);
}

Canvas::~Canvas() {
    if (m_shapeBuffer && m_shapeBuffer->shapes) {
        for (uint16_t i = 0; i < m_shapeBuffer->count; i++) {
            free(m_shapeBuffer->shapes[i].data);
            m_shapeBuffer->shapes[i].data = nullptr;
        }
    }
    if (m_shapeBuffer) {
        fb_shapes_free(m_shapeBuffer);
        heap_caps_free(m_shapeBuffer);
        m_shapeBuffer = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Update / Draw
// ---------------------------------------------------------------------------

void Canvas::Update(float deltaTime) {
    (void)deltaTime;
    if (m_dirty) {
        SortShapes();
        if (m_parentWindow) {
            m_parentWindow->dirty = true;
        }
        m_dirty = false;
    }
}

void Canvas::Draw() {
    if (!m_parentWindow || !m_parentWindow->is_shown()) {
        return;
    }

    // 1) Static shape buffer (UI chrome, overlays, etc.)
    if (m_shapeBuffer) {
        for (uint16_t i = 0; i < m_shapeBuffer->count; i++) {
            fb_shape_t* shape = &m_shapeBuffer->shapes[i];
            if (!shape->shown) continue;

            s_bounds_16u screenBounds;
            int sx1, sy1, sx2, sy2;

            m_parentWindow->LocalToScreen(shape->bounds.x, shape->bounds.y, sx1, sy1);
            m_parentWindow->LocalToScreen(
                shape->bounds.x + shape->bounds.w,
                shape->bounds.y + shape->bounds.h,
                sx2, sy2
            );

            screenBounds.x = sx1;
            screenBounds.y = sy1;
            screenBounds.w = sx2 - sx1;
            screenBounds.h = sy2 - sy1;

            s_bounds_16u windowBounds = {
                .x = m_parentWindow->currentPhysX,
                .y = m_parentWindow->currentPhysY,
                .w = m_parentWindow->logicalW,
                .h = m_parentWindow->logicalH
            };

            screenBounds = ClampBoundsToParent(screenBounds, windowBounds);
            if (screenBounds.w <= 0 || screenBounds.h <= 0) continue;

            switch ((fb_shape_type)shape->type) {
                case SHAPE_RECT:
                    fb_rect(true, 1,
                            screenBounds.x, screenBounds.y,
                            screenBounds.w, screenBounds.h,
                            shape->color, shape->color);
                    break;

                case SHAPE_LINE:
                    if (shape->data) {
                        const int* p = (const int*)shape->data;
                        int x0, y0, x1, y1;
                        m_parentWindow->LocalToScreen(p[0], p[1], x0, y0);
                        m_parentWindow->LocalToScreen(p[2], p[3], x1, y1);
                        fb_line(x0, y0, x1, y1, shape->color);
                    } else {
                        fb_line(screenBounds.x, screenBounds.y,
                                screenBounds.x + screenBounds.w,
                                screenBounds.y + screenBounds.h,
                                shape->color);
                    }
                    break;

                case SHAPE_CIRCLE: {
                    int radius = screenBounds.w / 2;
                    fb_circle(screenBounds.x + radius,
                              screenBounds.y + radius,
                              radius, plain, shape->color, shape->color);
                    break;
                }

                case SHAPE_TRIANGLE:
                    if (shape->data) {
                        const int* p = (const int*)shape->data;
                        int x0, y0, x1, y1, x2, y2;
                        m_parentWindow->LocalToScreen(p[0], p[1], x0, y0);
                        m_parentWindow->LocalToScreen(p[2], p[3], x1, y1);
                        m_parentWindow->LocalToScreen(p[4], p[5], x2, y2);
                        fb_triangle(x0, y0, x1, y1, x2, y2, plain, shape->color, shape->color);
                    }
                    break;

                case SHAPE_NGON:
                    draw_ngon(m_parentWindow, shape, screenBounds);
                    break;

                case SHAPE_BITMAP:
                    if (shape->data) {
                        fb_draw_bitmap(screenBounds.x, screenBounds.y,
                                       screenBounds.w, screenBounds.h,
                                       (const uint16_t*)shape->data);
                    }
                    break;

                case SHAPE_TEXT:
                    if (shape->data) {
                        fontdata face = (m_parentWindow && m_parentWindow->app_font_set)
                            ? m_parentWindow->app_font
                            : ui_font(UI_FONT_8);
                        fb_text_style_t st = fb_text_style(face, shape->color);
                        st.draw_bg = true;
                        st.bg_color = 0x0000;
                        const char* txt = (const char*)shape->data;
                        fb_draw_text_box(screenBounds.x, screenBounds.y,
                                         screenBounds.w, screenBounds.h,
                                         txt, strlen(txt), &st);
                    }
                    break;

                case SHAPE_SLIDER: {
                    ui_style_t st = ui_style_dark();
                    st.accent = shape->color;
                    CanvasCtrl* c = (CanvasCtrl*)shape->data;
                    int v = c ? c->value : 0;
                    int m = c && c->maxv ? c->maxv : 1;
                    ui_slider(screenBounds.x, screenBounds.y,
                              screenBounds.w, screenBounds.h, v, m, &st);
                    break;
                }

                case SHAPE_FIELD: {
                    ui_style_t st = ui_style_dark();
                    st.fg = shape->color;
                    CanvasCtrl* c = (CanvasCtrl*)shape->data;
                    ui_field(screenBounds.x, screenBounds.y,
                             screenBounds.w, screenBounds.h,
                             c ? c->text : "", c && c->focused, &st, UI_FONT_8);
                    break;
                }

                default:
                    log_shape_once((unsigned)shape->type);
                    break;
            }
        }
    }

    // 2) AnimWorld layer (pong / 2048 / etc.)
    if (m_auto_draw_world && m_world) {
        // Keep camera offset in sync with canvas position unless caller overrode
        AwCamera cam = m_cam;
        if (cam.offset_x == 0 && cam.offset_y == 0) {
            cam.offset_x = m_cfg.x;
            cam.offset_y = m_cfg.y;
        }
        // Trampoline so AnimWorld never needs a complete Window type.
        auto l2s = [](void* ctx, int lx, int ly, int& sx, int& sy) {
            static_cast<Window*>(ctx)->LocalToScreen(lx, ly, sx, sy);
        };
        m_world->draw(cam, l2s, m_parentWindow);
    }
}

void Canvas::AttachWorld(AnimWorld* world) {
    m_world = world;
    m_dirty = true;
    if (m_parentWindow) m_parentWindow->dirty = true;
}

void Canvas::DetachWorld() {
    m_world = nullptr;
    m_dirty = true;
}

void Canvas::SetWorldCamera(const AwCamera& cam) {
    m_cam = cam;
    m_dirty = true;
}

// ---------------------------------------------------------------------------
// Shape management
// ---------------------------------------------------------------------------

fb_shape_t* Canvas::AddShape(fb_shape_type type, s_bounds_16u bounds,
                              uint16_t color, uint8_t layer) {
    if (!m_shapeBuffer) return nullptr;

    s_bounds_16u clampedBounds = bounds;
    if (clampedBounds.x < 0) {
        clampedBounds.w += clampedBounds.x;
        clampedBounds.x = 0;
    }
    if (clampedBounds.y < 0) {
        clampedBounds.h += clampedBounds.y;
        clampedBounds.y = 0;
    }
    if (clampedBounds.x + clampedBounds.w > m_cfg.width) {
        clampedBounds.w = m_cfg.width - clampedBounds.x;
    }
    if (clampedBounds.y + clampedBounds.h > m_cfg.height) {
        clampedBounds.h = m_cfg.height - clampedBounds.y;
    }

    if (clampedBounds.w <= 0 || clampedBounds.h <= 0) {
        ESP_LOGW(TAG, "Shape bounds invalid after clamping");
        return nullptr;
    }

    fb_shape_t* shape = fb_shape_add(m_shapeBuffer, type, clampedBounds, color, layer);
    if (shape) {
        m_dirty = true;
        ESP_LOGI(TAG, "Added shape type=%d at (%d,%d) size=%dx%d",
                 type, bounds.x, bounds.y, bounds.w, bounds.h);
    }

    return shape;
}

void Canvas::RemoveShape(uint16_t index) {
    if (!m_shapeBuffer || !m_shapeBuffer->shapes || index >= m_shapeBuffer->count) return;

    free(m_shapeBuffer->shapes[index].data);
    m_shapeBuffer->shapes[index].data = nullptr;
    for (uint16_t i = index; i + 1 < m_shapeBuffer->count; i++) {
        m_shapeBuffer->shapes[i] = m_shapeBuffer->shapes[i + 1];
    }
    m_shapeBuffer->shapes[m_shapeBuffer->count - 1].data = nullptr;
    m_shapeBuffer->count--;
    m_dirty = true;
}

void Canvas::ClearShapes() {
    if (!m_shapeBuffer) return;
    if (m_shapeBuffer->shapes) {
        for (uint16_t i = 0; i < m_shapeBuffer->count; i++) {
            free(m_shapeBuffer->shapes[i].data);
            m_shapeBuffer->shapes[i].data = nullptr;
        }
    }
    m_shapeBuffer->count = 0;
    for (int i = 0; i < FB_MAX_LAYERS; i++) {
        m_shapeBuffer->layer_counts[i]  = 0;
        m_shapeBuffer->layer_offsets[i] = 0;
    }
    m_dirty = true;
}

void Canvas::SortShapes() {
    if (!m_shapeBuffer) return;
    fb_shapes_Fsort_by_layer(m_shapeBuffer);
}

void Canvas::SetShapeVisible(uint16_t index, bool visible) {
    if (!m_shapeBuffer || index >= m_shapeBuffer->count) return;
    m_shapeBuffer->shapes[index].shown = visible;
    m_dirty = true;
}

s_bounds_16u Canvas::ClampBoundsToParent(s_bounds_16u bounds, s_bounds_16u parentBounds) {
    s_bounds_16u result = bounds;

    if (result.x < parentBounds.x) {
        result.w -= (parentBounds.x - result.x);
        result.x  = parentBounds.x;
    }
    if (result.y < parentBounds.y) {
        result.h -= (parentBounds.y - result.y);
        result.y  = parentBounds.y;
    }
    if (result.x + result.w > parentBounds.x + parentBounds.w) {
        result.w = (parentBounds.x + parentBounds.w) - result.x;
    }
    if (result.y + result.h > parentBounds.y + parentBounds.h) {
        result.h = (parentBounds.y + parentBounds.h) - result.y;
    }

    return result;
}

void Canvas::SetPosition(int x, int y) {
    m_cfg.x = x;
    m_cfg.y = y;
    m_dirty = true;
}

void Canvas::SetSize(int width, int height) {
    m_cfg.width  = width;
    m_cfg.height = height;
    m_dirty = true;
}

int Canvas::AddZone(const InputZone& z)
{
    if (m_zone_n >= kMaxZones) return -1;
    m_zones[m_zone_n] = z;
    return m_zone_n++;
}

void Canvas::ClearZones()
{
    m_zone_n = 0;
}

void Canvas::SetZoneEnabled(int index, bool on)
{
    if (index < 0 || index >= m_zone_n) return;
    m_zones[index].enabled = on;
}

int Canvas::ZoneAt(int lx, int ly) const
{
    for (int i = m_zone_n - 1; i >= 0; --i) {
        const auto& z = m_zones[i];
        if (!z.enabled) continue;
        if (lx >= z.bounds.x && lx < z.bounds.x + z.bounds.w &&
            ly >= z.bounds.y && ly < z.bounds.y + z.bounds.h)
            return i;
    }
    return -1;
}

const InputZone* Canvas::GetZone(int index) const
{
    if (index < 0 || index >= m_zone_n) return nullptr;
    return &m_zones[index];
}

fb_shape_t* Canvas::AddSlider(s_bounds_16u bounds, int value, int max,
                              uint16_t color, uint8_t layer)
{
    fb_shape_t* s = AddShape(SHAPE_SLIDER, bounds, color, layer);
    if (!s) return nullptr;
    s->data = ctrl_new(value, max, nullptr);
    if (!s->data) return nullptr;
    return s;
}

fb_shape_t* Canvas::AddField(s_bounds_16u bounds, const char* text,
                             uint16_t color, uint8_t layer)
{
    fb_shape_t* s = AddShape(SHAPE_FIELD, bounds, color, layer);
    if (!s) return nullptr;
    s->data = ctrl_new(0, 1, text);
    if (!s->data) return nullptr;
    return s;
}

int Canvas::ControlPoint(int lx, int ly, int press)
{
    if (!m_shapeBuffer || !m_shapeBuffer->shapes) return 0;
    for (int i = (int)m_shapeBuffer->count - 1; i >= 0; --i) {
        fb_shape_t* s = &m_shapeBuffer->shapes[i];
        if (!s->shown) continue;
        if (s->type != SHAPE_SLIDER && s->type != SHAPE_FIELD) continue;
        if (lx < s->bounds.x || ly < s->bounds.y) continue;
        if (lx >= s->bounds.x + s->bounds.w || ly >= s->bounds.y + s->bounds.h) continue;
        CanvasCtrl* c = (CanvasCtrl*)s->data;
        if (!c) return 1;
        if (s->type == SHAPE_SLIDER) {
            int span = s->bounds.w > 1 ? s->bounds.w - 1 : 1;
            int local = lx - s->bounds.x;
            if (local < 0) local = 0;
            if (local > span) local = span;
            int max = c->maxv > 0 ? c->maxv : 1;
            c->value = (int16_t)((int32_t)local * max / span);
        } else if (press) {
            for (uint16_t k = 0; k < m_shapeBuffer->count; k++) {
                fb_shape_t* o = &m_shapeBuffer->shapes[k];
                if (o->type != SHAPE_FIELD || !o->data) continue;
                ((CanvasCtrl*)o->data)->focused = 0;
            }
            c->focused = 1;
        } else {
            return 0;
        }
        m_dirty = true;
        if (m_parentWindow) m_parentWindow->dirty = true;
        return 1;
    }
    return 0;
}

int Canvas::FieldPutc(int ch)
{
    if (!m_shapeBuffer || !m_shapeBuffer->shapes) return 0;
    for (uint16_t i = 0; i < m_shapeBuffer->count; i++) {
        fb_shape_t* s = &m_shapeBuffer->shapes[i];
        if (s->type != SHAPE_FIELD || !s->data) continue;
        CanvasCtrl* c = (CanvasCtrl*)s->data;
        if (!c->focused) continue;
        size_t n = strlen(c->text);
        if (ch == 8 || ch == 127) {
            if (n) c->text[n - 1] = 0;
        } else if (ch >= 32 && ch < 127 && n < 31) {
            c->text[n] = (char)ch;
            c->text[n + 1] = 0;
        } else {
            return 0;
        }
        m_dirty = true;
        if (m_parentWindow) m_parentWindow->dirty = true;
        return 1;
    }
    return 0;
}
