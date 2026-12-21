# st7789v2 notes

December 20, 2026, 21:40 CST
- The panel probe had to mean "init worked", not "an ID byte came back".
- `probe_st7789` returns OK for READY or SLEEP, FAIL for ERROR, and ESP_ERR_NOT_FINISHED for IDLE or PROBE.
- This panel has no MISO. A probe before init is not a missing panel, and it must not enter rescue.


December 08, 2026, 12:51 CST

## Overclock flag

- `st7789v2_cfg_t` has `spi_overclock_hz` (80000000) and `allow_overclock` (default false) next to `spi_clock_hz` (40000000, in spec).
- Why a flag and not 60 MHz: the S3 SPI source is APB 80 MHz (or XTAL). `spi_ll_master_cal_clock()` divides by whole n, and a request above 60 MHz is not divided (80 MHz). A request of exactly 60 MHz gives 40 MHz. So the choices are 80, 40, 26.7 ... MHz.
- `st7789v2_set_allow_overclock(bool)` / `st7789v2_get_allow_overclock()`. It overrides `cfg.allow_overclock`. The SPI boot stage attaches the panel before any screen is selected, so if the device is already open the clock is changed on the live device through `lcd_spi_io_set_clock()` (remove and re-add the SPI device; bus and staging stay). It fails with `ESP_ERR_INVALID_STATE` while a send holds the bus, and then the flag is left as it was.
- `st7789v2_init()` logs `ready: SPI <actual> kHz (asked <n>, overclock on/off)` using `spi_device_get_actual_freq()`.
- al_scr reaches it through the new `ScreenDriver.set_config` hook.

December 08, 2026, 03:00 CST

Goal: the ST7789V2 driver is panel code only (reset, init, windows, SPI). Framebuffer, dirty tracking and drawing moved to `hardware/drivers/lcd/fb`. The SPI transport is `hardware/drivers/lcd/lcd_spi_io`.

## Renames (git mv, history kept)

| Old | New |
|-----|-----|
| `st7789v2/lcDriver.c` | `st7789v2/st7789v2.c` (panel part) + `fb/fb_core.c` + `fb/fb_draw.c` |
| `st7789v2/lcDriver.h` | `st7789v2/st7789v2.h` (panel part) + `fb/fb_core.h` + `fb/fb_draw.h` + `fb/enums_fb_draw.h` |
| `st7789v2/lcdriverAddon.cpp/.hpp` | `fb/fb_draw_ptext.cpp/.hpp` |
| `st7789v2/lcd_color.c/.h` | `fb/lcd_color.c/.h` |
| `st7789v2/t_shapes.h` | `fb/t_shapes.h` |

## Changes

- `structs_st7789v2.h`: `st7789v2_cfg_t` (pins, clock, offsets, staging size/count, byte order, MADCTL, reset and init delays, clear color). Defaults in `st7789v2.c`, each commented. `st7789v2_configure()` replaces it before attach.
- `enums_st7789v2.h`: `st7789v2_byte_order_t`. `st7789v2_cmds.h`: command bytes.
- SPI clock 40 MHz. The datasheet write cycle (TSCYCW) is 16 ns min, so 62.5 MHz max. The S3 SPI clock is 80 MHz / n: 80 MHz is out of spec, 40 MHz is the fastest in-spec value. The old request of 76 MHz was rounded up to 80 MHz by `spi_ll_master_cal_clock()` (anything above 60 MHz uses the 80 MHz source directly).
- Byte order: one option. `BIG_ENDIAN` (default, as before): RAMCTRL ENDIAN=0, framebuffer holds swapped pixels (`lcd_byteswap = true`). `LITTLE_ENDIAN`: RAMCTRL (0xB0) parameter 2 bit D3 = 1, framebuffer holds host order (`lcd_byteswap = false`). Untested; `ashtodo.md` has the test.
- Init: same panel tuning values as before, in a const table. RAMCTRL is now sent. The whole 240x320 GRAM is cleared before DISPON, so power-up noise is not shown. Backlight on after init.
- Send (`st7789v2_send_runs`, the fb sink): one CASET/RASET/RAMWR per dirty run, then the run's rows streamed through 2 ping-pong DMA staging buffers of 4800 B (10 full rows). The old push set an 8-row full-width window per chunk.
- `st7789v2_attach()` brings up its own bus (SPI3) and device, idempotent. `Fboot/bootfunctions.cpp` `lcd_spi_set()` calls it, so the early mode-select screen and the SPI boot stage do not fight over the bus.
- Removed: `lcd_init_simple`, `lcd_refresh_screen` (its FPS sleep is gone; the compositor already paces frames), `lcd_refreshScreen`, `lcd_fb_display_framebuffer`, `framebuffer_swap`, `framebuffer_back`, `framebuffer_allocd`, `buffer_swap_pending`, `spi_lcd`, `fpsLimiterTarget` (unused), the `lcd_init_angry` prototype (never defined).

## Why DMA was slower before (hypothesis, not measured)

The earlier "DMA way" being slower than polling fits these causes, most likely first:
1. The framebuffer is in PSRAM, which the S3 SPI DMA cannot read. `spi_master` then allocates an internal bounce buffer and copies the data for every transaction (`setup_priv_desc`), then frees it. With small chunks that malloc/copy/free dominated.
2. Nothing overlapped: one transaction was queued and waited for, so the CPU copy and the wire time added up instead of overlapping. Queued transactions also pay interrupt and queue overhead that polled ones do not.
3. Every 8 rows the window was set again (6 more polled transactions) and CS toggled.
4. If the polled path ran at the rounded-up 80 MHz and the DMA path at a lower clock, the polled path was faster for that reason alone.
The new path avoids 1 to 3: staging buffers are internal and allocated once, the gather for the next chunk runs while the current one is on the wire, and the window is set once per dirty run.

## Verification

`clang -fsyntax-only` with stub IDF headers (no new errors in any changed file compared with the previous commit). Not built with ESP-IDF. Not run on hardware; see `ashtodo.md` for the first-run checklist.


December 08, 2026, 16:05 CST

Goal: the panel's subpixel stripe order in the panel config.

Changes: `st7789v2_cfg_t.subpixel_order` (`subpixel_order_t`), default `SUBPIXEL_ORDER_RGB`, unverified: MADCTL 0x00 sets the RGB order in memory, not on the glass (ashtodo.md). `st7789v2_configure()` rejects values out of range. `st7789v2_get_subpixel_order()` returns it; al_scr exposes it as `screen_get_subpixel_order()`. To change it after the test pattern, edit `st7789v2_cfg_default` in `st7789v2.c`.
