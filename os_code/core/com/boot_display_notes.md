# boot display notes (boot_ui, boot_mode_select, dplbs, hw_report)

December 08, 2026, 03:05 CST

Goal: follow the display driver rewrite (`hardware/drivers/lcd/fb`, `st7789v2`, `al_scr`).

Changes:
- `boot_ui.c`: was not in `main/CMakeLists.txt` (dplbs.c calls it: link error). Added. It declared `fb_draw_text` and `refreshScreen` itself with a wrong signature (x, y, width, ... , font as int); it now includes `fb_draw.h` / `al_scr.h` and passes the real arguments and `ft_AVR_classic_6x8`.
- `boot_mode_select.c`: the early mode-select screen called `lcd_init_simple()` before any SPI device existed, and used `font_avr_classics`, which is not defined anywhere. It now allocates the framebuffer, selects the onboard driver and calls `screen_init()` (the panel driver brings up its own bus), uses `ft_AVR_classic_6x8`, and shows frames with `refreshScreen()`.
- `dplbs.c` SCREEN stage: selects the onboard driver and runs `screen_init()` before `boot_ui_begin()`. Before this no driver was set during dplbs, so `refreshScreen()` did nothing and the boot log never reached the panel.
- `hw_report.c`: include moved to `fb/fb_draw.h`.

Why: these paths drew into the framebuffer but could never show it, or did not compile or link.

Verification: `clang -fsyntax-only` with stub IDF headers, no new errors compared with the previous commit. Not run on hardware. Note: dplbs.c also calls `os_conf_load` and `bootloader_final_app`, which are `static` in `tusb_hid_example_main.cpp`; that link problem is not part of this change and is not fixed.


December 08, 2026, 17:30 CST

Goal: move the boot screens to the text step 2 API (`hardware/drivers/lcd/fb/fb_notes.md`).

Changes:
- `boot_mode_select.c`: `mode_text()` draws one line (6x8 font on black). The selected mode's description is drawn with `fb_draw_text_box` in a 230 x 76 box from y 180, so it wraps at word breaks above the hint line at 260. Before, 230 was passed as a wrap width that the renderer ignored, and a long description ran off the right edge.
- `boot_ui.c`: `boot_text()` draws one line. The detail line wraps in a 230 x 22 box from y 48 (two lines, above the device list at 72); it was the same ignored wrap width before. Stage, status and device lines stay single lines.
- `hw_report.c`: `report_line()`. The wrap length 20 it passed was not a pixel width ("hardware" alone is 48 px) and was never used; the lines stay single lines.
- `Fboot/bootfunctions.cpp` (i2c scan title and labels) and `tusb_hid_example_main.cpp` ("booting"): argument change only, angle 90 through `style.angle`. Their wrap length 40 is narrower than the text, so honoring it would have split the words; dropped.

Why: the old 11-argument `fb_draw_text` is removed.

Verification: clang syntax check with the stub headers, no new errors against the previous commit. Not run on hardware.

December 20, 2026, 23:20 CST

Goal: show a boot splash with the Trifractal logo, drawn from its vector paths.

Changes:
- `boot_splash.c` / `boot_splash.h` (new): `boot_splash_draw()` clears to black and draws "trifractal labs" (6x8 font, size 2), the logo in a 128 x 128 box centered horizontally (x 56, y 70), "oiriaOs v2.6.x" (size 2) and "2026 December 20" (size 1), then `refreshScreen()`. `boot_splash_show()` does that and waits `hold_ms`.
- The logo is procedural, no image in flash. Geometry comes from `trifractal_logo_clean.svg` (3 primary eyes), stored as quarter-pixel vertices of the 128 box: 3 eye frames of 4 points and 3 stars of 48 points, 624 bytes of tables. The purple and red rings are two filled `fb_circle` calls each (outer color, then background inside). Each eye frame is 4 lines a -> b; `draw_stroke()` thickens each line to the SVG stroke width (3.16 px) with round caps by testing pixel centers against the segment. Each red iris is a filled `fb_circle`. Each black star is an even-odd polygon fill with horizontal `fb_line` spans.
- Strings, colors, text sizes, y positions and the hold time are in `boot_splash_cfg` in `boot_splash.c`. The version and release date are placeholders, because the repo has no OS version or release date yet.
- `dplbs.c` SCREEN stage: calls `boot_splash_show()` after `boot_ui_begin()` and before `boot_ui_stage("[SCREEN]", ...)`. The splash holds for 1500 ms, then the boot log draws over it. A failure is logged and boot continues. Puppet boots skip the SCREEN stage, so they show no splash. Periodic wakes do not enter dplbs.
- `main/CMakeLists.txt`: added `boot_splash.c`.

Why: the logo is vector and the framebuffer already has line and circle primitives, so a stored bitmap or an msvg parser is not needed.

Verification: host build with gcc against the fb host-test stubs and the real fb_core/fb_draw/fb_text sources; the rendered 240x280 frame was checked against the SVG. Not built with ESP-IDF (not installed on the box) and not run on hardware.
