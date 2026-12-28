# Things only you can do

These are blocked on a decision, a build change, or hardware. The code around them is already in the tree.

## Filesystem

- [ ] **exFAT.** Detection works. Mount does not. In your ESP-IDF install, open `components/fatfs/src/ffconf.h` and set `#define FF_FS_EXFAT 1`. Rebuild the fatfs component. After that, a >32 GB card and a >4 GB file should mount. Until then the probe marks exFAT as raw.
- [ ] **LittleFS.** The component is not in `main/idf_component.yml`. If you want it: `idf.py add-dependency "joltwallet/littlefs^1.14"` and enable `CONFIG_LITTLEFS_SDMMC_SUPPORT`. Mount and format calls are already written; they no-op until the component is present.
- [ ] **ext4 write.** Read, directory list, and journal-dirty check work from raw sectors. Writing needs the lwext4 library copied into the tree and pointed at the block layer. See the note below. Do this only if you actually want to create or modify ext4 files on the watch.
- [ ] **USB host MSC.** The block ops are compiled. They return not-supported until the USB host MSC component is added and a stick is attached. Device-mode MSC (exposing the card to a PC) is a separate path and also needs the TinyUSB MSC config turned on.

## Hardware / boot

- [ ] Confirm a real SDXC card (>32 GB) enumerates and reports capacity. The driver claims it does. One card on the bench settles it.
- [ ] If you want the card to appear as a USB drive when plugged into a PC, enable TinyUSB MSC in menuconfig and decide the mutual-exclusion rule (local mount vs host mount). The claim/release functions exist.

## Not blocked on you

Probe, MBR/GPT walk, FAT mount, reformat (wipe and in-place), ext4 inspection, and the state machines are in the tree and do not need a decision.

---

## What "lwext4 vendored" means

lwext4 is a C library that implements ext2/ext3/ext4 for microcontrollers. It is not part of ESP-IDF. "Vendored" means we copy its source into this repo (usually under `third_party/lwext4`) instead of depending on a package manager or a system install.

Why vendor it:
- ESP-IDF has no ext4 component.
- The library is small and has no heavy dependencies.
- We need to point its block-device callbacks at our `fs_block` layer so it reads and writes through the same SD/USB path as everything else.

What you would actually do:
1. Clone https://github.com/gkostka/lwext4 into `third_party/lwext4`.
2. Add its sources to the CMake build.
3. Write a thin adapter that implements lwext4's `ext4_blockdev` using `fs_block_read` / `fs_block_write`.
4. Call its mount function when the probe says ext4.

Until that adapter exists, ext4 stays read-only analysis. That is intentional. Writing ext4 from a watch is optional; reading a Linux-formatted card is the useful part.

## Display (ST7789V2 / framebuffer)

Rewritten December 2026; see `hardware/drivers/lcd/fb/fb_notes.md` and `hardware/drivers/lcd/st7789v2/st7789v2_notes.md`. Not yet run on hardware.

- [ ] **First hardware run.** Check, in this order: boot log shows `st7789v2: ready: SPI 40000 kHz (asked 40000, overclock off)` and `lcd_spi_io: open: host 2, 40000 kHz`; the screen is black (GRAM clear) before anything is drawn; the boot log (dplbs `[SCREEN]` stage) is visible; the window environment draws and updates; no `present: previous push still running` warnings; no WDT resets.
- [ ] **SPI clock: 40 MHz, or 80 MHz with the overclock flag.** The datasheet limit is 62.5 MHz (16 ns write cycle). The S3 SPI source is APB 80 MHz and is only divided by whole n, except that a request above 60 MHz runs at 80 MHz directly. 60 MHz is therefore not available: asking for 60 gives 40. Default is 40 MHz (in spec). `screen_set_config(&(ScreenConfig){ .allow_overclock = true })` asks for 80 MHz, ~28 % over spec; this unit ran at 80 MHz before. Check the boot log line `st7789v2: ready: SPI ... kHz` for the real clock, and look for noise or wrong pixels on long wires.
- [ ] **Slower fallback, 26.7 MHz (80/3).** If the panel shows noise even at 40 MHz (long wires, weak drive), set `st7789v2_cfg_default.spi_clock_hz` to 26666666 and leave overclock off.
- [ ] **test RAMCTRL little-endian: fill 0xF800 unswapped, expect red.** Set `byte_order = ST7789V2_BYTE_ORDER_LITTLE_ENDIAN` in `st7789v2_cfg_default`, boot, `fb_clear(0xF800)`. Red means the panel takes the low byte first and the draw-time byte swap can go (the framebuffer then holds host order). Blue-green means the ENDIAN bit does not work on this module; keep the default.
- [ ] **Init sequence vs Waveshare.** VCOM (0xBB), gamma (0xE0/0xE1) and power (0xD0) are the old values, not Waveshare's for this 1.69" module. Compare colors and contrast against the Waveshare sequence and keep whichever looks right.
- [ ] **TE pin on the next board spin.** The panel has a tearing-effect output (command 0x35 enables it). Route it to a GPIO so a push can start at vertical blank. Without it, a full-screen change can show one torn frame.
- [x] **Panel probe.** `probe_st7789` in `st7789v2.c` replaces the weak stub. READY or SLEEP is present. ERROR is a failure. IDLE or PROBE returns not-finished, and the device table treats that as not a rescue. The panel has no read line.
- [x] **`fb_draw_text` transparency and wrap length** are accepted and ignored. Background blocks work now. (Text step 2: `transparency` was 0 everywhere and is removed; the wrap length is now a box width, `fb_draw_text_box`.)
- [ ] **Look at the wrapped boot text on the panel.** The boot mode description (`boot_mode_select.c`, box 230 x 76 from y 180) and the boot_ui detail line (box 230 x 22 from y 48) now wrap at word breaks. Pick a long description and check that the lines stay above the hint line and the device list.
- [ ] **Subpixel stripe order (micro font).** The order is `st7789v2_cfg_default.subpixel_order` in `hardware/drivers/lcd/st7789v2/st7789v2.c` (default `SUBPIXEL_ORDER_RGB`, unverified). MADCTL 0x00 only sets the order in memory, not the physical stripes. Draw 1 px wide columns of pure red, green and blue next to each other (`fb_rect` 1 px wide with 0xF800, 0x07E0, 0x001F), and a line of `ft_micro_sp_5x9` text. Look with a loupe or a phone macro shot: if red is the left stripe of each pixel, keep RGB. If blue is the left stripe, set the driver config to `SUBPIXEL_ORDER_BGR` (`.subpixel_order = SUBPIXEL_ORDER_BGR` in `st7789v2_cfg_default`). Text with the wrong order has colored fringes and looks blurry.
- [ ] **really-small-font license.** tangmi/really-small-font has no license, so I did not take anything from it. The micro font is Tamzen 5x9 (same glyphs it uses, permissive license) with our own subpixel drawing. If you want its color balancing (dim R/G to B, gamma per channel), ask the author for a license or write our own.
- [ ] **DejaVu render mode.** The DejaVu fonts use FreeType's hinted mono render (`--render mono`) because the threshold render looked uneven. Look at `fonts/blitmaps/preview/bm_dejavu_mono_12.png` and say if you want the other.
- [x] **Text step 2.** Inline icons in text (images as glyphs), formatting: wrap, alignment, color spans; split `fb_draw_text` into a layout layer above the glyph walk (plan in `fb_notes.md`, 2026-12-08); a large vector display font through nanosvg (`third_party/nanosvg`), rasterized to a blitmap at load time or drawn directly. (Done on the host 2026-12-08: icon sets `blitmap.sh icons`, `fb_text_layout`/`fb_draw_text_box` with alignment and color spans, the shape/layout/raster split, and `vfont` + `vf_display` rasterized at load time. Notes: `fb_notes.md`, `blitmap_notes.md`, `vfont_notes.md`. Not built with IDF yet.)
- [ ] **Text markup v2.** Spec written (`hardware/drivers/lcd/fb/text_markup_spec.md`, 2026-12-08); waiting on the open questions in its section 12. Independent quick fix: `fb_text_style_t.markup` defaults to true, so any caller's external text can carry ESC color commands (spec section 1, item 2).
- [ ] **Check vfont on the watch.** IDF build with `components/nanosvg`, the time of `vfont_build` at 32 and 48 px on the S3, and where nanosvg's own `malloc` lands (`vfont_notes.md`).
- [ ] **SSD1351 driver** is ported to the new structure but not in the build and never tested.

### Recommended IDF settings

I did not change `sdkconfig`. These are what the display code assumes or works better with. Suggest putting them in `sdkconfig.defaults` so a fresh checkout builds the same way (the committed `sdkconfig` has `CONFIG_SPIRAM` unset and `CONFIG_FREERTOS_HZ=100`):

```
CONFIG_SPIRAM=y
# use the mode of your module's PSRAM: octal on R8 modules (e.g. N16R8), quad on R2 modules:
CONFIG_SPIRAM_MODE_OCT=y
CONFIG_SPIRAM_SPEED_80M=y
CONFIG_FREERTOS_HZ=1000
CONFIG_SPI_MASTER_ISR_IN_IRAM=y
# optional, a little less latency per SPI transaction:
CONFIG_SPI_MASTER_IN_IRAM=y
```

- [ ] `CONFIG_SPIRAM=y` is required: both framebuffers (2 x 131 KB) are PSRAM-only. Without it `framebuffer_alloc()` returns `ESP_ERR_NO_MEM`.
- [ ] `CONFIG_FREERTOS_HZ=1000`: at 100 Hz, `pdMS_TO_TICKS(n)` is 0 for n < 10, so `vTaskDelay(pdMS_TO_TICKS(1))` (used in `UpdateAll`, `MWenv.cpp`) is a plain yield and any wait under 10 ms is no wait. The new display code rounds short waits up to one tick, but other code does not.

## Design and planning

- [ ] Make a Signalis-like UI moodboard to inform design patterns for the visual surface.
- [x] **Master list.** `MASTER_TODO.md`. The open hole recorded there is event listen: a function on a wake, then sleep. `wake_subscribe` only resumes an app.
- [ ] **Expansion port spec (flagship feature).** Write `expansion_port_spec.md` before the board spin locks pins, and share it with the phone designer so both devices match. Cover: pinout (current J8: 3V3, GND, SDA, SCL, GPIO5, GPIO6; consider 8 pins with `INT` and `DET`), 3.3 V logic, 3V3 current budget, backfeed protection, GND mating first; port on its own I2C bus (`i2c_2`); dumb I2C sensors identified by read-only scan + chip ID register, never magic-byte writes; smart accessories identify over a UART hello + header (magic, version, vendor/product ID, capabilities, CRC); alternate modes (e.g. SPI) only when the accessory owns the whole port, with timeout/`DET` fallback to UART.

## Next board spin

- [ ] **Fuel gauge.** Bare MAX17048. I2C 0x36. Single cell. No sense resistor. Not on the current board.
- [ ] **Charge CE.** TP4056 CE pin to a GPIO. Active low. Policy stops charge at 95%.
- [ ] **Buzzer.** One GPIO. Beep on full.
- [ ] **LED.** GPIO 48. Yellow while charging. Off when full or idle. Red only on a fault, not on low battery.
- [ ] **LED breakout.** Through-hole pins on the onboard LED data line so a strip or more LEDs can plug in. Same GPIO 48 chain.

