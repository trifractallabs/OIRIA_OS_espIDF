/* boot_splash.c - procedural boot splash with the Trifractal logo.
 *
 * The logo is not a stored image. It is drawn from the paths of
 * trifractal_logo_clean.svg (3 primary eyes), scaled into a 128 x 128 box:
 *   - the purple outer ring and the red inner ring: fb_circle, see draw_ring()
 *   - each purple eye frame: 4 vertices, fb_line from a to b, thickened by
 *     draw_stroke()
 *   - each red iris: fb_circle, filled
 *   - each black 4-point star: 48 vertices, filled by fill_polygon()
 * Vertex tables are quarter pixels (1/4 px) of the 128 box, so rounding to
 * screen pixels happens once, at the end.
 */
#include "boot_splash.h"
#include "hardware/drivers/lcd/fb/fb_draw.h"
#include "hardware/drivers/lcd/fonts/font_avr_classics.h"
#include "hardware/drivers/abstraction_layers/al_scr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdint.h>
#include <string.h>

static const char* TAG = "splash";

/* Splash settings. Change the version and release date here. */
typedef struct {
    const char* maker;         /* top line */
    const char* version_line;  /* line under the logo */
    const char* release_date;  /* bottom line, "yyyy month dd" */
    uint16_t maker_color;
    uint16_t text_color;
    uint16_t bg_color;
    uint16_t ring_outer_color;
    uint16_t ring_inner_color;
    uint16_t frame_color;
    uint16_t iris_color;
    uint16_t star_color;
    uint8_t  maker_size;       /* font pixels become size x size */
    uint8_t  version_size;
    uint8_t  date_size;
    int16_t  maker_y;          /* top of the maker line */
    int16_t  logo_y;           /* top of the 128 x 128 logo box */
    int16_t  version_y;        /* top of the version line */
    int16_t  date_y;           /* top of the date line */
    uint16_t hold_ms;          /* how long the splash stays before the boot log */
} boot_splash_cfg_t;

static const boot_splash_cfg_t boot_splash_cfg = {
    .maker         = "trifractal labs",
    .version_line  = "oiriaOs v2.6.x",        /* placeholder: no OS version is defined in the repo yet */
    .release_date  = "2026 December 20",      /* placeholder: set when a release is made */
    .maker_color   = 0xFFFF,                  /* white, reads on black */
    .text_color    = 0xFFFF,                  /* white */
    .bg_color      = 0x0000,                  /* black, same as the boot log background */
    .ring_outer_color = 0x781C,               /* #7a00e6 purple from the logo SVG, RGB565 */
    .ring_inner_color = 0xE0C4,               /* #e01b24 red from the logo SVG, RGB565 */
    .frame_color   = 0x781C,                  /* #7a00e6 purple eye frames */
    .iris_color    = 0xE0C4,                  /* #e01b24 red irises */
    .star_color    = 0x0000,                  /* black stars cut out of the irises */
    .maker_size    = 2,                       /* 12 x 16 px letters, readable across the watch */
    .version_size  = 2,                       /* same as the maker line */
    .date_size     = 1,                       /* 6 x 8 px, smaller than the version above it */
    .maker_y       = 28,                      /* above the logo, leaves a gap under it */
    .logo_y        = 70,                      /* centers the 128 px box between the text blocks on 280 rows */
    .version_y     = 222,                     /* below the logo box, which ends at 198 */
    .date_y        = 246,                     /* under the version line */
    .hold_ms       = 1500,                    /* long enough to read, short enough not to slow boot much */
};

/* Side of the logo box in pixels. */
#define LOGO_BOX_PX      128
/* Quarter pixels per pixel: vertex tables and stroke widths use this unit. */
#define LOGO_Q           4
/* Half a quarter-pixel unit, for rounding to the nearest unit. */
#define LOGO_Q_HALF      (LOGO_Q / 2)

/* Stroke widths from the SVG, in quarter pixels of the 128 box:
   purple ring 2.87 px, red ring 1.72 px, eye frame 3.16 px. */
#define LOGO_RING_OUTER_W_Q  11
#define LOGO_RING_INNER_W_Q  7
#define LOGO_FRAME_W_Q       13

/* Ring centerline radii, quarter pixels of the 128 box: 53.95 px and 51.08 px. */
#define LOGO_RING_OUTER_R_Q  216
#define LOGO_RING_INNER_R_Q  204

/* Red iris radius, quarter pixels: 4.84 px. */
#define LOGO_IRIS_R_Q        19

/* Largest polygon the filler accepts: the stars have 48 vertices. */
#define LOGO_POLY_MAX_PTS    64
/* Most crossings one scanline can have with a star (at most 4, plus room
   for vertices that land on the row). */
#define LOGO_POLY_MAX_CROSS  16

typedef struct { int16_t x, y; } logo_pt_t;   /* quarter pixels in the 128 box */

typedef struct {
    const logo_pt_t* frame;
    uint8_t          frame_n;
    const logo_pt_t* star;
    uint8_t          star_n;
    logo_pt_t        iris;                   /* iris center */
} logo_eye_t;

static const logo_pt_t logo_eye0_frame[] = {
      {256, 246}, {278, 170}, {256, 112}, {228, 197},
    };
static const logo_pt_t logo_eye1_frame[] = {
      {265, 261}, {319, 318}, {380, 328}, {321, 261},
    };
static const logo_pt_t logo_eye2_frame[] = {
      {247, 261}, {171, 280}, {132, 328}, {219, 310},
    };
static const logo_pt_t logo_eye0_star[] = {
      {239, 181}, {241, 181}, {244, 181}, {246, 180}, {248, 179}, {250, 178},
      {252, 177}, {253, 175}, {254, 174}, {255, 172}, {256, 169}, {256, 167},
      {256, 164}, {256, 167}, {257, 169}, {257, 172}, {258, 174}, {259, 175},
      {260, 177}, {262, 178}, {264, 179}, {266, 180}, {268, 181}, {271, 181},
      {273, 181}, {271, 182}, {268, 182}, {266, 183}, {264, 183}, {262, 184},
      {260, 186}, {259, 187}, {258, 189}, {257, 191}, {257, 194}, {256, 196},
      {256, 199}, {256, 196}, {256, 194}, {255, 191}, {254, 189}, {253, 187},
      {252, 186}, {250, 184}, {248, 183}, {246, 183}, {244, 182}, {241, 182},
    };
static const logo_pt_t logo_eye1_star[] = {
      {329, 278}, {328, 281}, {327, 283}, {327, 285}, {326, 288}, {326, 290},
      {327, 292}, {327, 294}, {328, 296}, {330, 297}, {331, 299}, {333, 301},
      {336, 302}, {333, 301}, {331, 300}, {329, 299}, {326, 299}, {324, 299},
      {322, 299}, {320, 300}, {318, 301}, {317, 302}, {315, 304}, {313, 306},
      {312, 308}, {313, 306}, {314, 304}, {315, 301}, {315, 299}, {315, 297},
      {315, 295}, {314, 293}, {313, 291}, {312, 289}, {310, 288}, {308, 286},
      {306, 285}, {308, 286}, {310, 287}, {313, 287}, {315, 288}, {317, 288},
      {319, 287}, {321, 287}, {323, 286}, {325, 284}, {326, 283}, {328, 281},
    };
static const logo_pt_t logo_eye2_star[] = {
      {200, 308}, {199, 306}, {197, 304}, {195, 302}, {194, 301}, {192, 300},
      {190, 299}, {188, 299}, {186, 299}, {183, 299}, {181, 300}, {179, 301},
      {176, 302}, {179, 301}, {181, 299}, {182, 297}, {184, 296}, {185, 294},
      {185, 292}, {186, 290}, {186, 288}, {185, 285}, {185, 283}, {184, 281},
      {183, 278}, {184, 281}, {186, 283}, {187, 284}, {189, 286}, {191, 287},
      {193, 287}, {195, 288}, {197, 288}, {199, 287}, {202, 287}, {204, 286},
      {206, 285}, {204, 286}, {202, 288}, {200, 289}, {199, 291}, {198, 293},
      {197, 295}, {197, 297}, {197, 299}, {197, 301}, {198, 304}, {199, 306},
    };

static const logo_eye_t logo_eyes[] = {
    { logo_eye0_frame, 4, logo_eye0_star, 48, { 256, 181 } },   /* top eye */
    { logo_eye1_frame, 4, logo_eye1_star, 48, { 321, 293 } },   /* lower right eye */
    { logo_eye2_frame, 4, logo_eye2_star, 48, { 191, 293 } },   /* lower left eye */
};
#define LOGO_EYE_COUNT (sizeof(logo_eyes) / sizeof(logo_eyes[0]))
_Static_assert(LOGO_EYE_COUNT == 3, "the logo has 3 primary eyes");

/* Top-left of the logo box on the screen, set by boot_splash_draw(). */
static int s_ox;
static int s_oy;

/* Quarter-pixel logo coordinate -> screen pixel, rounded to nearest. */
static int to_sx(int qx) { return s_ox + (qx + LOGO_Q_HALF) / LOGO_Q; }
static int to_sy(int qy) { return s_oy + (qy + LOGO_Q_HALF) / LOGO_Q; }

/* Quarter pixels -> pixels, rounded to nearest. */
static int q_to_px(int q) { return (q + LOGO_Q_HALF) / LOGO_Q; }

/* Ring of radius r_q (centerline) and width w_q: a filled disc in color out
   to the outer edge, then a filled disc in the background out to the inner
   edge. fb_circle outlines are 1 px, so a thick ring is two fills. */
static void draw_ring(int r_q, int w_q, uint16_t color)
{
    const int cx = to_sx(LOGO_BOX_PX * LOGO_Q / 2);
    const int cy = to_sy(LOGO_BOX_PX * LOGO_Q / 2);
    const int outer = q_to_px(r_q + w_q / 2);
    const int inner = q_to_px(r_q - w_q / 2);
    fb_circle(cx, cy, outer, plain, color, color);
    fb_circle(cx, cy, inner, plain, boot_splash_cfg.bg_color, boot_splash_cfg.bg_color);
}

/* Thick line from a to b with round caps: every pixel whose center is within
   half the stroke width of the segment is set. Widths are a few pixels, so
   the bounding box is small. Coordinates are screen pixels. */
static void draw_stroke(int ax, int ay, int bx, int by, int w_q, uint16_t color)
{
    const int pad = q_to_px(w_q) + 1;
    const int x_lo = (ax < bx ? ax : bx) - pad;
    const int x_hi = (ax > bx ? ax : bx) + pad;
    const int y_lo = (ay < by ? ay : by) - pad;
    const int y_hi = (ay > by ? ay : by) + pad;
    const int64_t dx = (int64_t)(bx - ax) * LOGO_Q;
    const int64_t dy = (int64_t)(by - ay) * LOGO_Q;
    const int64_t len2 = dx * dx + dy * dy;

    for (int y = y_lo; y <= y_hi; ++y) {
        for (int x = x_lo; x <= x_hi; ++x) {
            const int64_t px = (int64_t)(x - ax) * LOGO_Q;
            const int64_t py = (int64_t)(y - ay) * LOGO_Q;
            int64_t cx = 0, cy = 0;
            const int64_t t_num = px * dx + py * dy;
            if (len2 == 0 || t_num <= 0) {
                cx = 0; cy = 0;
            } else if (t_num >= len2) {
                cx = dx; cy = dy;
            } else {
                cx = dx * t_num / len2;
                cy = dy * t_num / len2;
            }
            const int64_t ex = px - cx, ey = py - cy;
            /* ex^2 + ey^2 <= (w_q/2)^2  <=>  4 (ex^2 + ey^2) <= w_q^2 */
            if (4 * (ex * ex + ey * ey) <= (int64_t)w_q * w_q)
                fb_line(x, y, x, y, color);
        }
    }
}

/* Closed outline through the vertices, lines a -> b, stroke width w_q. */
static void draw_outline(const logo_pt_t* p, int n, int w_q, uint16_t color)
{
    for (int i = 0; i < n; ++i) {
        const logo_pt_t* a = &p[i];
        const logo_pt_t* b = &p[(i + 1) % n];
        draw_stroke(to_sx(a->x), to_sy(a->y), to_sx(b->x), to_sy(b->y), w_q, color);
    }
}

/* Even-odd fill of a closed polygon with horizontal fb_line spans. Each row
   is sampled at its center. Coordinates in quarter pixels of the screen. */
static void fill_polygon(const logo_pt_t* p, int n, uint16_t color)
{
    if (n < 3 || n > LOGO_POLY_MAX_PTS) {
        ESP_LOGE(TAG, "polygon of %d points not drawn", n);
        return;
    }
    int y_lo = to_sy(p[0].y), y_hi = y_lo;
    for (int i = 1; i < n; ++i) {
        const int y = to_sy(p[i].y);
        if (y < y_lo) y_lo = y;
        if (y > y_hi) y_hi = y;
    }
    for (int y = y_lo; y <= y_hi; ++y) {
        const int ys = y * LOGO_Q + LOGO_Q_HALF;
        int xs[LOGO_POLY_MAX_CROSS];
        int nx = 0;
        for (int i = 0; i < n; ++i) {
            const logo_pt_t* a = &p[i];
            const logo_pt_t* b = &p[(i + 1) % n];
            const int ay = to_sy(a->y) * LOGO_Q + LOGO_Q_HALF;
            const int by = to_sy(b->y) * LOGO_Q + LOGO_Q_HALF;
            if ((ay <= ys && by > ys) || (by <= ys && ay > ys)) {
                const int ax = to_sx(a->x) * LOGO_Q;
                const int bx = to_sx(b->x) * LOGO_Q;
                if (nx < LOGO_POLY_MAX_CROSS)
                    xs[nx++] = ax + (bx - ax) * (ys - ay) / (by - ay);
            }
        }
        for (int i = 1; i < nx; ++i) {          /* insertion sort, nx is small */
            const int v = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > v) { xs[j + 1] = xs[j]; --j; }
            xs[j + 1] = v;
        }
        for (int i = 0; i + 1 < nx; i += 2) {
            const int x0 = (xs[i] + LOGO_Q_HALF) / LOGO_Q;
            const int x1 = (xs[i + 1] - LOGO_Q_HALF) / LOGO_Q;
            if (x1 >= x0) fb_line(x0, y, x1, y, color);
        }
    }
}

static void draw_eye(const logo_eye_t* e)
{
    draw_outline(e->frame, e->frame_n, LOGO_FRAME_W_Q, boot_splash_cfg.frame_color);
    fb_circle(to_sx(e->iris.x), to_sy(e->iris.y), q_to_px(LOGO_IRIS_R_Q),
              plain, boot_splash_cfg.iris_color, boot_splash_cfg.iris_color);
    fill_polygon(e->star, e->star_n, boot_splash_cfg.star_color);
}

/* One centered line of the 6x8 font on the background. */
/* TODO: unfuck this — boot stays on plain fb_draw_text, not a text block. */
static void draw_centered(int y, const char* s, uint16_t color, uint8_t size)
{
    fb_text_style_t st = fb_text_style(ft_AVR_classic_6x8, color);
    st.size = size;
    st.draw_bg = true;
    st.bg_color = boot_splash_cfg.bg_color;
    const int w = fb_text_width(ft_AVR_classic_6x8, st.angle, s, strlen(s)) * size;
    fb_draw_text((SCREEN_W - w) / 2, y, s, &st);
}

esp_err_t boot_splash_draw(void)
{
    if (!fb_ready()) {
        ESP_LOGE(TAG, "framebuffer not allocated");
        return ESP_ERR_INVALID_STATE;
    }
    s_ox = (SCREEN_W - LOGO_BOX_PX) / 2;       /* centered horizontally */
    s_oy = boot_splash_cfg.logo_y;

    fb_clear(boot_splash_cfg.bg_color);
    draw_centered(boot_splash_cfg.maker_y, boot_splash_cfg.maker,
                  boot_splash_cfg.maker_color, boot_splash_cfg.maker_size);

    draw_ring(LOGO_RING_OUTER_R_Q, LOGO_RING_OUTER_W_Q, boot_splash_cfg.ring_outer_color);
    draw_ring(LOGO_RING_INNER_R_Q, LOGO_RING_INNER_W_Q, boot_splash_cfg.ring_inner_color);
    for (size_t i = 0; i < LOGO_EYE_COUNT; ++i)
        draw_eye(&logo_eyes[i]);

    draw_centered(boot_splash_cfg.version_y, boot_splash_cfg.version_line,
                  boot_splash_cfg.text_color, boot_splash_cfg.version_size);
    draw_centered(boot_splash_cfg.date_y, boot_splash_cfg.release_date,
                  boot_splash_cfg.text_color, boot_splash_cfg.date_size);
    return refreshScreen();
}

esp_err_t boot_splash_show(void)
{
    esp_err_t err = boot_splash_draw();
    if (err != ESP_OK) return err;
    if (boot_splash_cfg.hold_ms)
        vTaskDelay(pdMS_TO_TICKS(boot_splash_cfg.hold_ms));
    return ESP_OK;
}
