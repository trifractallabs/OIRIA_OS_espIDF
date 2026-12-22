December 21, 2026, 18:13 CST
-overall goal: an ORP package can call the same OS systems an internal app uses
-what specific changes you performed in this update: `oiria_syms.inc` is the host symbol list. The calls cover the app's own window, system fonts, canvas shapes, images (BMP, TGA, JPEG, SVG), input in and out, sensor read and write, files under `/sdcard`, GPIO, and wake. `TAKES_INPUT`, `SENDS_INPUT`, and `USES_SENSOR` are new capability bits. A missing bit refuses the call.
-why: elf_loader only resolves registered names. The old table was `oiria_log`, `oiria_hw_present`, and `oiria_attach`, so a package could not draw or read a sensor.
