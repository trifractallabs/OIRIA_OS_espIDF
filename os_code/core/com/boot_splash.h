#pragma once
/* boot_splash.h - boot splash: "trifractal labs", the Trifractal logo drawn
   from its vector paths in a 128 x 128 box, the OS version and the release
   date. Strings, layout and hold time are in boot_splash_cfg (boot_splash.c). */
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Draw the splash into the back buffer and send it with refreshScreen().
   Does not wait. ESP_ERR_INVALID_STATE if the framebuffer is not allocated. */
esp_err_t boot_splash_draw(void);

/* boot_splash_draw(), then keep it on the panel for boot_splash_cfg.hold_ms
   before returning, so the boot log that follows does not wipe it at once. */
esp_err_t boot_splash_show(void);

#ifdef __cplusplus
}
#endif
