December 20, 2026, 21:40 CST
- One package door: check the hardware bits and the component versions, then relocate the ELF that is already in the package.
- `app_load_orp` admits and opens. `app_scan_installed` admits only. The image is passed to `esp_elf_relocate`. It is not written out as a second file. The entry must call `oiria_attach(create_app)` and return. Caps come from the ORP header.
- `elf_loader` does not look up a symbol defined by the image. The old `esp_elf_load` / `esp_elf_get_symbol_addr` calls are not in that component. Opening every package at boot would ignore shutdown.
