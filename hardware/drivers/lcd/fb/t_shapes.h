#ifndef MAIN_HARDWARE_DRIVERS_LCD_FB_T_SHAPES_H_
#define MAIN_HARDWARE_DRIVERS_LCD_FB_T_SHAPES_H_

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "code_stuff/types.h" //incl for the bounds type, msc

#ifdef __cplusplus
extern "C" {
#endif

//====================
// Shape Types---from basial driver type (the fb_draw primitives), representigng what we need. you will have to add more given changes
//====================
typedef enum {
    SHAPE_NONE = 0,
    SHAPE_RECT, //only normative for now, not highlight rect like around focused windows which use a different primitave to be clear
    SHAPE_LINE,
    SHAPE_CIRCLE,
    SHAPE_TRIANGLE,
    SHAPE_NGON,     // data: fb_ngon_data_t, then the payload. See that enum.
    SHAPE_BITMAP,
    SHAPE_TEXT,
    SHAPE_SLIDER,   // data is a canvas control: value and max
    SHAPE_FIELD     // data is a canvas control: a short line and a caret
} fb_shape_type;

/* First int in SHAPE_NGON data.
   REGULAR: the next int is the side count. The bounds are the square.
   The draw calls fb_ngon.
   POINTS: the next int is the count, then that many window-local x,y pairs.
   The draw fills with a triangle fan from the first point. That fill is
   correct for a convex outline. */
typedef enum {
    FB_NGON_REGULAR = 1,
    FB_NGON_POINTS  = 2
} fb_ngon_data_t;

//====================
// Bounds incl in types,moved from here because it's universal
//====================


//====================
// Shape Descriptor (PSRAM-friendly)
//====================
// Keep this SMALL. Anything large goes behind a pointer.
typedef struct __attribute__((packed)) {
    s_bounds_16u bounds;

    uint16_t color;
    uint8_t  layer;
    uint8_t  type;

    bool     shown;

    // Pointer to extra data (bitmap pixels, text, vertices, etc.)
    // The canvas frees this in ClearShapes, RemoveShape, and ~Canvas.
    void*    data;

} fb_shape_t;

//====================
// Config
//====================
#ifndef FB_MAX_SHAPES
#define FB_MAX_SHAPES 256
#endif

#ifndef FB_MAX_LAYERS
#define FB_MAX_LAYERS 8
#endif

/* msvg_to_points is called with this many slots. The shape stores the same cap. */
#ifndef FB_NGON_POINTS_MAX
#define FB_NGON_POINTS_MAX 64
#endif

//====================
// Shape Buffer
//====================
typedef struct {
    fb_shape_t* shapes;                 // PSRAM array
    uint16_t    count;
    uint16_t    capacity;               // shapes allocated by fb_shapes_init

    // Layer indexing (fast grouping without multiple arrays)
    uint16_t    layer_offsets[FB_MAX_LAYERS];
    uint16_t    layer_counts[FB_MAX_LAYERS];

} fb_shape_buffer_t;


//====================
// Init / Free
//====================
static inline bool fb_shapes_init(fb_shape_buffer_t* fb, uint16_t max_shapes)
{
    if (!fb) return false;

    fb->count = 0;
    fb->capacity = 0;
    if (max_shapes > FB_MAX_SHAPES) max_shapes = FB_MAX_SHAPES;

    for (int i = 0; i < FB_MAX_LAYERS; i++) {
        fb->layer_offsets[i] = 0;
        fb->layer_counts[i]  = 0;
    }

    fb->shapes = (fb_shape_t*)heap_caps_malloc(
        sizeof(fb_shape_t) * max_shapes,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (!fb->shapes) return false;

    fb->capacity = max_shapes;
    return true;
}

static inline void fb_shapes_free(fb_shape_buffer_t* fb)
{
    if (!fb) return;

    if (fb->shapes) {
        heap_caps_free(fb->shapes);
        fb->shapes = NULL;
    }

    fb->count = 0;
    fb->capacity = 0;
}

//====================
// Add Shape
//====================
static inline fb_shape_t* fb_shape_add(
    fb_shape_buffer_t* fb,
    fb_shape_type type,
    s_bounds_16u bounds,
    uint16_t color,
    uint8_t layer
){
    if (!fb || !fb->shapes) return NULL;
    if (fb->count >= fb->capacity) return NULL;   // was FB_MAX_SHAPES: overran a smaller allocation
    if (layer >= FB_MAX_LAYERS) return NULL;

    fb_shape_t* s = &fb->shapes[fb->count];

    s->bounds = bounds;
    s->color  = color;
    s->layer  = layer;
    s->type   = type;
    s->shown  = true;
    s->data   = NULL;

    fb->layer_counts[layer]++;
    fb->count++;

    return s;
}

//====================
// Optional: sort by layer (call before render).
// Higher layer draws later and sits on top. Same rule as Window::Layer.
//====================
static inline void fb_shapes_Fsort_by_layer(fb_shape_buffer_t* fb);

static inline void fb_shapes_sort_by_layer(fb_shape_buffer_t* fb)
{
    // simple insertion sort (small N, low overhead, PSRAM-friendly)
    //no,drunk me, this is on^2. this is in no fucking way low overhead,small, orpsram freindly. what the fuck
    // (now a counting sort, O(n + FB_MAX_LAYERS); see fb_shapes_Fsort_by_layer)
    fb_shapes_Fsort_by_layer(fb);
}
//if this breaks, blame deepseek code
// Counting sort by layer: stable, O(n + FB_MAX_LAYERS), no struct copies
// beyond one swap per misplaced shape. The old version here was a
// selection sort (O(n^2)) with a FB_MAX_SHAPES-struct temp on the stack.
static inline void fb_shapes_Fsort_by_layer(fb_shape_buffer_t* fb)
{
    if (!fb || !fb->shapes || fb->count <= 1) return;

    for (int i = 0; i < FB_MAX_LAYERS; i++) fb->layer_counts[i] = 0;
    for (uint16_t i = 0; i < fb->count; i++) {
        uint8_t l = fb->shapes[i].layer;
        if (l >= FB_MAX_LAYERS) l = FB_MAX_LAYERS - 1;   // fb_shape_add rejects these; clamp anyway
        fb->shapes[i].layer = l;
        fb->layer_counts[l]++;
    }
    uint16_t next[FB_MAX_LAYERS];
    uint16_t acc = 0;
    for (int i = 0; i < FB_MAX_LAYERS; i++) {
        fb->layer_offsets[i] = acc;
        next[i] = acc;
        acc += fb->layer_counts[i];
    }

    // dest[i] = final slot of the shape now at i (stable).
    uint16_t dest[FB_MAX_SHAPES];
    for (uint16_t i = 0; i < fb->count; i++) dest[i] = next[fb->shapes[i].layer]++;

    // Apply the permutation in place by following cycles.
    for (uint16_t i = 0; i < fb->count; i++) {
        while (dest[i] != i) {
            uint16_t d = dest[i];
            fb_shape_t t = fb->shapes[d];
            fb->shapes[d] = fb->shapes[i];
            fb->shapes[i] = t;
            uint16_t td = dest[d];
            dest[d] = d;
            dest[i] = td;
        }
    }
}


#ifdef __cplusplus
}
#endif

#endif /* MAIN_HARDWARE_DRIVERS_LCD_FB_T_SHAPES_H_ */