#pragma once
/*
 * C calls an ORP package may make. The names are oiria_syms.inc.
 * oiria_attach is registered by the loader, not this list: it builds
 * the AppBase. A package that did not declare the capability gets a
 * refusal. The write does not happen.
 *
 * Visual calls need NEEDS_WINDOW. They draw into that app's window
 * and its canvas. They do not paint the panel directly.
 * TAKES_INPUT / SENDS_INPUT are separate. USES_SENSOR, USES_SD_CARD,
 * RAW_GPIO_ACCESS, and CAN_WAKE_DEVICE gate the other groups.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t key;
    uint8_t  action;   /* 0 press, 1 hold, 2 release, 3 repeat, 4 delta */
    uint8_t  source;
    int32_t  delta;
    uint16_t x;
    uint16_t y;
} oiria_input_t;

/* Set while the host is inside that app's tick, draw, input, or wake. */
void oiria_caller_push(void* app);
void oiria_caller_pop(void);
void oiria_input_note(void* app, uint16_t key, uint8_t action, uint8_t source,
                      int32_t delta, uint16_t x, uint16_t y);

int oiria_win_open(int w, int h);
int oiria_win_text(const char* text);
int oiria_win_text_append(const char* text);
int oiria_win_text_clear(void);
int oiria_win_oml(const char* src);
int oiria_win_resize(int w, int h);
int oiria_win_move(int x, int y);
int oiria_win_layer(int layer);
int oiria_win_show(void);
int oiria_win_hide(void);
int oiria_win_bounds(int* x, int* y, int* w, int* h);
/* face is ui_font_face_t. The window text and canvas text use it. */
int oiria_win_font(int face);

int oiria_canvas_clear(void);
/* Return the canvas shape index, or -1. Coordinates are window-local. */
int oiria_gfx_rect(int x, int y, int w, int h, uint16_t color);
int oiria_gfx_line(int x0, int y0, int x1, int y1, uint16_t color);
int oiria_gfx_circle(int cx, int cy, int r, uint16_t color);
int oiria_gfx_text(int x, int y, int w, int h, uint16_t color, const char* text);
int oiria_gfx_bitmap(int x, int y, int w, int h, const uint16_t* px);
int oiria_gfx_slider(int x, int y, int w, int h, int value, int maxv, uint16_t color);
int oiria_gfx_field(int x, int y, int w, int h, const char* text, uint16_t color);

/* BMP, TGA, JPEG, SVG. Fills dest[dw*dh] in host RGB565. Needs the card. */
int oiria_image_load(const char* path, uint16_t* dest, int dw, int dh);

int oiria_input_poll(oiria_input_t* ev);
int oiria_input_send(uint16_t key, int action, int32_t delta);

/* id 0: motion. out[0..2] g, out[3] steps. id 1: hr. out[0] bpm, out[1] spo2.
   write id 0 sets the motion rate in Hz. id 1 sets the range in g. */
int oiria_sensor_read(int id, float* out, int n);
int oiria_sensor_write(int id, int a, int b);

/* Paths under /sdcard. Read may also use /sys. ".." is refused. */
int oiria_file_open(const char* path, int write);
int oiria_file_read(int fd, void* buf, int n);
int oiria_file_write(int fd, const void* buf, int n);
int oiria_file_close(int fd);
int oiria_file_list(const char* dir, char* out, int cap);

int oiria_gpio_write(int pin, int level);
int oiria_wake_subscribe(int reason);

#ifdef __cplusplus
}
#endif
