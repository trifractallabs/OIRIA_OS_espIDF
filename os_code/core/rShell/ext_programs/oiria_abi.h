#pragma once
/*
 * C library an ORP package links. The names are oiria_syms.inc.
 * oiria_attach is registered by the loader and is not in oiria_syms.inc.
 * A C package calls oiria_attach_app. That name is in the list.
 * A missing capability returns -1 and does not write.
 * The return is 0 or -1, not esp_err_t, so a package does not include
 * an IDF header. Poll is the exception: 1 copied, 0 none, -1 refused.
 * A failure is logged on the firmware side.
 *
 * Window and canvas calls need NEEDS_WINDOW.
 * TAKES_INPUT and SENDS_INPUT are separate.
 * USES_SENSOR, USES_SD_CARD, RAW_GPIO_ACCESS, CAN_WAKE_DEVICE,
 * and USES_WIRELESS gate the other groups.
 *
 * action on input calls is KeyAction's value: 0 tap, 1 hold, 2 release,
 * 3 repeat, 4 position delta. There is no second action enum.
 * Sensor ids are oiria_sensor_t in host/enums_oiria_host.h.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void oiria_caller_push(void* app);
void oiria_caller_pop(void);
/* Closes this app's files, drops its saved input, and unregisters its window.
   The canvas frees shape bytes when the window is destroyed. */
void oiria_host_release(void* app);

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
int oiria_win_font(int face);
int oiria_win_colors(uint16_t bg, uint16_t text, uint16_t border);

int oiria_canvas_clear(void);
int oiria_gfx_rect(int x, int y, int w, int h, uint16_t color);
int oiria_gfx_line(int x0, int y0, int x1, int y1, uint16_t color);
int oiria_gfx_circle(int cx, int cy, int r, uint16_t color);
int oiria_gfx_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color);
int oiria_gfx_ngon(int cx, int cy, int r, int sides, uint16_t color);
int oiria_gfx_text(int x, int y, int w, int h, uint16_t color, const char* text);
int oiria_gfx_bitmap(int x, int y, int w, int h, const uint16_t* px);
int oiria_gfx_slider(int x, int y, int w, int h, int value, int maxv, uint16_t color);
int oiria_gfx_field(int x, int y, int w, int h, const char* text, uint16_t color);

int oiria_image_load(const char* path, uint16_t* dest, int dw, int dh);

/* 1 when a new event was copied, 0 when none, -1 when refused.
   The fields are the InputEvent fields. There is no position. */
int oiria_input_poll(uint16_t* key, uint8_t* action, uint8_t* source, int32_t* delta);
int oiria_input_send(uint16_t key, int action, int32_t delta);

int oiria_sensor_read(int id, float* out, int n);
int oiria_sensor_write(int id, int value);

int oiria_file_open(const char* path, int write);
int oiria_file_read(int fd, void* buf, int n);
int oiria_file_write(int fd, const void* buf, int n);
int oiria_file_close(int fd);
int oiria_file_list(const char* dir, char* out, int cap);

int oiria_gpio_write(int pin, int level);
int oiria_wake_subscribe(int reason);
int oiria_wireless(void);

/* A PSRAM pool owned by this app. The return is the id, or -1.
   Hibernate saves it and restores it after on_start when SLEEPABLE is set. */
int oiria_pool_open(int bytes);
int oiria_pool_read(int id, void* buf, int n, int offset);
int oiria_pool_write(int id, const void* buf, int n, int offset);

/* One outgoing link. STREAM_OUT on this app, STREAM_IN on the other.
   write replaces that app's unread chunk and calls its on_stream.
   read copies this app's unread chunk. 0 means nothing is waiting. */
int oiria_pipe_link(const char* app_name);
int oiria_pipe_write(const void* buf, int n);
int oiria_pipe_read(void* buf, int n);

/* Copied by the loader. A null function is skipped.
   on_input action is KeyAction: 0 tap, 1 hold, 2 release, 3 repeat, 4 position delta.
   on_stream bytes are valid only for the call. */
typedef struct oiria_app_ops {
    void (*on_start)(void);
    void (*on_stop)(void);
    void (*on_tick)(uint32_t dt_ms);
    void (*on_input)(uint16_t key, uint8_t action, uint8_t source, int32_t delta);
    void (*on_wake)(int reason);
    void (*on_pause)(void);
    void (*on_resume)(void);
    void (*on_stream)(const void* bytes, int n);
} oiria_app_ops;

int oiria_attach_app(const oiria_app_ops* ops);

#ifdef __cplusplus
}
#endif
