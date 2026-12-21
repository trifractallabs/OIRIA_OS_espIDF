/*
 * D_st7789v2_s3psram.h
 *
 *  Created on: Jan 19, 2026
 *      Author: ash+grok revision because i fucked it up
 *
 * st7789v2.h - ST7789V2 panel driver (240x280 on a 240x320 GRAM).
 * Panel only: reset, init sequence, CASET/RASET/RAMWR, SPI. The
 * framebuffer, dirty tracking and drawing live in hardware/drivers/lcd/fb.
 * al_scr wires st7789v2_send_runs in as the fb sink.
 * Notes: st7789v2_notes.md
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "hardware/drivers/generic/dev_sm.h"
#include "hardware/drivers/lcd/fb/structs_fb.h"
#include "structs_st7789v2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Config used by the next attach. NULL restores st7789v2_cfg_default.
   Returns ESP_ERR_INVALID_STATE while attached. */
esp_err_t st7789v2_configure(const st7789v2_cfg_t* cfg);
const st7789v2_cfg_t* st7789v2_get_cfg(void);

/* Overclock flag (al_scr's screen_set_config() calls this). Allowed: the
   device opens at cfg.spi_overclock_hz instead of cfg.spi_clock_hz. If
   already attached, the clock changes now; fails with ESP_ERR_INVALID_STATE
   while a send is in progress. The panel init is not redone. */
esp_err_t st7789v2_set_allow_overclock(bool allow);
bool      st7789v2_get_allow_overclock(void);

/* cfg.subpixel_order. al_scr exposes it as screen_get_subpixel_order(). */
subpixel_order_t st7789v2_get_subpixel_order(void);

/* GPIO, SPI bus (if not already up), device, DMA staging. Idempotent. */
esp_err_t st7789v2_attach(void);
esp_err_t st7789v2_detach(void);
/* Sets the framebuffer byte order for this panel (lcd_set_byteswap).
   Called by al_scr when the panel becomes the active screen. */
esp_err_t st7789v2_select(void);
/* Hardware reset, init sequence, GRAM clear, display on. Attaches first. */
esp_err_t st7789v2_init(void);
/* fb sink: send each run of `front` as one CASET/RASET/RAMWR window. */
esp_err_t st7789v2_send_runs(const uint16_t* front, const fb_run_t* runs, uint16_t n_runs);

dev_sm_t st7789v2_state(void);

/* No read line on this panel. READY means init finished.
   IDLE or PROBE means init has not run yet, which is not "missing". */
esp_err_t probe_st7789(void* ctx);

#ifdef __cplusplus
}
#endif
