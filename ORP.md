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

The ELF entry is `int entry(int argc, char** argv)`. It must call `oiria_attach(create_app)` and return. `create_app` is `std::shared_ptr<AppBase> (*)(const ApplicationConfig&)`. The host calls it with the package name and the package capability bits. The entry does not grant capabilities. The host does not look up `create_app` itself: `elf_loader` runs the entry, and the entry hands the function over.

After attach, the package calls the C functions named in `os_code/core/rShell/ext_programs/oiria_syms.inc`. A name that is not in that file does not resolve. The loader reads the ELF symbol table first and refuses an undefined global or weak symbol that is not in that list and is not `oiria_attach`. libc and libgcc are linked into the ELF. They are not host calls. The firmware side is `namespace oiria` under `ext_programs/host/`. A package does not include that namespace.

`NEEDS_WINDOW` is required to see or write the window. `TAKES_INPUT` and `SENDS_INPUT` are separate. `USES_SENSOR` gates sensor read and write. `USES_SD_CARD` gates files and image load. `RAW_GPIO_ACCESS` gates pin writes. `CAN_WAKE_DEVICE` gates wake subscribe. `USES_WIRELESS` gates `oiria_wireless`. A bit the package did not set means the call returns -1 and the write does not happen.

Returns are 0 or -1, not `esp_err_t`. `oiria_input_poll` is the exception: 1 copied, 0 none, -1 refused. It writes key, action, source, and delta. There is no position. Action values are `KeyAction`: 0 tap, 1 hold, 2 release, 3 repeat, 4 position delta. Sensor ids are `oiria_sensor_t` in `host/enums_oiria_host.h`: 0 motion (read x, y, z, steps; write rate Hz), 1 heart rate (read bpm, spo2; write is refused), 2 range (read and write the g range). `oiria_sensor_write` takes that one integer. `oiria_image_load` is the image door: BMP, TGA, JPEG, PNG, GIF, WebP, and SVG. `oiria_gfx_ngon` is a regular polygon. Not run on the chip from this tree.

Only `.orp` is fetched. The watch streams it to the SD card in 4 KB chunks.

Catalog: `https://raw.githubusercontent.com/sera5m/oiria-index/main/approved/<name>.orp`

Pack: `python3 desktop/orp_pack.py app.elf assets.bin MyApp`
