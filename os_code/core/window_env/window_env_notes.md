# window_env notes

December 06, 2026, 22:30 CST

Goal: fullscreen hides the other windows and stops updating them. It no longer destroys them. Hidden and registered are separate states. Add a system background surface.

Bugs found (checked in the code on main at 39e5dbd):
1. `make_window_fullscreen()` erased every other window from `WindowManager::windows`, including the toolbar window. `restore_from_fullscreen()` loops over `windows` to resume windows, but they were no longer in it. The watch face and the toolbar never came back.
2. `UpdateAll()` erased every window with `IsWindowShown == false` on each frame. "Hidden" meant "destroyed". No window could be hidden and still alive.
3. `SetToolbarActive(true)` only registers the toolbar window when `toolbar_win_` is null. After fullscreen the toolbar had been erased but `toolbar_win_` was still set, so it was never registered again.
4. `app_launcher_menu::on_start()` called `SetToolbarActive(false)` before `make_window_fullscreen()`. The window manager then saved "toolbar off" as the state to restore.
5. There was no background surface. `unregisterWindow()` and `Window::set_position()` called `fb_clear(0x0000)`, which wiped the screen and did not mark the other windows dirty.

Changes:
- New `enums_window_env.h`: `WindowVisibility` (`WIN_VIS_SHOWN`, `WIN_VIS_HIDDEN`, `WIN_VIS_SUSPENDED_BY_FULLSCREEN`, `WIN_VIS_COUNT`). The transitions are written in the header.
- New `structs_window_env.h`: `BackgroundCfg` and `WENV_BG_TILE_SIZE`.
- `Window::IsWindowShown` is removed. Replaced by a private atomic `visibility_`, `get_visibility()`, `is_shown()`, `hide()` and `show()`. All uses were updated: `MWenv.cpp`, `Canvas.cpp`, `mwenv_dom_pack.cpp`. No code outside `window_env` used it.
- `hide()` on a suspended window sets `HIDDEN`, so fullscreen restore does not show it. `show()` on a suspended window does nothing; fullscreen restore shows it.
- `HaltDrawing()` / `ResumeDrawing()` keep one meaning: freeze a window's drawing while it stays visible. The window manager no longer uses them to hide windows. The comment in `MWenv.hpp` says so.
- Only `unregisterWindow()` removes a live window from `windows`. `PruneDeadWindows()` and `UpdateAll()` remove null entries only. `registerWindow()` returns false for a window that is already registered.
- Fullscreen is a draw filter. `make_window_fullscreen()` saves the window's layer, position, size and borders, hides the toolbar, and sets every other shown window to `SUSPENDED_BY_FULLSCREEN`. A window registered during fullscreen is suspended too. `is_drawable()` is the single rule that `UpdateAll()` and `rebuild_vis_cache()` use, so only the fullscreen window is drawn and hit-tested.
- `restore_from_fullscreen()` restores the saved window state, sets only suspended windows back to `SHOWN`, clears the filter, restores the toolbar state saved before fullscreen, repositions, re-sorts, and calls `request_full_redraw()`.
- `unregisterWindow()` of the fullscreen window ends fullscreen first. `make_window_fullscreen()` of a second window ends the first fullscreen first. It returns with an error log for a window that is not registered.
- Removed `vTaskDelay(50)` and the direct `win->WinDraw()` call from `make_window_fullscreen()`. They were there to let the compositor task finish a frame before the other windows were erased. Nothing is erased now, and `UpdateAll()` is the only code that writes the framebuffer, so it draws the fullscreen window on its next frame.
- Background surface, owned by `WindowManager`, not in `windows`, not in `vis_cache`. `window_at()` still returns `nullptr` over it. API: `set_background(const BackgroundCfg&)`, `get_background()`, `request_full_redraw()`. `set_background()` rejects `Transparent` and `count` with `ESP_ERR_INVALID_ARG`. The compositor task applies the config and draws it first in a frame where it changed. Windows drawn in that frame are marked dirty. It is skipped while an opaque fullscreen window covers the whole screen. The default config is solid black, which is what the old `fb_clear(0x0000)` produced. Pattern tiles are generated with `lcd_color()` because `blit_tile_clipped()` writes raw words into the framebuffer.
- `Window::set_position()` and `unregisterWindow()` call `request_full_redraw()` instead of `fb_clear(0x0000)`.
- Layers: `BACKGROUND_LAYER` (0) and `APP_LAYER_MIN` (1) are new. `registerWindow()` moves a window at layer 0 to layer 1 and logs a warning. `WindowCfg::Layer` defaults to `APP_LAYER_MIN`. `OS_LAYER` is not checked in `registerWindow()`, because the toolbar and the keyboard app use `claim_os_layer()`.
- Callers: all apps that set `.Layer = 0` now use `APP_LAYER_MIN`. `app_menu.cpp` no longer calls `SetToolbarActive(false)` before fullscreen. `MS_browserapp.cpp` no longer calls it after fullscreen. The window manager does both.
- `MWenv.cpp` now includes `icons/adafruit_icons.h` and `icons/icon_draw.h`. The toolbar code used `epd_bmp_wifi_full`, `epd_bmp_bat_full` and `icon_draw_1bit` without including them.
- `readme.md` and `window_env/README.md` updated.

Why: the author's intent is that fullscreen hides windows and stops updating them. Deleting them also lost them, so they could not be restored. A background needs its own place in the frame order so that it can be repainted without erasing other windows.

Behavior changes for apps:
- A window at layer 0 is placed at layer 1 (warning in the log).
- After a fullscreen app closes, the other windows and the toolbar return.
- Moving or unregistering a window repaints the background and every window. Before, it cleared the screen to black.
- `IsWindowShown` no longer exists. Use `is_shown()`, `hide()`, `show()`.

Verification level: not built with ESP-IDF (`idf.py` is not installed on the machine that made this change). `MWenv.cpp` and the edited app files were run through a host `clang -fsyntax-only` with stub ESP-IDF headers. The only errors left came from the stubs (ULP symbols, some `ESP_ERR_*` constants) and from `Canvas.cpp` lines 295-296 (`m_zone_n`, `kMaxZones`, `m_zones`), which fail the same way on main. Nothing was run on the device.

Not done, follow-ups:
- Skipping windows that are fully covered by an opaque window (not fullscreen) is not implemented.
- `windows` has no lock. `UpdateAll()` sorts and iterates it on the compositor task while app tasks call `registerWindow()`, `unregisterWindow()` and `make_window_fullscreen()`. This was already the case.
- `PsramBackgroundTile` windows (non-solid fills in `Window::WinDraw()`) do not byte-swap their tile colors. The background surface does. Not changed here.
- `keyboard.cpp`, `MS_healthapp.cpp` and `MS_settings.cpp` call `Window` constructors and `WindowManager::add_window()` / `remove_window()` that do not exist. They do not build on main. Not changed here.
- `appManager::set_focused_app()` sets the focused window to `FULLSCREEN_LAYER`. A suspended window that gets focus stays suspended.
- `RepositionAllWindows()` also moves the toolbar window.

---

December 07, 2026, 13:20 CST

Goal: real background rendering. The background is still not a window. It can be solid, a repeating tile (the same `PsramBackgroundTile` technique the windows use), or a procedural field, with overlay curves on top. It is repainted only where pixels are exposed.

Changes:
- New `enums_wenv_background.h`: `BgMode` (Solid, Tiled, Field) and `BgCurveType` (Line, QuadBezier, Parabola, Circle, Arc).
- New `ui/ui_style_role.h`: `ui_style_role_t` (bg, fg, accent, border, highlight). `ui_style.h` gained `ui_style_role_color()`.
- `structs_window_env.h`: `BackgroundCfg` replaced. Old fields `pattern`, `primary`, `secondary` (raw RGB565) are gone. New fields: `mode`, `ramp` (`BgRampRoles`: lo, hi, edge, overlay as theme roles), `tile_pattern`, `field` (`BgFieldCfg`: `uv_scale`, `zone_w_log2`, `zone_h_log2`, `bands`, `contour_edges`, `dither_fill`, up to 8 Gaussian blobs and 4 sin*cos waves), `curves[8]` + `curve_count` (`BgCurveCfg`). Also `BgPalette` (resolved colors) and the capacity constants. Defaults give solid black, as before.
- New `wenv_background.hpp/.cpp`:
  - `WenvBackground` renderer. `apply()` does all setup work: tile bake (generated in host order, then byte-swapped once with `lcd_swap_buffer()`), field grid, parabola-to-Bezier conversion. `draw_rect()` is integer only.
  - Field: the screen is split into zones (16x16 by default, 16..64 px, powers of two). `build_field()` evaluates the field (float `expf`/`sinf`/`cosf`) only at zone corners, normalizes to Q12 and stores it in a 16x19 grid (608 bytes). Per pixel, `field_band_row()` interpolates bilinearly in integer, stepping across each zone with one add. The corners are shared by neighboring zones, so the field is continuous and there are no seams. Band = (z * bands) >> 12. A pixel is a contour pixel when its band differs from the pixel to the right or below (one pixel of margin is evaluated). Other pixels are Bayer-dithered between the lo and hi roles, with a density per band.
  - `WenvBgDamage`: exposed rects from any task (spinlock), active for `WENV_FB_BUFFER_AGE` (2) frames because the ST7789V2 driver of that time double-buffered and swapped after every frame (removed December 08, 2026; see below). More than 8 new rects in a frame become one full repaint.
  - `WenvRect` helpers including `wenv_rect_subtract()` (old minus new, up to 4 rects) and `wenv_bg_palette()`.
- New `wenv_bg_presets.hpp/.cpp`: `wenv_bg_preset_solid()` (the default), `wenv_bg_preset_topography()` (three blobs + 0.5 sin x cos y, dithered bands, contours, one rotated parabola and two arcs), `wenv_bg_preset_contours()`. None is enabled. To try one: `WindowManager::getInstance().set_background(wenv_bg_preset_topography());`. To go back: `set_background(wenv_bg_preset_solid())`.
- `MWenv.hpp/.cpp` (`WindowManager`):
  - `set_background()` validates (`ESP_ERR_INVALID_ARG`) and hands the config to the compositor under a spinlock. `get_background()` returns the last requested config.
  - New `set_theme()` / `get_theme()`: the style the background roles resolve against (default `ui_style_dark()`). A theme change keeps the field grid and only re-colors. Windows keep their own `style`.
  - New `draw_background_rect(x, y, w, h, palette_override)`: compositor task only. A transparent panel can call it for its own rect from its `WinDraw()`, with a palette from `wenv_bg_palette()` to tint the background.
  - New `invalidate_background_rect()` and `invalidate_exposed(old, new)`.
  - `UpdateAll()`: applies a pending config/theme (full repaint), paints the damage rects, then in the window loop marks a window dirty when background was painted under it, or when a window below it redrew over part of it (bounding box of everything drawn so far: one rect test per window, not pairwise). Damage is aged at the end of the frame. Under an opaque fullscreen window nothing is painted and full damage waits.
  - Exposure sources: `Window::set_position()` and `Window::set_size()` (old rect minus new rect), `Window::hide()` (its rect), `unregisterWindow()` (its rect if it was drawn), `SetToolbarActive(false)` (toolbar rect), `RepositionAllWindows()` and `ClampWinToArea()` (they write positions directly, so they now report old minus new). Full repaint: `make_window_fullscreen()`, `restore_from_fullscreen()`, `set_background()`, `set_theme()`, first frame.
  - New `Window::screen_rect()`.
  - Removed `BackgroundSurface`, `draw_background()`, `bg_pending_cfg_`, `bg_pending_`.
  - `RepositionAllWindows()` switch got a `default`.
- The ST7789V2 driver (then one file; this part is now `hardware/drivers/lcd/fb/fb_core.c/.h`): new `fb_mark_rows_dirty(y0, y1)`, a public form of the static `mark_rows_dirty()`. The background writes `framebuffer` directly; without this the delta refresh would not send those rows. The old background relied on `fb_clear()` marking every row.
- `main/CMakeLists.txt`: added `wenv_background.cpp`, `wenv_bg_presets.cpp`.
- `README.md` here, root `readme.md` and `styleguide.md` updated.

Why: a background redrawn in full on every window change costs a full-screen pass and erased windows that did not need it. A field evaluated with `expf` per pixel is hundreds of cycles per pixel; corners plus integer bilinear is a few. Ordered dither and a fixed zone grid depend only on the pixel position, so any rect repaints exactly as the full screen does, which is what makes partial repaint safe.

Verification level:
- Host test (not in the repo build; in `/workspace/oiria-bg-hostcheck` on the machine that made this change) of `wenv_background.cpp` + `PsramBackgroundTile.cpp` + `gfx_raster_i16.c` with a host framebuffer: default is black; for solid, topography, contours, tiled + arc, and 32x64 zones with 32 bands, painting the screen as random disjoint rects, and as 300 random overlapping rects (some partly off screen), gives the same framebuffer as one full repaint; dirty rows match each rect; the topography preset uses only palette colors; a theme change changes colors and moves no pixel; a palette override stays inside its rect and uses only its colors; validation rejects bad zones, bands, counts, parabola, transparent tile, mode and role; `wenv_rect_subtract()` checked pixel by pixel on 20000 random pairs; damage aging, overflow, covered frames and off-screen rects.
- `clang++ -fsyntax-only` with stub ESP-IDF headers on every file that includes `MWenv.hpp`, `structs_window_env.h`, `ui_style.h` or the ST7789V2 driver header: the error count per file is the same as on main (all from the stubs or pre-existing).
- Not built with ESP-IDF. Not run on the device. The per-pixel cost on the S3 was not measured.

Not done, follow-ups:
- Contours follow the bilinear interpolation, so with 16 px zones small closed contours look like polygons. Smaller zones need a larger grid; 16 px is the minimum (`WENV_BG_ZONE_LOG2_MIN`).
- No transparent panel uses `draw_background_rect()` yet. `WIN_OPT_TRANSPARENCY` is still not implemented in `Window::WinDraw()`.
- A window frozen with `HaltDrawing()` does not redraw, so background painted under it erases it. This was also true of the old full repaint.
- `enable_refresh_override` is set by `UpdateAll(force = true)` and never cleared (pre-existing). Such windows draw every frame, so with the new overlap rule every window above them that overlaps them also redraws every frame. Correct, but slower.
- Windows still repaint their whole rect when dirty, not only the damaged part.
- Internal RAM: `WenvBackground` is about 2 KB (field grid 608 B, two band rows 482 B, a config copy), `WenvBgDamage` about 0.2 KB, plus two `BackgroundCfg` copies of about 0.7 KB (the request and the compositor's static copy). All live in the `WindowManager` singleton or as statics, not in PSRAM. Sizes measured on the host (64-bit), the S3 is slightly smaller.
- Window tiles (`Window::WinDraw()` non-solid fills) still are not byte-swapped, and `Window::bgTile` rows are not marked for the delta refresh. Not changed here.
- Pre-existing breakage left alone: `Canvas.cpp` (`m_zone_n`, `kMaxZones`, `m_zones`), and the old Window API in `keyboard.cpp`, `MS_healthapp.cpp`, `MS_settings.cpp`.

December 08, 2026, 02:50 CST

Goal: follow the display driver rewrite (generic framebuffer layer in `hardware/drivers/lcd/fb`, panel driver `st7789v2`). See `hardware/drivers/lcd/fb/fb_notes.md`.

Changes:
- `WenvBgDamage`: each damage rect is painted in one frame. `WENV_FB_BUFFER_AGE`, the per-rect ages and `ACTIVE_MAX` are gone; `full_age_` is now a bool `full_`. `begin_frame()` moves pending rects in; `end_frame()` drops them. Full damage still survives a covered frame.
- `WenvBackground::draw_rect()` marks the rect dirty (`fb_mark_rect_dirty`), not whole rows.
- `core2_push()`: waits in `screen_push_service()` with a timeout (`fb_cfg_default.present_wait_ms`) and feeds the WDT on every pass. It no longer waits on a task notification forever, and does not take `g_display_mutex`.
- `g_display_mutex` removed (definition, `MWenv.hpp` extern, creation in `bootloader_final_app`). The framebuffer layer owns the front buffer through its push token.
- `UpdateAll()` no longer notifies `core2TaskHandle`. `core1_createData` calls `screen_present()` after `UpdateAll()`.
- `fb_draw_text` calls with shifted arguments fixed (window title in `WinDraw`, `draw_toolbar_text()`, two toolbar text calls in `DrawToolBar`): x was passed as `angle`, y as x and the width as y.
- `Window::setupBackgroundTile()`: the tile is converted with `lcd_swap_buffer()` after `generate_pattern()` (host order in, framebuffer order out). The tiled window body is marked dirty after `blit_tile_clipped()`.
- `icons/icon_draw.cpp`: `icon_draw_1bit()` converts the color with `lcd_color()` and marks its box dirty.
- `ui/ui_widget.cpp`: `fill_circle()` calls `fb_circle()` (the old span loop was O(r^2) and skipped the top and bottom rows).
- Includes moved from `st7789v2/lcDriver.h` / `lcdriverAddon.hpp` / `t_shapes.h` / `lcd_color.h` to `fb/fb_draw.h`, `fb/fb_draw_ptext.hpp`, `fb/t_shapes.h`, `fb/lcd_color.h`.
- `bootloader_final_app.snippet.cpp` updated the same way (it is not compiled).

Why: the old driver swapped two buffers, so every pixel drawn in one frame was missing from the other buffer, and the background had to paint each rect twice. The new layer copies dirty rects into a front buffer that mirrors the panel, so the drawing buffer always holds the full last frame.

Verification: host test of the framebuffer layer (`hardware/drivers/lcd/fb/host_test`). `clang -fsyntax-only` with stub IDF headers on `MWenv.cpp` and the other changed files: no new errors compared with the previous commit. Not built with ESP-IDF, not run on hardware.


December 08, 2026, 13:15 CST

Goal: make the background/tile blits faster (row copies instead of per-pixel loops) and fix negative tile positions.

Changes:
- `blit_tile()` and `blit_tile_clipped()` (`PsramBackgroundTile.hpp/.cpp`): coordinates are now signed `int` (were `uint16_t`; a negative position wrapped to ~65535 and the tile was not drawn). Both return `esp_err_t`. New last argument `tile_src_order_t src_order` (new `enums_tile_blit.h`), default `TILE_SRC_FB_ORDER`.
- Clipping is done once: tile rect, clip rect and screen are intersected before copying. Each row is then one `memcpy` (same byte order) or one word-wise byte swap (two pixels per 32-bit access, `__builtin_bswap16` for odd pixels) when the source is host order and the panel wants swapped pixels. No per-pixel bounds checks. Each blit marks its clipped destination rect dirty (`fb_mark_rect_dirty`).
- Callers: `MWenv.cpp` (`Window::WinDraw()` tiled window body) and `wenv_background.cpp` (`draw_tiled()` fallback) no longer cast positions to `uint16_t`. `blit_tile()` had no callers.
- Row run for the tiled background: `PsramBackgroundTile::build_row_run()` builds, for each tile row, that row repeated across the screen width (PSRAM, 16-byte aligned, `SCREEN_W * tileH * 2` B = 15,360 B for 32-row tiles). `blit_row_run()` copies one `memcpy` per screen row for a rect, grid anchored at (0, 0). `WenvBackground::bake_tile()` builds it after baking and swapping; `draw_tiled()` uses it when valid and falls back to per-tile blits otherwise. It is marked invalid if `lcd_byteswap` changed since the build.
- Tile allocation: `heap_caps_aligned_alloc(16, SPIRAM | 8BIT)` instead of `heap_caps_malloc(SPIRAM | DMA)`. The PSRAM heap has no DMA capability in IDF 5.x (see `fb_core.c`), so the old request returned NULL and tiles fell back to solid color. Check on hardware.

Where the assets live:
- Background tiles (`pseudoframebuffer`) and row runs: PSRAM.
- Framebuffer (back/front): PSRAM.
- Icons (`icons/adafruit_icons.h`): `const` 1-bit bitmaps in flash, drawn by `icon_draw_1bit()` pixel by pixel (not through the tile blit). That loop is a candidate for PIE later, together with the word-wise swap.

Why: the per-pixel loops paid loop overhead, index math and bounds checks for every pixel. Row `memcpy` moves whole rows; the row run removes the per-tile call overhead for a repeating background (one copy per screen row).

Verification: host test `host_test/test_tile_blit_host.cpp` (22,500 random cases: negative/offscreen positions, both byte orders, odd 2-byte alignments, dirty coverage, row run) under ASan/UBSan/alignment sanitizers: 0 failures. `clang -fsyntax-only` with stub IDF headers: no new errors. Not built with ESP-IDF, not run on hardware.


December 08, 2026, 14:40 CST

Goal: window manager fixes. One owner for the window list, HaltDrawing that keeps the last pixels, occlusion without O(n^2) per frame, rotated tiled bodies at 90/270, `restore_from_fullscreen` taking the window explicitly, and the other WM bugs found on the way.

Changes:
- Locking (`MWenv.hpp/.cpp`): `WindowManager` owns a static recursive FreeRTOS mutex (`xSemaphoreCreateRecursiveMutexStatic`, no heap) behind the RAII `WindowManager::Lock`. Every public WM method takes it, and so do the `Window` setters that change geometry, layer or visibility (`set_position`, `set_size`, `set_layer`, `claim_os_layer`, `set_visibility`, `hide`, `show`). `UpdateAll()` holds it for the whole frame. Lock order: WM lock first, then `Window::text_mtx`. `SetText(string_view)`, `SetText(std::string)` and `AppendText` now take `text_mtx` like the other overloads, and the text pass holds it while it reads the content.
- One drawing task: `bind_compositor_task()` (called at the start of `core1_createData`) records the task that composes frames. `UpdateAll()` called from any other task only sets atomic request flags (`request_frame(force)`) and returns; the compositor task draws on its next pass. Before this, apps calling `UpdateAll()` wrote the back buffer at the same time as core1.
- Coverage compositor (`wenv_compose.hpp/.cpp`, new): per frame it builds an owner map in 8x8 cells (`top_`: topmost opaque or halted layer covering the whole cell), a pixel mask of halted cover (`frozen_`), and a damage mask (background damage plus the visible cells of every redrawing window). `layer_clip(L)` gives each layer damage, inside its rect, not covered by an opaque layer above, minus frozen pixels. Each layer is painted once with that mask set as the framebuffer clip. Cost is O(screen area / 8 + windows) per frame. Maps take about 27 KB, PSRAM first, internal RAM as fallback (`WenvComposeCfg`). Transparent windows (`WIN_OPT_TRANSPARENCY` / transparent pattern) never count as cover.
- Framebuffer clip (`fb_draw.h/.c`, `fb_draw_ptext.cpp`, `icon_draw.cpp`, `PsramBackgroundTile.cpp`): every primitive honors the clip box and the 1 bit/pixel mask; see `fb_notes.md`.
- HaltDrawing: a halted window counts as opaque cover over its rect, gets no pixels written (not by itself, not by the background, not by windows below), and its content is not redrawn. Its last pixels stay in the back buffer.
- Window paint split: `WinDraw()` is gone. `begin_frame(force)` sets this frame's geometry (`currentPhysX/Y`, `frame_`) and returns the layer description; `paint()` draws top bar, border, text, canvas, widgets and highlight under the clip; `end_frame()` clears `dirty` only when the window redrew. Text, canvas and widgets now use this frame's position (they used the previous frame's).
- Rotated tiles (`wenv_rotate.hpp/.cpp`, new): `prepare_bg_tile()` bakes the tile, swaps it, then rotates it (`wenv_rotate_tile`) for 90/180/270. `wenv_tile_grid_start()` anchors the grid so the tile cell that holds logical (0,0) lands where the rotation puts it. The body is pixel-exact against the rotated logical tiling. The tile is re-baked when pattern, color, rotation or `lcd_byteswap` change. `rotPointLocal` became `wenv_rot_point` with a default that logs and returns `ESP_ERR_INVALID_ARG`.
- `restore_from_fullscreen(std::shared_ptr<Window> win)` returns `esp_err_t` (`ESP_ERR_INVALID_ARG` for null, `ESP_ERR_INVALID_STATE` if `win` is not the fullscreen window). Callers updated: `unregisterWindow`, `make_window_fullscreen`, `MS_browserapp.cpp`, `app_menu.cpp`. The old version restored whatever window was fullscreen, so one app could end another app's fullscreen.
- Restacking: `set_layer` / `claim_os_layer` damage the window rect when the layer changes. `raise_to_front` moves the window to the end of the list (above other windows at layer 254) and damages its rect. Sorts are `std::stable_sort`. `rshell_appmanager.cpp` `set_focused_app` uses `raise_to_front`.
- `make_window_fullscreen` swaps width and height for rotation 1/3.
- `force` in `UpdateAll` applies to that frame only (it used to set `enable_refresh_override` on every window for good).
- Highlight blink counter and position log state are per window (were function statics shared by all windows).
- Configs: `WinDrawCfg` (top bar height, text offsets, margins, highlight thickness/dash/blink, tile size) and `WmFrameCfg` (frame interval 33 ms, yield every 4 windows) in `structs_window_env.h` with commented defaults.
- `WenvRect` and its helpers moved to `wenv_rect.hpp/.cpp`; `wenv_background.hpp` includes it.
- `WindowAndUpdateInterval::updateIfValid` marks the window dirty instead of calling `WinDraw` directly.
- New files added to `main/CMakeLists.txt`. `readme.md` window / fullscreen / WINDOWMGR sections updated (raise_to_front uses 254, not 255).

Why:
- Mutex and not a command queue: the WM API is synchronous (bool returns, `is_registered`, the fullscreen state machine), it is called from many tasks, and calls nest (recursive mutex). A queue would make every caller async.
- Coverage map and not pairwise rect tests: pairwise is O(n^2) per frame; the cell map is linear in screen area and window count, and 8 px matches `FB_DIRTY_BAND_PX`. Cells only partly covered stay visible, so it never hides pixels it should draw; the pixel mask handles the exact edges.
- Rotate the tile at bake time and anchor the grid, rather than blit the unrotated tile on a screen grid: the second does not rotate the pattern with the window.

Limits (not fixed):
- A halted window that moves or resizes, or that gets exposed when a window above it moves away, shows stale pixels until it is resumed. There is no backing store per window.
- Transparent windows above a halted window do not repaint over its frozen pixels.
- `hit_element` returns a raw widget pointer that is used after the lock is released.
- More than 255 drawable windows: the rest are not drawn (logged).
- Apps that draw outside the WM frame must not rely on the clip; the compositor resets it after each frame.

Not touched: toolbar dead code after `return` in `DrawToolBar`, toolbar magic numbers (32/24/28), `Toolbar::DrawToolBar` never called, the shadowing local `enable_refresh_override` in the `Window` constructor, the `ESP_LOGE` "colors" log in `generate_pattern`, `WenvBgDamage::touches` now unused. Old-API apps (Canvas, keyboard, health, settings) still use the removed `add_window` / `remove_window` and do not build, as before.

Verification: host test `host_test/test_compose_host.cpp` (command in its header) under ASan/UBSan/alignment with g++ and clang:
- clip: 400 primitive draws and 200 rect splits match the mask.
- rotation: 240 tiled windows (4 rotations, 3 tile sizes) match the rotated logical tiling.
- halt: 11067/11067 halted-window pixels kept under full damage; 48695/48695 uncovered background pixels repainted; resume matches the reference.
- random stacks: 6000 frames identical to the painter's algorithm; mask pixels 80,176,568 vs 554,310,913 for full repaint (14.5%). With occlusion turned off it is 107,952,521, so occlusion removes about 26% on top of damage tracking.
- random stacks with halted windows: 6000 frames identical to a model where a halted window keeps a snapshot of its pixels; 55,841,914 vs 566,386,016 (9.9%).
- Mutation check: removing the frozen mask or letting the cover owner skip itself makes the test fail.
`test_tile_blit_host.cpp` (22,500 cases) and `test_fb_host.c` still pass. `clang -fsyntax-only` with stub IDF headers: no errors on the changed files; `tusb_hid_example_main.cpp` has the same 16 stub errors as the previous commit. Not built with ESP-IDF, not run on hardware.


December 08, 2026, 16:30 CST

Goal: the window environment on the blitmap fonts, measuring text by the font instead of by character count.

Changes:
- `ui/enums_ui_font.h` (new): `ui_font_size_t` (moved from `ui_font.h`) and `ui_font_face_t` with the 8 fonts (AVR 6x8 and 8x16, digits, mono 10x16, DejaVu Sans Mono 12 and 16, Terminus 8x16, subpixel micro). `ui_font_face()` reads a table with a `_Static_assert`; an unknown face logs and returns the 6x8 font.
- `ui_font(UI_FONT_16)` still gives the AVR 8x16 font, which now draws correctly (the old renderer read it with the wrong stride). The size cutoff 12 is now `UI_FONT_LARGE_FROM`. The local `ft_8x16` handle in `ui_font.c` was replaced by `ft_avr_classic_8x16` from the generated font.
- `MWenv.cpp` `paint_text` and `ui_widgets.cpp` use `fb_font_line_h()` for line height and `fb_text_width()` for run width, so wrap and layout are right for variable-width fonts. Before, widths were `strlen * cell width`.

Why: the new fonts are not all 6 px wide, and some are variable width.

Verification: syntax check of the changed files with stub IDF headers has the same errors as before the change (all from missing IDF headers in the stubs). Not built with ESP-IDF.


December 08, 2026, 17:30 CST

Goal: move every text call to the text step 2 API (`fb_text_style_t`, see `hardware/drivers/lcd/fb/fb_notes.md`).

Changes:
- `MWenv.cpp` `paint_text`: builds a style per run and calls `fb_draw_text_n` on the run's bytes in `content`. The per-run copy into a `std::string` (`draw_buf`) is gone. `markup` is off, because window text has its own tags and an ESC in it should stay a control character.
- `MWenv.cpp` window title and `draw_toolbar_text()`: `fb_draw_text(x, y, text, &style)`, no box. The title was passed a wrap width (`physW - margin`) that was never used; it stays one line so a long name does not wrap into the body.
- `MWenv.cpp` `DrawToolBar` text: argument change only (style instead of the argument list, same font, color, background, no wrap). Nothing else in the toolbar changed.
- `Canvas.cpp` text shapes: `fb_draw_text_box` with the shape's screen bounds, so the text wraps at the shape width and stops at its height (the width was passed before and ignored).
- `AnimWorld.cpp`, `ui_widgets.cpp` (`ui_label`, `ui_button`), `bootloader_final_app.snippet.cpp`: argument change only.

Why: the old 11-argument `fb_draw_text` is removed.

Verification: clang syntax check with the stub headers, no new errors against the previous commit. Not built with ESP-IDF, not run on hardware.


December 08, 2026, 21:25 CST

Goal: windows draw text from a block, and a slot change dirties that slot's box instead of the whole window.

Changes:
- ui_style_t gained dim, ok, warn, error, accent2, bg2, and paragraph spacing. ui_style_role_t grew with them. ui_style_text_color maps the block's style ids.
- UI_W_TEXT holds a text_node. Paragraphs are child UI_W_TEXT widgets (ui_w_paragraph, ui_w_layout_paragraphs). The tree was not replaced.
- Widgets outside the clip are skipped. A dirty widget reports a rect; Window::note_widget_damage unions it. WenvComposeLayer.damage is that rect in screen space. Empty damage still means the whole window.
- begin_frame polls bound slots. A push (text_node_set_slot) wins the next poll. A newline in a non-multiline slot is a space.
- Window::SetBlock and Window::SetOml install the block and skip the old tag paint. SetOml does not bind pointers; the caller uses the slot ids from fb_oml_parse or from oml.sh.
- Toolbar and boot call sites are marked TODO: unfuck this and stay on plain fb_draw_text.

Why: section 0.1. The old content string is still the path for windows that have not called SetBlock. <| in that string is drawn as text.

Verification: the block and OML host tests pass. MWenv.cpp was not syntax-checked against the IDF headers in this change. Not built with ESP-IDF. Not run on hardware.


December 09, 2026

Goal: one text path, and one toolbar thickness.

Changes:
- `TagType`, `Tstate`, `TextChunk` and `Window::tokenize` are gone. `SetText` still stores a string. `paint_text` draws it with `fb_draw_text_box` (newlines and word wrap, no tags). A block from `SetOml` still skips that path.
- `style.markup` and `FB_TXT_*` are gone. ESC is a control character. The blitmap host test checks that, and no longer checks an in-string color change.
- The toolbar is `TB_BAR_PX` (24) on every edge. Top and left inset by that. Bottom and right keep that much free (they used the start inset, which is 0, so they reserved nothing). The toolbar window is placed on that edge and is not pushed by `RepositionAllWindows`. Icons sit on the free end; the title takes the rest. `SetToolbarText` writes the title. `addToolbarIco` copies the icon pointer onto the toolbar (it used to set a mask the toolbar never read).

Verification: blitmap host test, 5210 checks, 0 failures. Not built with ESP-IDF. Not run on hardware.

December 21, 2026, 19:10 CST
-overall goal: canvas shapes a package adds are actually drawn, and their bytes have one owner
-what specific changes you performed in this update: `SHAPE_LINE` with data uses the four window-local endpoints. Without data it still draws the box diagonal. `SHAPE_TRIANGLE` draws the six endpoints. `SHAPE_NGON` switches on `fb_ngon_data_t`: regular calls `fb_ngon`, points fill with a triangle fan from the first point. That fan is correct for a convex outline. `ClearShapes`, `RemoveShape`, and `~Canvas` free every `shape->data`. An unknown shape type logs once, because Draw runs every frame.
-why: triangle and ngon were in the enum and drew nothing. The host was going to keep a second table of the same pointers. msvg stored floats with no count, so the draw could not tell them from a side count. Not run on the chip.


