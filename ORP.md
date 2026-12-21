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

Only `.orp` is fetched. The watch streams it to the SD card in 4 KB chunks.

Catalog: `https://raw.githubusercontent.com/sera5m/oiria-index/main/approved/<name>.orp`

Pack: `python3 desktop/orp_pack.py app.elf assets.bin MyApp`
