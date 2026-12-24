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

December 24, 2026, 16:10 CST

Goal: replace the static Trifractal-only boot splash with the final OIRIA OS logo, Variant B v2, and play the v3 fade-only boot storyboard once.

Changes:
- `boot_logo_data.h` (new): the shapes of `assets/logo/oiria-logo-b-v2.svg` as filled polygons, circle strokes and outline polygons, in 1/16 SVG units. Strokes with round joins (eye frames, pupil outlines) and the miter-joined S were converted to outline polygons when the header was generated. The # outline is the bold monospace glyph the SVG names, placed at the SVG text position. 1067 points, 32 contours, 27 shapes, about 4.7 KB of tables. Groups: rails, I, R, I, A, V/O/S, #, emblem. Also the layout constants, the rail wipe clip formulas and the 12 slide offsets.
- `boot_splash.c`: the old 128 x 128 Trifractal splash (rings, eye strokes, stars, "trifractal labs", version and date lines) is replaced. Each shape is rasterized with 4 x 4 coverage samples per pixel and blended in RGB565 by coverage times element alpha. The emblem is composited at full opacity in a 64 x 64 scratch (color + coverage, 12 KB static RAM) and then blended with the emblem alpha, so its overlapping parts fade as one group. The pupils stay black as in the SVG. The rails are clipped vertically for the wipe: the left clip starts at the emblem's left edge and moves left, the right clip starts at the emblem center and moves right, both linear over 12 steps. Pixels are written directly with `lcd_color()`; `fb_clear()` marks the screen dirty.
- Animation: 143 frames of 30 ms from `assets/logo/storyboard.md`, played once. Phase 1 fades the centered emblem in (alpha f/10), phase 2 holds, phase 3 slides it horizontally into the O slot with the ease-out cubic lookup table, phase 4 wipes the rails, phase 5 fades I, R, I, A with 11-frame fades staggered by 4, phase 6 fades V, # and OS together, phase 7 holds 45 frames, phase 8 fades everything to the background over 11 frames, phase 8b shows the background for 6 frames. A frame identical to the previous one is not redrawn or sent again (81 presents instead of 143). Frame pacing uses `vTaskDelayUntil`.
- `boot_splash_cfg`: `animate` (default true), `frame_ms` (30), `fade_out` (default true; false stops after the hold on the full lockup), `hold_ms` (static mode only, 1500), `version_text` (default "#"; empty draws nothing; other text is drawn in the 6x8 font), and the background #08080c, ice #eef4ff, purple #7a00e6, red #e01b24 and pupil #000000 colors.
- `boot_splash_draw()` draws the complete final lockup at full alpha. `boot_splash_show()` plays the animation or the static lockup. The call in the `dplbs.c` SCREEN stage is unchanged.
- `boot_splash.h`: comments updated.
- `MASTER_TODO.md`: the boot logo animation item is checked, with a note that it is procedural C, not runtime MicroSVG.

Why: the logo is vector, so it is drawn from its shapes instead of a stored image or GIF, and the storyboard asks for alpha fades, a horizontal slide and a rail wipe only.

Verification: host build with gcc -Wall -Wextra -Werror against the fb host-test stubs and the real fb_core/fb_draw/fb_text sources, no warnings. The static lockup and all 143 frames were rendered from the real `boot_splash.c` and compared with `oiria-logo-b-v2.png` and the storyboard GIF: letter shapes (full-height R stem, A without crossbar), pupils, rails, V, # and OS match, and the slide and wipe extents follow the GIF. Host tests fb, fb_block, gfx_raster_i16 and wake/res pass. Not built with ESP-IDF and not run on hardware.

December 24, 2026, 16:15 CST

Goal: remove the seams where the I, R, I, A stems join the top and bottom rails while they fade.

Changes:
- `boot_splash.c`: the rails, traces and I R I A are one icy-white layer. Each shape adds its coverage times its alpha to a band buffer (one byte per pixel, rows 104..175, 240 x 72 = 17280 bytes static RAM), keeping the maximum where shapes overlap, and the layer is blended over the background once. Before, each shape was blended separately, so a fading letter dimmed the full-white rail where its stem crosses it (phase 5), and in the fade-out the joint was blended twice and came out brighter than the rail and the stem (phase 8).

Why: overlapping shapes of the same color must not be blended twice; the strongest opacity at a pixel is the opacity of the union for these joints.

Verification: host build with gcc -Wall -Wextra -Werror, no warnings; sanitizer run over all 143 frames clean. Zoom crops of frames 55 and 131 show the rails unbroken where the stems meet them, and the fade-out joints at the same brightness as the rails and stems. V, # and OS in frame 131 are unchanged. At full alpha the static lockup differs from the previous render only in 20 antialiased edge pixels at the joints, by at most a small shade. Host tests fb, fb_block, gfx_raster_i16 and wake/res pass. Not built with ESP-IDF and not run on hardware.
