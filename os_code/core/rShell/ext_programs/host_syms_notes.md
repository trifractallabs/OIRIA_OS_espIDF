December 21, 2026, 18:13 CST
-overall goal: an ORP package can call the same OS systems an internal app uses
-what specific changes you performed in this update: `oiria_syms.inc` is the host symbol list. The calls cover the app's own window, system fonts, canvas shapes, images (BMP, TGA, JPEG, SVG), input in and out, sensor read and write, files under `/sdcard`, GPIO, and wake. `TAKES_INPUT`, `SENDS_INPUT`, and `USES_SENSOR` are new capability bits. A missing bit refuses the call.
-why: elf_loader only resolves registered names. The old table was `oiria_log`, `oiria_hw_present`, and `oiria_attach`, so a package could not draw or read a sensor.

December 21, 2026, 19:10 CST
-overall goal: the same symbol list, with the calls split into a library and the signatures corrected
-what specific changes you performed in this update: `oiria_abi.cpp` is gone. The definitions are in `host/`. Added `oiria_win_colors`, `oiria_gfx_triangle`, `oiria_gfx_ngon`, and `oiria_wireless`. `oiria_input_poll` writes four fields. `oiria_sensor_write` takes the sensor id and one integer. `oiria_attach` stays registered from the loader, not from this list.
-why: a package links C names. The header `oiria_abi.h` is that list. The C++ namespace is firmware-only. See `host/host_notes.md`. Not run on the chip.
