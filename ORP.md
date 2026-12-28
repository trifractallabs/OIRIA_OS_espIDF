# .orp

An app package. One file. No compression.

```
ORP1                  4
fmt_ver, flags        4
perms                 128
  caps                AppCapability bits
  hw                  ORP_HW_* device bits
  name[32]
  ver[16]
  dev[32]
reserved              64
elf_off, elf_len
assets_off, assets_len
info_off, info_len
prereq_off            offset inside assets, 0 if none
```

Little-endian. The ELF is a Xtensa ELF relocated by `elf_loader`. The assets are raw.

`prereq_off` is a byte offset inside the assets blob. 0 means there are no prerequisites. The record is little-endian: `u16 count`, then `count` rows of 20 bytes (`name[16]`, `u16 major`, `u16 minor`). A different major refuses the load. A minor newer than the firmware refuses. An older or equal minor runs.

The ELF entry is `int entry(int argc, char** argv)`. It must call `oiria_attach_app` and return. The argument is an `oiria_app_ops`: `on_start`, `on_stop`, `on_tick`, `on_input`, `on_wake`. A null function is skipped. The loader copies the struct and builds an `AppBase` from it. A package does not subclass `AppBase`. The host passes the package name and the package capability bits. The entry does not grant capabilities.

`oiria_attach(create_app)` remains for a factory that already returns `std::shared_ptr<AppBase>`. A separately linked package cannot construct that class. Use `oiria_attach_app`.

After attach, the package calls the C functions named in `os_code/core/rShell/ext_programs/oiria_syms.inc`. A name that is not in that file does not resolve. The loader reads the ELF symbol table first and refuses an undefined global or weak symbol that is not in that list and is not `oiria_attach`. libc and libgcc are linked into the ELF. They are not host calls. The firmware side is `namespace oiria` under `ext_programs/host/`. A package does not include that namespace.

`NEEDS_WINDOW` is required to see or write the window. `TAKES_INPUT` and `SENDS_INPUT` are separate. `USES_SENSOR` gates sensor read and write. `USES_SD_CARD` gates files and image load. `RAW_GPIO_ACCESS` gates pin writes. `CAN_WAKE_DEVICE` gates wake subscribe. `USES_WIRELESS` gates `oiria_wireless`. `SLEEPABLE` is what hibernate and light sleep look at. A package without it is not paused, and its name is not restored. `STREAM_OUT_CAPABLE` gates `oiria_pipe_link` and `oiria_pipe_write`. `STREAM_IN_CAPABLE` gates the other end and `oiria_pipe_read`. A bit the package did not set means the call returns -1 and the write does not happen.

`oiria_pool_open` returns an id for a PSRAM pool of at most 4096 bytes, at most four per app. Read and write take that id, a count, and an offset. On hibernate, `on_pause` runs first, then the pool is written, then the app is closed. The next open restores it after `on_start`. Light sleep pauses a `SLEEPABLE` package and resumes it after. Link again from `on_start` after a hibernate. The pipe itself is not saved.

`oiria_pipe_link` names one running app. That app must set `STREAM_IN_CAPABLE`. A write replaces its one unread chunk and calls `on_stream`. The bytes are valid only inside that call. `oiria_pipe_read` copies the chunk and clears it. 0 means nothing is waiting. Link again from `on_start` after a hibernate. The pipe itself is not saved.

Returns are 0 or -1, not `esp_err_t`. `oiria_input_poll` is the exception: 1 copied, 0 none, -1 refused. It writes key, action, source, and delta. There is no position. Action values are `KeyAction`: 0 tap, 1 hold, 2 release, 3 repeat, 4 position delta. Sensor ids are `oiria_sensor_t` in `host/enums_oiria_host.h`: 0 motion (read x, y, z, steps; write rate Hz), 1 heart rate (read bpm, spo2; write is refused), 2 range (read and write the g range). `oiria_sensor_write` takes that one integer. `oiria_image_load` is the image door: BMP, TGA, JPEG, PNG, GIF, WebP, and SVG. `oiria_gfx_ngon` is a regular polygon. Not run on the chip from this tree.

Only `.orp` is fetched. The watch streams it to the SD card in 4 KB chunks.

Catalog: `https://raw.githubusercontent.com/sera5m/oiria-index/main/approved/<name>.orp`

## Build

The compiler is the ESP-IDF one for ESP32-S3. Host gcc will not pack: the file must be a Xtensa ELF. The same Python driver runs on Windows and Linux. It looks for `xtensa-esp32s3-elf-gcc` on `PATH`, then under `~/.espressif/tools`. `XTENSA_GCC` overrides that. You do not have to source `export.sh` if the tools directory is the default install.

```
python desktop/orp_build.py apps/hello/hello.c hello NEEDS_WINDOW
```

On Linux, `desktop/orp_build.sh` is that same command. It writes `hello.orp` in the repo root. The fourth argument is an assets file. Caps are comma-separated `AppCapability` names. Leave them off and every checked call returns -1.

```
python desktop/orp_build.py apps/mine/app.c Mine NEEDS_WINDOW,TAKES_INPUT,USES_SENSOR assets.bin
```

A `.cpp`, `.cc`, `.cxx`, or `.C` file is compiled with the Xtensa g++ instead. The subset is what still links with no C++ runtime:

- A class, a namespace, an overload, a reference, a template instantiated in that file, and a stack object whose destructor runs at the end of the scope.
- The entry must be `extern "C" int entry(...)`. The loader looks up the name `entry`.
- A global constructor runs from `.init_array` before `entry`, and its destructor runs from `.fini_array` when the package is unloaded. Do not call `oiria_*` from either. That depends on the installed `elf_loader` actually walking those arrays. Stack objects do not.

Not in the subset: exceptions, `dynamic_cast`, `typeid`, `new`, `delete`, a pure virtual, and anything from libstdc++ (`std::string`, `std::vector`, iostream). The packer refuses the runtime symbols those emit. `apps/hello/hello.cpp` is the small example. Not run on the chip from this tree.

The C or C++ file includes `os_code/core/rShell/ext_programs/oiria_abi.h` only. It does not include a driver header or an IDF header. Undefined names other than the host list are refused, so libc, libgcc, and libstdc++ stay out of the import table. Do not call `printf` or `malloc`.

Copy the file to the card as `/sdcard/apps/hello.orp`. On the watch:

```
/app load /sdcard/apps/hello.orp
```

`/app list` prints the name from the header. `/app open hello` opens one that was already admitted. Boot scan admits and does not open.

`hello.c` opens a window and writes `hello`. `on_input` is in the file and does not run unless the package also sets `TAKES_INPUT`. A width or height below the minimum in `oiria_win_open` uses the panel size. Not run on the chip from this tree.
