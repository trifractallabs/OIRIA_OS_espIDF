/* boot_splash.c - boot splash with the OIRIA OS logo (Variant B v2), drawn
 * from vector shapes, and the v3 fade-only boot animation.
 *
 * The logo is not a stored image. boot_logo_data.h holds the shapes of
 * assets/logo/oiria-logo-b-v2.svg in 1/16 SVG units:
 *   - rails, traces, I, R, I, A, V and the # placeholder: filled polygons
 *     (even-odd, so the R bowl and the # keep their holes)
 *   - the red O of OS and the two emblem rings: circle strokes (LOGO_RING)
 *   - the S, the purple eye frames and the pupil outlines: strokes that were
 *     turned into outline polygons when the header was generated
 * Each shape is rasterized with 4 x 4 coverage samples per pixel and blended
 * over what is already in the framebuffer, scaled by the element's alpha.
 *
 * The animation follows assets/logo/storyboard.md: 143 frames of 30 ms,
 * alpha fades only, a horizontal ease-out slide, a linear rail wipe, no
 * scaling. It plays once.
 */
#include "boot_splash.h"
#include "boot_logo_data.h"
#include "hardware/drivers/lcd/fb/fb_draw.h"
#include "hardware/drivers/lcd/fonts/font_avr_classics.h"
#include "hardware/drivers/abstraction_layers/al_scr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdint.h>
#include <string.h>
#include <limits.h>

static const char* TAG = "splash";

/* Splash settings. */
typedef struct {
    bool        animate;        /* true: play the fade-only boot animation once; false: show the final lockup only */
    uint16_t    frame_ms;       /* animation frame time; the storyboard is 33.33 fps */
    bool        fade_out;       /* animated: after the hold, fade the lockup to bg_color and leave the background */
    uint16_t    hold_ms;        /* static only: how long the lockup stays before the boot log */
    const char* version_text;   /* the small purple version placeholder next to V; "" or NULL draws nothing */
    uint16_t    bg_color;       /* background, host RGB565 */
    uint16_t    ice_color;      /* rails, traces and I R I A */
    uint16_t    purple_color;   /* emblem outer ring and eye frames, V and # */
    uint16_t    red_color;      /* emblem inner ring and irises, OS */
    uint16_t    pupil_color;    /* the 4-point stars in the irises */
} boot_splash_cfg_t;

static const boot_splash_cfg_t boot_splash_cfg = {
    .animate       = true,       /* play the storyboard once on boot */
    .frame_ms      = 30,         /* 33.33 fps, as in assets/logo/storyboard.md */
    .fade_out      = true,       /* end on the background, then the boot log draws */
    .hold_ms       = 1500,       /* static mode: long enough to read, short enough not to slow boot much */
    .version_text  = "#",        /* placeholder from the logo SVG; set the version here */
    .bg_color      = 0x0841,     /* #08080c, the storyboard background */
    .ice_color     = 0xEF9F,     /* #eef4ff */
    .purple_color  = 0x781C,     /* #7a00e6 */
    .red_color     = 0xD8E4,     /* #e01b24 */
    .pupil_color   = 0x0000,     /* #000000, pupils as in the SVG */
};

/* ---------------- layout ---------------- */

/* Side margin left and right of the logo viewBox, pixels. */
#define LOGO_MARGIN_PX     4
/* Screen pixels the viewBox spans: SCREEN_W - 2 * LOGO_MARGIN_PX. */
#define LOGO_FIT_W_PX      (SCREEN_W - 2 * LOGO_MARGIN_PX)

/* Subsamples per pixel axis for coverage (4 x 4 = 16 levels). */
#define LOGO_SS            4
/* Subsample positions are in 1/8 pixel: offsets 1, 3, 5, 7 within a pixel. */
#define LOGO_SUBPX         8

/* Screen mapping, derived from the viewBox fit:
 *   scale = LOGO_FIT_W_PX / 792.5 px per SVG unit
 *   ox    = LOGO_MARGIN_PX
 *   oy    = (SCREEN_H - 254 * scale) / 2 - 8 * scale   (viewBox centered vertically)
 * A subsample at s/8 px maps to Q units by
 *   qx = (sx8 - ox8) * MAP_N / MAP_DX
 *   qy = (sy8 * OY_D - OY_N8) * MAP_N / (OY_D * MAP_DX)
 * with ox8 = 8 * ox and oy8 = OY_N8 / OY_D. */
#define MAP_N              1585   /* 2 * 792.5 */
#define MAP_DX             LOGO_FIT_W_PX
#define OX8                (LOGO_SUBPX * LOGO_MARGIN_PX)
#define OY_D               317    /* 1585 / 5 */
#define OY_N8              (LOGO_SUBPX * OY_D * SCREEN_H / 2 - (254 / 2 + 8) * 464 * 8 / 5)

/* ---------------- animation timing (assets/logo/storyboard.md) ---------------- */

#define ANIM_FADEIN_FIRST   0
#define ANIM_FADEIN_LAST    10
#define ANIM_HOLD1_LAST     22
#define ANIM_SLIDE_FIRST    23
#define ANIM_SLIDE_LAST     34
#define ANIM_RAILS_FIRST    35
#define ANIM_RAILS_LAST     46
#define ANIM_IRIA_FIRST     47
#define ANIM_IRIA_LAST      69
#define ANIM_SIDE_FIRST     70
#define ANIM_SIDE_LAST      80
#define ANIM_HOLD2_LAST     125
#define ANIM_FADEOUT_FIRST  126
#define ANIM_FADEOUT_LAST   136
#define ANIM_LAST           142   /* 8b background gap ends here */

#define FADE_STEPS          11    /* frames in an 11-frame fade */
#define FADEIN_STEPS        10    /* phase 1 fades over 10 steps: alpha = f/10 */
#define LETTER_STAGGER      4     /* frames between letter fade starts */
#define LETTER_COUNT        4     /* I R I A */
#define RAIL_WIPE_STEPS     12
#define ALPHA_FULL          255

/* Scratch for the emblem, so its parts fade as one group. The emblem is
   about 54 px across at this size; the margin covers rounding. */
#define EMBLEM_SCRATCH_W    64
#define EMBLEM_SCRATCH_H    64

/* State of one animation frame. Alphas are 0..255. */
typedef struct {
    uint8_t emblem;          /* emblem alpha */
    int16_t emblem_dx_q;     /* emblem x offset from the O slot, Q units */
    uint8_t rails;           /* rail alpha */
    uint8_t wipe_j;          /* rail wipe progress, j/12; 0 = hidden */
    uint8_t letter[LETTER_COUNT];  /* I, R, I, A alpha */
    uint8_t side;            /* V, # and OS alpha */
} splash_frame_t;

/* Scratch emblem: straight RGB565 color and coverage 0..16 per pixel. */
/* Icy-white layer (rails, traces, I, R, I, A) opacity, one byte per pixel of
   the logo band. The letters overlap the rails where they join them, so the
   layer is collected here and blended over the background once: each pixel
   keeps the strongest opacity of the shapes that cover it. Blending each
   shape separately would dim the rail where a fading letter crosses it, and
   brighten the joint when the whole lockup fades out. */
#define ICE_BAND_Y0         104   /* first screen row of the band; the logo spans rows 109..170 */
#define ICE_BAND_H          72    /* rows 104..175 */
static uint8_t s_ice_alpha[ICE_BAND_H][SCREEN_W];

static uint16_t s_emb_color[EMBLEM_SCRATCH_H][EMBLEM_SCRATCH_W];
static uint8_t  s_emb_cov[EMBLEM_SCRATCH_H][EMBLEM_SCRATCH_W];
static int s_emb_x0, s_emb_y0;   /* screen position of scratch pixel (0, 0) */

/* ---------------- fixed point helpers ---------------- */

static int32_t div_floor(int32_t a, int32_t b)
{
    int32_t q = a / b;
    if ((a % b) != 0 && ((a < 0) != (b < 0))) --q;
    return q;
}

/* Subsample coordinate in 1/8 px -> Q units. */
static int32_t sub_to_qx(int32_t sx8)
{
    return div_floor((sx8 - OX8) * MAP_N, MAP_DX);
}

static int32_t sub_to_qy(int32_t sy8)
{
    return div_floor((sy8 * OY_D - OY_N8) * MAP_N, OY_D * MAP_DX);
}

/* Q units -> screen pixel, rounded down. Inverse of the mapping above. */
static int qx_to_px_floor(int32_t qx)
{
    return (int)div_floor(qx * MAP_DX, MAP_N * LOGO_SUBPX) + LOGO_MARGIN_PX;
}

static int qy_to_px_floor(int32_t qy)
{
    return (int)div_floor(qy * MAP_DX * OY_D + OY_N8 * MAP_N, (int32_t)MAP_N * LOGO_SUBPX * OY_D);
}

/* ---------------- color ---------------- */

static uint16_t shape_color(uint8_t c)
{
    switch ((logo_color_t)c) {
    case LOGO_ICE:    return boot_splash_cfg.ice_color;
    case LOGO_PURPLE: return boot_splash_cfg.purple_color;
    case LOGO_RED:    return boot_splash_cfg.red_color;
    case LOGO_PUPIL:  return boot_splash_cfg.pupil_color;
    default:          return boot_splash_cfg.ice_color;
    }
}

/* Blend fg over bg by a/255, per channel, in host-order RGB565. */
static uint16_t blend565(uint16_t fg, uint16_t bg, uint8_t a)
{
    if (a == 0) return bg;
    if (a == ALPHA_FULL) return fg;
    const uint32_t ia = ALPHA_FULL - a;
    uint32_t r  = (((fg >> 11) & 31u) * a + ((bg >> 11) & 31u) * ia + 127u) / 255u;
    uint32_t g  = (((fg >> 5) & 63u) * a + ((bg >> 5) & 63u) * ia + 127u) / 255u;
    uint32_t b  = ((fg & 31u) * a + (bg & 31u) * ia + 127u) / 255u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* Effective alpha of a coverage level (0..16) at element alpha a. */
static uint8_t cov_alpha(uint8_t a, uint8_t cov)
{
    const uint32_t n = (uint32_t)a * cov;
    return (uint8_t)((n + LOGO_SS * LOGO_SS / 2) / (LOGO_SS * LOGO_SS));
}

static uint16_t fb_get(int x, int y)
{
    return lcd_color(framebuffer[(size_t)y * SCREEN_W + x]);
}

static void fb_put(int x, int y, uint16_t host)
{
    framebuffer[(size_t)y * SCREEN_W + x] = lcd_color(host);
}

/* ---------------- shape tests ---------------- */

typedef struct { int32_t x, y; } qpt_t;

static qpt_t contour_pt(const logo_contour_t* c, int i, int32_t dx)
{
    const logo_pt_t* p = &logo_pts[c->first + i];
    qpt_t r = { (int32_t)p->x + dx, p->y };
    return r;
}

/* Even-odd point in polygon over all contours of the shape. */
static bool fill_hit(const logo_shape_t* s, int32_t px, int32_t py, int32_t dx)
{
    bool in = false;
    for (int ci = 0; ci < s->ncontours; ++ci) {
        const logo_contour_t* c = &logo_contours[s->contour0 + ci];
        const int n = c->n;
        for (int i = 0; i < n; ++i) {
            const qpt_t a = contour_pt(c, i, dx);
            const qpt_t b = contour_pt(c, (i + 1) % n, dx);
            if ((a.y > py) != (b.y > py)) {
                /* px < a.x + (py - a.y) * (b.x - a.x) / (b.y - a.y), no division */
                const int64_t lhs = (int64_t)(px - a.x) * (b.y - a.y);
                const int64_t rhs = (int64_t)(py - a.y) * (b.x - a.x);
                if (b.y > a.y ? lhs < rhs : lhs > rhs) in = !in;
            }
        }
    }
    return in;
}

/* Circle stroke: |dist - r| <= w/2. */
static bool ring_hit(const logo_shape_t* s, int32_t px, int32_t py, int32_t dx)
{
    const int64_t ex = px - ((int32_t)s->cx + dx);
    const int64_t ey = py - s->cy;
    const int64_t d2 = ex * ex + ey * ey;
    const int64_t ro = (int64_t)s->r + s->w / 2;
    const int64_t ri = (int64_t)s->r - s->w / 2;
    return d2 <= ro * ro && d2 >= ri * ri;
}

static bool shape_hit(const logo_shape_t* s, int32_t px, int32_t py, int32_t dx)
{
    switch ((logo_kind_t)s->kind) {
    case LOGO_FILL: return fill_hit(s, px, py, dx);
    case LOGO_RING: return ring_hit(s, px, py, dx);
    default:        return false;
    }
}

/* Shape bounding box in Q units, padded by one SVG unit. */
static void shape_bbox(const logo_shape_t* s, int32_t dx, int32_t* x0, int32_t* y0, int32_t* x1, int32_t* y1)
{
    const int32_t pad = LOGO_Q;
    if (s->kind == LOGO_RING) {
        const int32_t R = s->r + (s->w + 1) / 2;
        *x0 = (int32_t)s->cx + dx - R - pad; *x1 = (int32_t)s->cx + dx + R + pad;
        *y0 = (int32_t)s->cy - R - pad;      *y1 = (int32_t)s->cy + R + pad;
        return;
    }
    int32_t bx0 = INT32_MAX, by0 = INT32_MAX, bx1 = INT32_MIN, by1 = INT32_MIN;
    for (int ci = 0; ci < s->ncontours; ++ci) {
        const logo_contour_t* c = &logo_contours[s->contour0 + ci];
        for (int i = 0; i < c->n; ++i) {
            const qpt_t p = contour_pt(c, i, dx);
            if (p.x < bx0) bx0 = p.x;
            if (p.x > bx1) bx1 = p.x;
            if (p.y < by0) by0 = p.y;
            if (p.y > by1) by1 = p.y;
        }
    }
    *x0 = bx0 - pad; *y0 = by0 - pad; *x1 = bx1 + pad; *y1 = by1 + pad;
}

/* ---------------- coverage rasterizer ---------------- */

/* Rail wipe limits in Q units, set per frame. */
typedef struct {
    bool    rails;        /* apply the wipe (only rail shapes) */
    int32_t left_edge;    /* left part visible for x >= left_edge */
    int32_t right_edge;   /* right part visible for x <= right_edge */
    uint8_t wipe_j;
} rail_clip_t;

static bool rail_visible(const rail_clip_t* rc, int32_t qx)
{
    if (!rc->rails) return true;
    if (rc->wipe_j == 0) return false;
    if (qx < LOGO_CX_Q) return qx >= rc->left_edge;
    return qx <= rc->right_edge;
}

/* Coverage 0..16 of pixel (x, y) by shape s. */
static uint8_t pixel_coverage(const logo_shape_t* s, int x, int y, int32_t dx, const rail_clip_t* rc)
{
    uint8_t cov = 0;
    for (int j = 0; j < LOGO_SS; ++j) {
        const int32_t qy = sub_to_qy(y * LOGO_SUBPX + 2 * j + 1);
        for (int i = 0; i < LOGO_SS; ++i) {
            const int32_t qx = sub_to_qx(x * LOGO_SUBPX + 2 * i + 1);
            if (!rail_visible(rc, qx)) continue;
            if (shape_hit(s, qx, qy, dx)) ++cov;
        }
    }
    return cov;
}

/* Screen pixel range covering Q range [q0, q1], clipped to the screen. */
static void screen_span(int32_t q0, int32_t q1, bool vertical, int limit, int* p0, int* p1)
{
    int a = vertical ? qy_to_px_floor(q0) : qx_to_px_floor(q0);
    int b = vertical ? qy_to_px_floor(q1) : qx_to_px_floor(q1);
    *p0 = a - 1 < 0 ? 0 : a - 1;
    *p1 = b + 1 > limit - 1 ? limit - 1 : b + 1;
}

/* Add shape s at alpha a to the icy-white layer: pixel opacity becomes the
   maximum of what is there and this shape's coverage times a. */
static void add_shape_ice(const logo_shape_t* s, uint8_t a, const rail_clip_t* rc)
{
    if (a == 0) return;
    int32_t qx0, qy0, qx1, qy1;
    shape_bbox(s, 0, &qx0, &qy0, &qx1, &qy1);
    int x0, x1, y0, y1;
    screen_span(qx0, qx1, false, SCREEN_W, &x0, &x1);
    screen_span(qy0, qy1, true, SCREEN_H, &y0, &y1);
    if (y0 < ICE_BAND_Y0) y0 = ICE_BAND_Y0;
    if (y1 > ICE_BAND_Y0 + ICE_BAND_H - 1) y1 = ICE_BAND_Y0 + ICE_BAND_H - 1;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const uint8_t cov = pixel_coverage(s, x, y, 0, rc);
            if (!cov) continue;
            const uint8_t eff = cov_alpha(a, cov);
            uint8_t* dst = &s_ice_alpha[y - ICE_BAND_Y0][x];
            if (eff > *dst) *dst = eff;
        }
    }
}

/* Blend the collected icy-white layer over the framebuffer once. */
static void flush_ice(void)
{
    for (int y = 0; y < ICE_BAND_H; ++y) {
        for (int x = 0; x < SCREEN_W; ++x) {
            const uint8_t a = s_ice_alpha[y][x];
            if (a) fb_put(x, ICE_BAND_Y0 + y, blend565(boot_splash_cfg.ice_color,
                                                        fb_get(x, ICE_BAND_Y0 + y), a));
        }
    }
}

/* Draw shape s blended over the framebuffer with alpha a. */
static void draw_shape_fb(const logo_shape_t* s, int32_t dx, uint8_t a, const rail_clip_t* rc)
{
    if (a == 0) return;
    int32_t qx0, qy0, qx1, qy1;
    shape_bbox(s, dx, &qx0, &qy0, &qx1, &qy1);
    int x0, x1, y0, y1;
    screen_span(qx0, qx1, false, SCREEN_W, &x0, &x1);
    screen_span(qy0, qy1, true, SCREEN_H, &y0, &y1);
    const uint16_t col = shape_color(s->color);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const uint8_t cov = pixel_coverage(s, x, y, dx, rc);
            if (cov) fb_put(x, y, blend565(col, fb_get(x, y), cov_alpha(a, cov)));
        }
    }
}

/* Composite shape s into the emblem scratch at full opacity. */
static void draw_shape_emblem(const logo_shape_t* s, int32_t dx)
{
    static const rail_clip_t no_clip = { false, 0, 0, 0 };
    int32_t qx0, qy0, qx1, qy1;
    shape_bbox(s, dx, &qx0, &qy0, &qx1, &qy1);
    int x0, x1, y0, y1;
    screen_span(qx0, qx1, false, SCREEN_W, &x0, &x1);
    screen_span(qy0, qy1, true, SCREEN_H, &y0, &y1);
    const uint16_t col = shape_color(s->color);
    for (int y = y0; y <= y1; ++y) {
        const int sy = y - s_emb_y0;
        if (sy < 0 || sy >= EMBLEM_SCRATCH_H) continue;
        for (int x = x0; x <= x1; ++x) {
            const int sx = x - s_emb_x0;
            if (sx < 0 || sx >= EMBLEM_SCRATCH_W) continue;
            const uint8_t cov = pixel_coverage(s, x, y, dx, &no_clip);
            if (!cov) continue;
            uint8_t* pc = &s_emb_cov[sy][sx];
            if (*pc == 0) {
                s_emb_color[sy][sx] = col;
                *pc = cov;
            } else {
                s_emb_color[sy][sx] = blend565(col, s_emb_color[sy][sx], cov_alpha(ALPHA_FULL, cov));
                const uint32_t merged = *pc + cov - ((uint32_t)*pc * cov + 8u) / 16u;
                *pc = (uint8_t)(merged > 16u ? 16u : merged);
            }
        }
    }
}

/* Render the emblem at dx into the scratch, then blend it over the
   framebuffer with alpha a. Group opacity: parts overlap each other. */
static void draw_emblem(int32_t dx, uint8_t a)
{
    if (a == 0) return;
    const int32_t R = LOGO_EMBLEM_R_Q + LOGO_Q;
    int x0, x1, y0, y1;
    screen_span(LOGO_CX_Q + dx - R, LOGO_CX_Q + dx + R, false, SCREEN_W, &x0, &x1);
    screen_span(LOGO_CY_Q - R, LOGO_CY_Q + R, true, SCREEN_H, &y0, &y1);
    if (x0 > 0) --x0;
    if (y0 > 0) --y0;
    s_emb_x0 = x0;
    s_emb_y0 = y0;
    if (x1 - x0 + 1 > EMBLEM_SCRATCH_W || y1 - y0 + 1 > EMBLEM_SCRATCH_H) {
        ESP_LOGE(TAG, "emblem scratch too small");
        return;
    }
    memset(s_emb_cov, 0, sizeof(s_emb_cov));
    for (int i = 0; i < LOGO_SHAPE_COUNT; ++i)
        if (logo_shapes[i].group == LOGO_G_EMBLEM)
            draw_shape_emblem(&logo_shapes[i], dx);

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const uint8_t cov = s_emb_cov[y - y0][x - x0];
            if (cov) fb_put(x, y, blend565(s_emb_color[y - y0][x - x0], fb_get(x, y), cov_alpha(a, cov)));
        }
    }
}

/* ---------------- frame composition ---------------- */

/* The version placeholder: the # outline when version_text is "#", otherwise
   the text in the 6x8 font, placed where the # sits. */
/* TODO: unfuck this — boot stays on plain fb_draw_text, not a text block. */
static void draw_version(uint8_t a)
{
    const char* v = boot_splash_cfg.version_text;
    if (!v || !v[0]) return;
    if (strcmp(v, "#") == 0) {
        static const rail_clip_t no_clip = { false, 0, 0, 0 };
        for (int i = 0; i < LOGO_SHAPE_COUNT; ++i)
            if (logo_shapes[i].group == LOGO_G_HASH)
                draw_shape_fb(&logo_shapes[i], 0, a, &no_clip);
        return;
    }
    /* Other text: 6x8 font at size 1, baseline near the # baseline. */
    const logo_shape_t* h = NULL;
    for (int i = 0; i < LOGO_SHAPE_COUNT; ++i)
        if (logo_shapes[i].group == LOGO_G_HASH) h = &logo_shapes[i];
    if (!h) return;
    int32_t qx0, qy0, qx1, qy1;
    shape_bbox(h, 0, &qx0, &qy0, &qx1, &qy1);
    fb_text_style_t st = fb_text_style(ft_AVR_classic_6x8, blend565(boot_splash_cfg.purple_color,
                                                                   boot_splash_cfg.bg_color, a));
    st.size = 1;
    st.draw_bg = false;
    fb_draw_text(qx_to_px_floor(qx0 + LOGO_Q), qy_to_px_floor(qy1 - LOGO_Q) - 8, v, &st);
}

/* Draw one frame state over a background cleared to bg_color. */
static void compose(const splash_frame_t* f)
{
    static const rail_clip_t no_clip = { false, 0, 0, 0 };
    fb_clear(boot_splash_cfg.bg_color);

    /* rails, traces and I R I A: one icy-white layer, blended once */
    memset(s_ice_alpha, 0, sizeof(s_ice_alpha));
    if (f->rails && f->wipe_j) {
        rail_clip_t rc = { true, 0, 0, f->wipe_j };
        rc.left_edge = LOGO_WIPE_L0_Q - ((int32_t)LOGO_WIPE_LD_Q * f->wipe_j) / RAIL_WIPE_STEPS;
        rc.right_edge = LOGO_CX_Q + ((int32_t)LOGO_WIPE_RD_Q * f->wipe_j) / RAIL_WIPE_STEPS;
        for (int i = 0; i < LOGO_SHAPE_COUNT; ++i)
            if (logo_shapes[i].group == LOGO_G_RAIL)
                add_shape_ice(&logo_shapes[i], f->rails, &rc);
    }

    static const uint8_t letter_group[LETTER_COUNT] = { LOGO_G_I1, LOGO_G_R, LOGO_G_I2, LOGO_G_A };
    for (int k = 0; k < LETTER_COUNT; ++k) {
        if (!f->letter[k]) continue;
        for (int i = 0; i < LOGO_SHAPE_COUNT; ++i)
            if (logo_shapes[i].group == letter_group[k])
                add_shape_ice(&logo_shapes[i], f->letter[k], &no_clip);
    }
    flush_ice();

    if (f->side) {
        for (int i = 0; i < LOGO_SHAPE_COUNT; ++i)
            if (logo_shapes[i].group == LOGO_G_SIDE)
                draw_shape_fb(&logo_shapes[i], 0, f->side, &no_clip);
        draw_version(f->side);
    }

    draw_emblem(f->emblem_dx_q, f->emblem);
}

/* Final lockup at full alpha. */
static splash_frame_t final_frame(void)
{
    splash_frame_t f = { ALPHA_FULL, 0, ALPHA_FULL, RAIL_WIPE_STEPS,
                         { ALPHA_FULL, ALPHA_FULL, ALPHA_FULL, ALPHA_FULL }, ALPHA_FULL };
    return f;
}

/* round(255 * num / den) */
static uint8_t alpha_ratio(int num, int den)
{
    if (num <= 0) return 0;
    if (num >= den) return ALPHA_FULL;
    return (uint8_t)((ALPHA_FULL * num + den / 2) / den);
}

typedef enum {
    SPLASH_P_FADEIN = 0,   /* 1: emblem fades in, centered */
    SPLASH_P_HOLD1,        /* 2: centered hold */
    SPLASH_P_SLIDE,        /* 3: horizontal slide into the O slot */
    SPLASH_P_RAILS,        /* 4: rail wipe */
    SPLASH_P_IRIA,         /* 5: I R I A fade in */
    SPLASH_P_SIDE,         /* 6: V, # and OS fade in */
    SPLASH_P_HOLD2,        /* 7: full lockup hold */
    SPLASH_P_FADEOUT,      /* 8: fade out to the background */
    SPLASH_P_GAP,          /* 8b: background gap */
    SPLASH_P_COUNT
} splash_phase_t;

/* Last frame of each phase, indexed by splash_phase_t. */
static const uint8_t phase_last[SPLASH_P_COUNT] = {
    ANIM_FADEIN_LAST, ANIM_HOLD1_LAST, ANIM_SLIDE_LAST, ANIM_RAILS_LAST, ANIM_IRIA_LAST,
    ANIM_SIDE_LAST, ANIM_HOLD2_LAST, ANIM_FADEOUT_LAST, ANIM_LAST
};

static splash_phase_t phase_of(int n)
{
    int p = 0;
    while (p < SPLASH_P_GAP && n > phase_last[p]) ++p;
    return (splash_phase_t)p;
}

/* Storyboard state for frame n, 0..ANIM_LAST. */
static splash_frame_t frame_state(int n)
{
    splash_frame_t f = { 0, LOGO_CENTER_CX_Q - LOGO_CX_Q, 0, 0, { 0, 0, 0, 0 }, 0 };
    const splash_phase_t ph = phase_of(n);

    /* Everything drawn before a phase stays at full alpha from then on. */
    if (ph >= SPLASH_P_HOLD1) f.emblem = ALPHA_FULL;
    if (ph >= SPLASH_P_RAILS) f.emblem_dx_q = 0;
    if (ph >= SPLASH_P_IRIA) { f.rails = ALPHA_FULL; f.wipe_j = RAIL_WIPE_STEPS; }
    if (ph >= SPLASH_P_SIDE)
        for (int k = 0; k < LETTER_COUNT; ++k) f.letter[k] = ALPHA_FULL;
    if (ph >= SPLASH_P_HOLD2) f.side = ALPHA_FULL;

    switch (ph) {
    case SPLASH_P_FADEIN:
        f.emblem = alpha_ratio(n - ANIM_FADEIN_FIRST, FADEIN_STEPS);
        break;
    case SPLASH_P_HOLD1:
        break;
    case SPLASH_P_SLIDE:
        f.emblem_dx_q = logo_slide_dx_q[n - ANIM_SLIDE_FIRST];
        break;
    case SPLASH_P_RAILS:
        f.rails = ALPHA_FULL;
        f.wipe_j = (uint8_t)(n - ANIM_RAILS_FIRST + 1);
        break;
    case SPLASH_P_IRIA:
        for (int k = 0; k < LETTER_COUNT; ++k) {
            const int step = n - (ANIM_IRIA_FIRST + LETTER_STAGGER * k) + 1;
            f.letter[k] = alpha_ratio(step, FADE_STEPS);
        }
        break;
    case SPLASH_P_SIDE:
        f.side = alpha_ratio(n - ANIM_SIDE_FIRST + 1, FADE_STEPS);
        break;
    case SPLASH_P_HOLD2:
        break;
    case SPLASH_P_FADEOUT: {
        const uint8_t a = alpha_ratio(ANIM_FADEOUT_LAST - n, FADE_STEPS);
        f.emblem = a;
        f.rails = a;
        for (int k = 0; k < LETTER_COUNT; ++k) f.letter[k] = a;
        f.side = a;
        break;
    }
    case SPLASH_P_GAP:
    case SPLASH_P_COUNT:
    default:
        memset(&f, 0, sizeof(f));
        break;
    }
    return f;
}

static bool frame_equal(const splash_frame_t* a, const splash_frame_t* b)
{
    return memcmp(a, b, sizeof(*a)) == 0;
}

/* ---------------- public ---------------- */

esp_err_t boot_splash_draw(void)
{
    if (!fb_ready()) {
        ESP_LOGE(TAG, "framebuffer not allocated");
        return ESP_ERR_INVALID_STATE;
    }
    const splash_frame_t f = final_frame();
    compose(&f);
    return refreshScreen();
}

/* Render frame n unless it is the same picture as frame n - 1. */
static esp_err_t show_frame(int n, const splash_frame_t* prev, splash_frame_t* cur)
{
    *cur = frame_state(n);
    if (n > 0 && frame_equal(prev, cur)) return ESP_OK;
    compose(cur);
    return refreshScreen();
}

esp_err_t boot_splash_show(void)
{
    if (!fb_ready()) {
        ESP_LOGE(TAG, "framebuffer not allocated");
        return ESP_ERR_INVALID_STATE;
    }
    if (!boot_splash_cfg.animate) {
        esp_err_t err = boot_splash_draw();
        if (err != ESP_OK) return err;
        if (boot_splash_cfg.hold_ms)
            vTaskDelay(pdMS_TO_TICKS(boot_splash_cfg.hold_ms));
        return ESP_OK;
    }

    const int last = boot_splash_cfg.fade_out ? ANIM_LAST : ANIM_HOLD2_LAST;
    TickType_t next = xTaskGetTickCount();
    splash_frame_t prev, cur;
    memset(&prev, 0, sizeof(prev));
    for (int n = 0; n <= last; ++n) {
        esp_err_t err = show_frame(n, &prev, &cur);
        if (err != ESP_OK) return err;
        prev = cur;
        vTaskDelayUntil(&next, pdMS_TO_TICKS(boot_splash_cfg.frame_ms));
    }
    return ESP_OK;
}
