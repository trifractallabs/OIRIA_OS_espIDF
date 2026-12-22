# fb notes (generic framebuffer layer)

December 08, 2026, 02:55 CST

Goal: split the old single-file ST7789V2 driver into a generic framebuffer layer (this folder) and panel drivers (`st7789v2`, `ssd1351`, `crt_rca_mono`), and fix the bugs found in the review of December 07, 2026.

## Where things are

| File | What |
|------|------|
| `structs_fb.h` | `SCREEN_W`/`SCREEN_H`, dirty band size, `fb_run_t`, `fb_sink_fn`, `fb_cfg_t` |
| `fb_core.h/.c` | buffer ownership, dirty mask, present / push handoff |
| `fb_draw.h/.c` | drawing primitives, the color contract, rotated-text bounds |
| `enums_fb_draw.h` | `shapefillpattern`, `text_modifier`, `fb_text_angle_t` |
| `fb_draw_ptext.hpp/.cpp` | `fb_draw_text` for `stdpsram::String` (was the C++ add-on file) |
| `fb_text.h`, `structs_fb_text.h`, `enums_fb_text.h` | text API, style / layout / config structs, text enums |
| `fb_text.c` | public text calls: style, draw a layout, one-call draws, measuring, images |
| `fb_text_shape.c` | string to items (glyphs, spaces, icons, line breaks, color changes) |
| `fb_text_layout.c` | items to lines: wrap, line metrics, alignment |
| `fb_text_raster.c` | draw context, glyph modes, clip/dirty bookkeeping |
| `fb_text_internal.h` | what the four text files share (not for other code) |
| `text_markup_spec.md` | text block spec. Section 0.1 is implemented in the codec, the widget, and `fb_oml`; see the note below |
| `fb_block.c/.h`, `enums_fb_block.h`, `structs_fb_block.h` | text block codec (validator, cursor, builder) |
| `fb_oml.cpp/.h` | OML parser, host and device. `desktop/oml.sh` runs it |
| `lcd_color.h/.c` | host order to framebuffer order (`lcd_color`, `lcd_swap_buffer`) |
| `t_shapes.h` | shape list for `Canvas` |
| `host_test/` | host unit test with stub IDF headers |

Layering: this is driver-level code (`hardware/drivers/lcd/fb`). Panel drivers consume it (front buffer, run list), and a driver may not include upward, so it cannot live in middle or core. `al_scr` (`hardware/drivers/abstraction_layers`) connects them: `screen_set_driver()` calls the panel's `select()` (byte order) and `fb_set_sink(panel->send)`. Apps and the window environment draw through `fb_draw.h` and present through `al_scr.h`. Apps including `fb_draw.h` directly is the same layering exception the old driver header had; there is no HAL wrapper for drawing yet.

## Design

Two PSRAM buffers, 16 B aligned:
- `framebuffer` (back): the draw target. Any task may write it. Write first, then mark dirty.
- `framebuffer_front`: a copy of what the panel shows. Only the holder of the push token reads it. Only `fb_core.c` writes it.

Dirty mask: one `uint32_t` per row, one bit per 8-px column band (`FB_DIRTY_BAND_PX` = ceil(240/32)). `fb_mark_rect_dirty()` does an `__atomic_fetch_or` per row, so any task can mark without a lock and no mark is lost (the old byte-wise read-modify-write could lose marks).

Present (`fb_present`, drawing task):
1. take the push token (waits for the previous push, `present_wait_ms`),
2. per row, `__atomic_exchange_n` the mask to 0 and build runs: the dirty bands of a row give x0..x1; consecutive rows merge while the union rectangle wastes at most `run_merge_slack_px` pixels,
3. copy the runs back to front,
4. give the work semaphore. The push task (`fb_push_service`) sends the runs from front through the sink, then gives the token back.

`fb_present_sync()` does steps 1 to 3 and sends in the caller's task (boot screens, before the push task exists). `fb_front_acquire()` / `fb_front_release()` hold the token for a reader (screenshot).

Push token states (written in `fb_core.h`): IDLE (token free), PENDING (runs published, push task owns the token), SENDING (inside the sink). No mutex is dropped mid-frame and front never changes during a send.

A sink error marks its runs dirty again, so the next present retries them. With no sink set, presents return `ESP_ERR_INVALID_STATE` and keep the marks.

Color contract (`fb_draw.h`): every color argument and every `fb_draw_bitmap()` pixel is host-order RGB565. The framebuffer holds the order the active panel picked (`lcd_byteswap`). `fb_*` functions convert with `lcd_color()`. Code that writes `framebuffer` directly converts the same way and marks what it wrote.

## Bugs fixed (from the review)

1. Dirty bits were cleared for the wrong buffer, and marking was a non-atomic byte RMW shared by draw and push: replaced by the atomic per-row mask, snapshot-and-clear in present.
2. The full refresh dropped the frame mutex every 24 rows and then cleared all marks: there is no mutex now; the token is held for the whole send and only the snapshot clears marks.
3. Boot screens drew to back and pushed front without a swap: `fb_present_sync()` copies back to front first.
4. `fb_draw_text` marked the wrong rows for rotated text: `fb_text_aabb()` gives the exact box for 0/90/180/270 (her commented-out AABB block is now live through it). `nchars` counts every character, as the cursor does.
5. Dead `vTaskDelay`/WDT reset in the delta path: removed with the old push.
6. `fb_rect_border` had no bottom edge: added.
7. `framebuffer_delete` tested the wrong pointer, never set `framebuffer` to NULL, and draw functions had no NULL checks: delete waits for the token, NULLs both pointers and frees; alloc frees a partial allocation; every primitive returns when `framebuffer` is NULL.
8. Dead `SPI_TRANS_DMA_USE_PSRAM` block: gone (the panel driver gathers into internal DMA buffers).
9. `fill_row32` did 32-bit stores at 2-byte-aligned addresses: one 16-bit head store when needed, 32-bit body through a `may_alias` type, 16-bit tail.
- WDT resets inside draw primitives: removed. Task loops feed the watchdog.
- `fb_circle`, `fb_triangle`, `fb_ngon` were empty stubs: integer midpoint circle (span fill, 8-way outline), scanline triangle (vertices clamped to +-16383 so products fit int32), n-gon as a center fan of triangles with vertices from the `unit_circle_i16.h` lerp tables (first vertex straight up). Modes: `plain`, `border_only`, `plainAndBorder`; other patterns log an error and draw nothing. Each marks its bounding box.
- `fb_draw_bitmap`: one contract (host order in); converts per pixel when swapping, `memcpy` otherwise.
- Found on the way: `fb_draw_ptext` had no color conversion, no dirty mark and no NULL check (fixed; its background blocks use the exact cell box). `t_shapes.h` `fb_shape_add()` checked `FB_MAX_SHAPES` instead of the allocated count (overflow when fewer were allocated); the layer sort was O(n^2) with a 256-struct stack temp, now a stable counting sort.

## Not done

- `fb_draw_text` `transparency`, `drawblocksforbackground` and word wrap are accepted and ignored (as before). Listed in `ashtodo.md`.
- Changing the panel byte order at run time does not convert pixels already in the back buffer or in pre-swapped tiles; `screen_set_driver()` marks everything dirty, so the next full redraw fixes it.

## Verification

- Host test (`host_test/test_fb_host.c`, command in its header) with ASan/UBSan/alignment checks: alloc failure, idempotent alloc, no-sink behavior, run building and merging, async present / push service / token timeout, sink error retry, front acquire, rect and odd-width fills, dashed border bottom edge, exact rotated-text bounds at all four angles and that every drawn pixel is inside the marked runs, circle/triangle/n-gon bounds and coverage, clipping, bitmap contract in both byte orders, delete. All pass.
- Not built with ESP-IDF. Not run on hardware.


December 08, 2026, 14:40 CST

Goal: a clip region in the draw layer, so the window compositor can paint each window only where it is visible and damaged.

Changes:
- `fb_clip_t { x0, y0, x1, y1, mask }` (`fb_draw.h`): a box (end exclusive) and an optional mask, 1 bit per pixel, `FB_CLIP_MASK_STRIDE` = (SCREEN_W + 7) / 8 bytes per row, bit (x & 7) of byte x >> 3. NULL mask means the whole box.
- `fb_clip_set` / `fb_clip_reset` / `fb_clip_get` / `fb_clip_test`, `fb_clip_next_run(y, x, x1, &end)` (word scans with ctz), `fb_clip_mark_dirty`, and `fb_clip_for_each_rect` (row runs merged into rects with identical runs on consecutive rows; static buffers, re-entry is refused).
- Every primitive honors the clip: spans and fills (`hspan`, `fill_box`), single pixels, `fb_clear` (fills only the clip), `fb_draw_bitmap` (copies per run), triangle (clip y range), text and ptext (per-pixel test, background blocks filled per run), and `icon_draw_1bit`. Dirty marks are clipped too, so nothing outside the clip is pushed.
- `fb_rect` / `fb_rect_border`: border and fill are placed on the original rect, then clipped. Before, the rect was clamped to the screen first, so a rect hanging off screen got a border drawn along the screen edge.
- The clip belongs to the drawing task. The window compositor sets it per layer and resets it after the frame.

Why: the compositor needs pixel-exact visibility (8 px cells for the coverage map, exact edges from the mask) without each primitive knowing about windows.

Verification: `host_test/test_fb_host.c` still passes. `os_code/core/window_env/host_test/test_compose_host.cpp` checks 400 random primitive draws and 200 rect splits against the mask (ASan/UBSan). Not built with ESP-IDF, not run on hardware.


December 08, 2026, 19:05 CST

Goal: decide how rich text should work after step 2 (one block format, one authoring syntax, live updates of single values), before writing code.

Changes: `text_markup_spec.md` (new, next to `fb_text.h`). A spec only; no code changed. It covers a CBOR-subset block of length-prefixed segments, slots, node placement in MWenv's widget tree, named and inline styles, RGB565 colors, an HTML-like authoring syntax (`.oml`) with a host tool, a run-time parser and a C builder over one decoder, the cost, and the open questions.

Why: four problems in the current code: commands and content share one string (`<|` in content is read as a command), there are two markup systems (`<|..|>` in MWenv and the ESC escapes of step 2, which default to on for every caller that is not MWenv), markup is rebuilt with `snprintf` and parsed again on every redraw, and colors are read with the wrong width (`0x00FF00` gives yellow). Details and file references are in the spec's section 1.


December 08, 2026, 17:30 CST

Goal: text step 2. Split `fb_draw_text` into shape / layout / raster passes, and add word wrap in a box, alignment, color spans and inline icons, without per-frame work that grows faster than the string.

Changes:
- The old `fb_text.c` is four files (table above). `fb_text_raster.c` is the old geometry, context and glyph-mode code with the string walk taken out (`fbt_draw_view(c, view, gx, gy)` now takes the line position). The shaper replaces `glyph_iter_t`. The background and glyph passes are per line in `fb_text.c`.
- New API (`fb_text.h`):
  - `fb_text_style_t` (`structs_fb_text.h`): font, icons, color, bg_color, draw_bg, size, angle, align, wrap, line_gap, icon_gap, markup. `fb_text_style(font, color)` gives the defaults (commented per field); `FB_TEXT_STYLE_DEFAULT` for C initializers.
  - `fb_text_layout(style, str, len, box_w, box_h, &layout)` and `fb_text_draw_layout(&layout, x, y)`. A layout can be kept and redrawn while the string, style and panel do not change. `layout.w_px / h_px` is the measured size.
  - `fb_draw_text(x, y, str, style)`, `fb_draw_text_n(x, y, str, len, style)`, `fb_draw_text_box(x, y, w, h, str, len, style)`.
  - Kept: `fb_draw_blitmap_image`, `fb_text_width` (now the widest line), `fb_font_line_h`, `fb_font_cell_w`, `fb_text_axes`, `fb_text_rect_aabb`, `fb_text_set_cfg`.
  - Removed: the 11-argument `fb_draw_text` and the 10-argument `fb_draw_text_n`. `transparency` was 0 at every call site and never implemented; it is gone. The wrap length is now a real box width.
- Line breaking (`fb_text_layout.c`): `'\n'` ends a line (it used to advance one blank cell). With a box width: `FB_TEXT_WRAP_WORD` breaks at the last space (the space is dropped from both lines), and a word wider than the box breaks between characters; `FB_TEXT_WRAP_CHAR` breaks before the character that does not fit; `FB_TEXT_WRAP_NONE` only at `'\n'`. Lines past the box height or `FB_TEXT_MAX_LINES` (24) are cut and `truncated` is set.
- Alignment: left / center / right inside the box width, or inside the widest line without a box. Offsets are in font units, so centered subpixel text can sit on a subpixel.
- Color spans (markup, on by default): `FB_TXT_COLOR("F800")` = ESC 'c' + 4 hex digits, `FB_TXT_RESET` = ESC 'r'. Each line records the color at its start, so a span carries over a wrap. An ESC that does not start a complete escape is skipped with zero width. With `markup = false` ESC is an ordinary control character (one cell), as before. The macros exist because `"\x1Bc..."` in C is one hex escape (`\x1BC...`), not ESC then `c`.
- Inline icons: `style.icons` (a `blitmap_icon_set_t`, see blitmap_notes.md). Bottom on the baseline, line ascent = max(font baseline, tallest icon), advance = width + `icon_gap`, current span color, own draw mode.
- Background (`draw_bg`): one box per line (line advance x line height) instead of one box per glyph; same pixels, fewer fills.
- Callers: every `fb_draw_text` call moved to the style API (list in `os_code/core/window_env/window_env_notes.md` and `os_code/core/com/boot_display_notes.md`). `fb_draw_ptext` takes `(x, y, string, style)`; `fb_draw_ptext_box` added. Her commented-out loop in `fb_draw_ptext.cpp` is kept.
- Enums in `enums_fb_text.h`: `fb_text_align_t`, `fb_text_wrap_t`, `fb_text_item_kind_t` (6 kinds), and `fb_glyph_mode_t` (moved from `enums_fb_draw.h`). Every switch on them has a logging default.

Cost per draw: layout walks the string once with the shaper. On a wrap it does not re-measure: the last space is remembered with the line's width, ascent and color at that point and the width since, so the next line starts with its width known. The raster pass walks each line's byte range once. Total O(bytes) per draw; glyph lookup is the existing one-compare ASCII range plus a binary search for other ranges. The layout struct is about 0.5 KB on the caller's stack (24 lines x 20 B + header).

Tradeoffs:
- Layout then raster walks the string twice. A single fused pass could not center or right-align, and could not know a line's ascent (tall icon) before drawing its first glyph.
- Fixed line array instead of a heap list: no allocation per frame; long text is cut and flagged. Raise `FB_TEXT_MAX_LINES` if a screen needs more.
- Color as inline escapes instead of a span array: strings stay one C literal and work through `stdpsram::String`; the cost is that the string has to be parsed (once per pass).
- After a word wrap, an icon's subpixel padding in the carried width is from its old position; in a subpixel line the carried width can be off by up to 2 subpixels per icon, which only shifts center/right alignment by less than one pixel. Left-aligned text and all non-subpixel text are exact.

Why: the old renderer had one function that walked the string and drew; formatting had nowhere to go and the wrap argument was ignored at every call site.

Verification: `blitmap/host_test/test_blitmap_host.c` (5243 checks, ASan/UBSan, byte swap on and off; build line in its header, now `fb_text*.c`):
- line breaking: word, char, none, `'\n'`, line gap, box height, line limit, box in screen pixels at size 2, subpixel units at 0 and 90 degrees, bad arguments;
- wrapped / aligned / background box text at 4 angles, sizes 1-2, two fonts, equal to each line drawn alone with the single-line call at its computed place; subpixel lines likewise;
- color spans (also over a wrap), bad and short escapes, markup off;
- icons at 4 angles and 2 sizes: normal and tall icon (baseline pushed down), span color on an icon, a 4 bpp icon in a 1 bpp line, no icon set (font fallback), icon in a subpixel line with RGB and BGR;
- random clip boxes and masks with box text, dirty runs cover every written pixel.
Mutations, each caught: center = left, color not carried over a wrap, no icon pixel rounding, ascent not grown by icons, break space kept on the line, icon not on the baseline, no background pass, reset to the wrong color, icon drawn in the line's mode, line gap ignored. `host_test/test_fb_host.c` and the compose test pass. The changed callers pass the clang syntax check against the stubs with no new errors (`img.cpp` stops at a missing JPEGDEC header in the stubs, before and after). Not built with ESP-IDF, not run on hardware.


December 08, 2026, 16:30 CST

Goal: text in its own file, drawing the new blitmap fonts (`hardware/drivers/lcd/blitmap/blitmap_notes.md`), with the code split so step 2 (formatting, inline icons) can grow without one big function.

Changes:
- `fb_text.c` / `fb_text.h` hold all text drawing; the TEXT section left `fb_draw.c`. `fb_draw.h` includes `fb_text.h` at the end, so existing includes keep working.
- `fontdata` is now `{ const blitmap_font_t* bm; bool useExactColors; }`.
- `fb_draw_text` returns `esp_err_t` (was void). Same parameters. `fb_draw_text_n` takes a length (used by `fb_draw_ptext`, which is now a wrapper). `fb_draw_blitmap_image` draws a `blitmap_image_t`.
- `fb_text_width` (pixels, along the text direction), `fb_font_line_h`, `fb_font_cell_w` for layout code. `fb_text_rect_aabb` replaces `fb_text_aabb`.
- Background blocks (`drawblocksforbackground`) are drawn now: each glyph's advance x line_h cell, in a pass before the glyphs. `transparency` and the wrap length are still accepted and ignored.
- `structs_fb_text.h`: `fb_text_cfg_t { subpixel_order, fast_row_max_w }`, set with `fb_text_set_cfg`.
- `fb_draw_internal.h`: `fb_internal_fill_row` / `fb_internal_fill_box`, the clipped fills from `fb_draw.c` that `fb_text.c` uses. Not for other callers.

How the text code is organized (for the step 2 split of `fb_draw_text`):

| Layer | Where | What it does |
|---|---|---|
| Format | `blitmap/blitmap.h`, `blitmap.c` | structs, checks, codepoint lookup, glyph/image views, UTF-8 decode. No drawing. |
| Public text API | `fb/fb_text.h` | `fb_draw_text`, `fb_draw_text_n`, `fb_draw_blitmap_image`, measuring, config |
| Geometry | `fb_text.c`: `fb_text_axes`, `fb_text_rect_aabb`, `unit_box` | text space to screen space for the 4 angles and size |
| Mode choice | `pick_mode` | MONO / AA / SUBPIXEL from bpp, flags and angle |
| Glyph walk | `glyph_iter_t`, `glyph_next` | UTF-8 to glyph views and pen positions; control chars and fallback |
| Per-glyph draw | `draw_view`, then `draw_mono_fast`, `draw_mono_runs`, `draw_aa`, `draw_subpixel` | one glyph, clipped, into the back buffer |
| Passes | `draw_background_cells`, `draw_glyphs` | the two passes over a string |
| Entry | `fb_draw_text_n` | argument checks, context, passes, one dirty mark for the union box |
| Fills | `fb_draw_internal.h` | clipped row/box fills shared with `fb_draw.c` |

Step 2 plan: a layout layer above `glyph_next` (wrap, alignment, line breaks, color spans, inline icons as a glyph source that yields `blitmap_view_t`s from images) that hands positioned views to `draw_view`. `fb_draw_text` stays as the simple single-line call on top of it.

Why: the old renderer read three font formats with one loop and got two of them wrong (see bugs_squashed.md), and only did ASCII.

Verification: `blitmap/host_test/test_blitmap_host.c` (see blitmap_notes.md) and `host_test/test_fb_host.c` pass under ASan/UBSan with the byte swap on and off; compose and tile tests still pass. Not built with ESP-IDF, not run on hardware.


December 08, 2026, 16:05 CST

Goal: the subpixel stripe order is a property of the panel, not a renderer setting. Check that the subpixel path is right.

Changes:
- Removed `fb_text_cfg_t.subpixel_order` and `fb_subpixel_order_t`. `fb_text_cfg_t` keeps `fast_row_max_w`. The enum is now `subpixel_order_t` in `hardware/drivers/abstraction_layers/enums_subpixel.h` (NONE, RGB, BGR).
- `fb_text.c` reads `screen_get_subpixel_order()` once per text call (`ctx_init`) and keeps it in its draw context. Subpixel fonts are drawn stripe by stripe only when the order is RGB or BGR and the text runs along screen x (angle 0/180). With NONE, an unknown value, or at 90/270 they are drawn one full pixel per subpixel. Measuring (`fb_text_width`, `fb_font_cell_w`) uses the same rule.
- 90/270: kept full-pixel. The panel's stripes are vertical columns side by side along x. At 90/270 the text runs along y, so consecutive subpixels of the text would fall on different rows, and a pixel cannot be split into rows of stripes. Splitting along y would only work on a panel with horizontal stripes.

Why: the user wants the driver to say what the panel is; the CRT has no color stripes.

Verification: `blitmap/host_test/test_blitmap_host.c` now tests RGB, BGR and NONE for the micro font (golden, all angles, sizes 1-3, clip box and mask), and has a hand-built 4-subpixel glyph checked against absolute stripe positions from the left screen edge, on a gray background with magenta ink (checks that only the stripe's channel changes), plus measuring and an unknown order value. 4555 checks pass under ASan/UBSan with the byte swap on and off. Mutations caught: BGR table equal to RGB, order ignored, NONE drawing stripes, 180 origin off by 2 stripes, OR instead of replacing the stripe, size ignored. Not built with ESP-IDF, not run on hardware.


December 08, 2026, 21:25 CST

Goal: apply the text decisions in section 0.1 of text_markup_spec.md. Blocks, theme colors, paragraphs, bound slots, one OML parser, and a damage rect. Not a second widget tree.

Changes:
- fb_block.c/.h, enums_fb_block.h, structs_fb_block.h: CBOR-subset block, validator, cursor, builder. Host test host_test/test_fb_block.c.
- decor draws underline and strike only. Bold and italic are not drawn. There is no escape sequence in a string.
- fb_oml.cpp/.h: one C++ parser for host and device (std::variant for attribute values). desktop/oml.sh builds that parser and writes oml_NAME.c/.h. No Python grammar.
- Paragraphs are separate blocks. Spacing stays on ui_style_t (para_above, para_below, para_below_half).

Why: commands must not live in the same bytes as the text, and a clock tick must not rebuild or repaint a whole window.

Not done, on purpose:
- `TagType`, `Tstate`, `Window::tokenize`, `style.markup` and `FB_TXT_*` are gone. A window's `content` string is drawn as plain text (`fb_draw_text_box`). Rich text is a block (`SetOml` / `SetBlock`).
- The text node walks the block and draws the visible lines. It does not yet keep a shaper resume cursor, and it does not wrap to the box width. wrap is parsed onto fb_oml_doc_t and not applied.
- Bound periods that are multiples of 1000 ms align to the caller clock. The RTC second is a TODO in text_node.h.

Verification: test_fb_block.c and test_fb_oml.cpp pass under ASan/UBSan (commands in the file headers). desktop/oml.sh compiled a sample. Not built with ESP-IDF. Not run on hardware.

December 21, 2026, 19:10 CST
-overall goal: SHAPE_NGON data has one layout both writers can use
-what specific changes you performed in this update: `fb_ngon_data_t` is the first int. `FB_NGON_REGULAR` then the side count. `FB_NGON_POINTS` then the count and window-local x,y ints. `FB_NGON_POINTS_MAX` is 64, the same cap `msvg_to_points` is called with. The canvas frees `shape->data`.
-why: a side count and a float point blob cannot share one pointer. A regular polygon still draws with `fb_ngon`. A point list is the msvg flatten. Not run on the chip.

