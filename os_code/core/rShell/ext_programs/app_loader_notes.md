December 22, 2026, 12:05 CST
-overall goal: a failed open comes back to the menu
-what specific changes you performed in this update: `app_elf_open` calls `menu_fail` when `open_app` does not return a running app. `app_elf_unload` is the C call `open_app` uses after a start failure. The header is `extern "C"` so the app manager can call it.
-why: the scan already refused a bad file. The open path had no on-screen line, and the menu was not in the build.

December 21, 2026, 17:48 CST
- The loader is the door that matters. USB host starts from software. The extra card formats are ordinary mounts.
- `/app list` prints the names already admitted. `/app open <name>` opens one. `/app load <path>` checks that file and opens it. Boot scan still admits and does not open. The menu still does not draw the directory.
- `app_command` refuses if the app manager is not up, so the command does not construct it.

December 21, 2026, 20:38 CST
-overall goal: the package ops cover pause, resume, and a pipe delivery
-what specific changes you performed in this update: `oiria_app_ops` gained `on_pause`, `on_resume`, and `on_stream`. `PackageApp` forwards them. `on_stream` stores one unread chunk, then calls the function.
-why: light sleep and hibernate need a pause hook, and a pipe write has to land in the other package.

December 21, 2026, 20:17 CST
-overall goal: a C file can be an ORP, without subclassing AppBase
-what specific changes you performed in this update: `oiria_attach_app` copies `oiria_app_ops` into a `PackageApp`. `desktop/orp_build.sh` compiles one C file with `xtensa-esp32s3-elf-gcc` and packs it. `apps/hello/hello.c` is that file. The packer refuses an ELF that is not Xtensa.
-why: a separate ELF cannot construct `AppBase`. The loader already had the C++ factory. The package side is five function pointers.

December 21, 2026, 20:12 CST
-overall goal: the loader only relocates an ELF whose imports are host calls
-what specific changes you performed in this update: `load_image` calls `elf_imports_allowed` before `esp_elf_relocate`. `load_from_sd` passes the ORP capability word through when the file starts with `ORP1`.
-why: a name that is not on the host list must fail here, with the name in the log, instead of failing inside relocate or running a driver call with no capability check.

December 20, 2026, 21:40 CST
- One package door: check the hardware bits and the component versions, then relocate the ELF that is already in the package.
- `app_load_orp` admits and opens. `app_scan_installed` admits only. The image is passed to `esp_elf_relocate`. It is not written out as a second file. The entry must call `oiria_attach(create_app)` and return. Caps come from the ORP header.
- `elf_loader` does not look up a symbol defined by the image. The old `esp_elf_load` / `esp_elf_get_symbol_addr` calls are not in that component. Opening every package at boot would ignore shutdown.
