#pragma once
/* boot_splash.h - boot splash: the OIRIA OS logo (Variant B v2), drawn from
   vector shapes, with the v3 fade-only boot animation from
   assets/logo/storyboard.md. Settings are in boot_splash_cfg (boot_splash.c). */
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Draw the complete final lockup at full alpha into the back buffer and send
   it with refreshScreen(). Does not wait and does not animate.
   ESP_ERR_INVALID_STATE if the framebuffer is not allocated. */
esp_err_t boot_splash_draw(void);

/* If boot_splash_cfg.animate: play the storyboard once (never loops), at
   boot_splash_cfg.frame_ms per frame, through the hold of the full lockup and,
   if fade_out is set, the fade to the background and the background gap.
   Otherwise: boot_splash_draw(), then keep it on the panel for
   boot_splash_cfg.hold_ms before returning, so the boot log that follows does
   not wipe it at once. */
esp_err_t boot_splash_show(void);

#ifdef __cplusplus
}
#endif
