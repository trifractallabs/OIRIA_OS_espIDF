# Master checklist

This file was one line, `PLACEHOLDER_FULL_CONTENT_WILL_BE_REPLACED`, from the first commit that added it. The event list below was written into that line. Nothing else was deleted from git, because nothing else was in this file.

The rest of the project list was already in other files. Those are the source. This page is the index, then the items that are still open, then the event work.

| File | What it holds |
|---|---|
| [prereqs.md](prereqs.md) | Moved here. Do not add a second list. |
| [SPEC_FOUNDATION.md](SPEC_FOUNDATION.md) | Drivers, kernel pieces, loader, and the order of work. |
| [ashtodo.md](ashtodo.md) | Things only you can do: exFAT, LittleFS, ext4 write, USB MSC, the first panel run, sdkconfig. |
| [BOARD_REVISION_TODO.md](BOARD_REVISION_TODO.md) | The next board: battery sense, charge pins, USB-C flip, temp sensor, protection, expansion port. |
| [assetfinderlocations.md](assetfinderlocations.md) | Where to get fonts and icons. Not a task list. |
| [todo_suggested_apps.md](todo_suggested_apps.md) | Stock apps from Flipper, Apple Watch, and Galaxy Watch. Name, what it does, and whether this watch should bother. |
| [FINISH.md](FINISH.md) | What is already in the tree, and the five steps that finish a wearable. Not a second checklist. |

Those open items are the old prerequisite list. The order is:

1. Resource table. A capability is granted when the app is loaded, not on each use. Pin access is a capability. No capability, no write. No mutex on the write.
2. Component version table. The package names `major.minor`. A different major refuses the load. A required minor newer than the firmware refuses. An older or equal minor runs. Deprecated logs a warning and still runs.
3. Loader. An ORP package in `/sdcard/apps/<name>/`. A bad file returns to the menu. The proof is a window with text.
4. Sleep. Deep sleep closes the apps, writes a little state to NVS and the pools to the card. Light sleep leaves them in RAM.
5. Filesystems. FAT, exFAT, LittleFS, and ext4: partition, read, and write.
6. The panel probe passes when the driver reaches READY. It cannot be asked for an ID.
7. USB is later. Host, device, or charge-only is a software choice. The connector can already be host or device.

## Still open, from those files

### Boundaries

- [x] File types live in `ofv_mode.h`. rShell, input, yap, and the file viewer do not include `d_sdc.h`.
- [x] `/fs` is `fs_command`. `remote_cmds.c` does not include a filesystem backend. Mount records `RES_SD` for `storage`. Eject and card-removed release it.
- [x] One claim door for GPIO and wireless. A script pin mode, write, or read calls `claim_gpio`. `oiria_gpio_write` and `oiria_wireless` already claimed. `on_syscall` is still unused. The doors are those functions, not a second switch.
- [ ] exFAT mount needs `FF_FS_EXFAT` in the IDF tree. LittleFS and ext4 read/write are in the tree. USB host MSC is in the component manifest. A stick on the bench is the proof. Device-mode MSC, the card as a PC drive, is a separate switch. Those open pieces are in `ashtodo.md`. They are not a second door.

### Boot, sleep, power

- [x] Idle policy: menu (no focused app, or the app named menu), 5 minutes without touch or an encoder event, and no stay request. `wake_sleep_if_idle` keeps VDDSDIO on, arms the timer, the ULP, GPIO, and UART0, and refuses if Wi-Fi or BLE is up. `light_sleep_enable` stays off so the compositor is not slept mid-frame. Current is not measured.
- [x] Hibernate is a deep sleep, not a RAM image. `/bootseq shutdown` and `/bootseq hibernate` save pools to `/sdcard/rpool/<app>_<n>.rpool` and the names to NVS namespace `appsleep`. Hibernate reopens those names after dplbs. Shutdown keeps the names and does not reopen. A periodic deep wake never enters dplbs, never restores, and does not write the list. Light sleep does not call this. Not run on the watch from this tree.
- [ ] Fuel gauge, charge-status pins, and battery sense are a board spin. See `BOARD_REVISION_TODO.md`. Firmware does not invent the pins.
- [x] have the on-boot logo gif (see /assets/logo/ dir) turned into a vector MicroSVG animation on boot. Done as procedural C vector code in `os_code/core/com/boot_splash.c`, with the shapes generated from `assets/logo/oiria-logo-b-v2.svg` into `boot_logo_data.h`, following the v3 fade-only timing in `assets/logo/storyboard.md`. It does not parse MicroSVG at runtime, because msvg is not linked. `boot_splash_cfg.animate` turns the animation off and shows the final lockup only. Checked on a host render of the real framebuffer code; not yet run on the chip.

### Apps

- [x] Loader: scan `/sdcard/apps` (`<name>.orp`, `<name>/<name>.orp`, or `<name>/app.orp`). Checks hardware bits and component versions, then `elf_loader` relocates the image. An undefined symbol that is not in `oiria_syms.inc` (or `oiria_attach`) is refused before relocate. The ELF entry calls `oiria_attach_app` with `oiria_app_ops`. `desktop/orp_build.sh` compiles one C file with the ESP32-S3 gcc and packs it. `apps/hello/hello.c` is the sample. The firmware side is `namespace oiria` in `ext_programs/host/`. A capability it did not set is refused. Scan admits and does not open. `app_load_orp`, `/app open`, and a hibernate restore open. A package with no window gets a text window. `/app list` prints the admitted names. The menu draws that registry. A failed start stays on the menu and unloads the package. Not run on the chip from this tree.
- [x] Menu reads the install directory. The rows are `list_registered_apps()`. That is the scan of `/sdcard/apps` and any firmware app that registered. No hardcoded name. Not run on the chip from this tree.
- [x] Firmware apps, compiled in, not loaded from the card. Settings is `os_code/applications/settings`. It reads and writes `v_env` in RAM and does not save `os.conf`. Phone opens the Bluetooth link or the USB terminal. Files is the horizontal browser and can show a picture or text. Browser is a touch reader and leaves a note where a picture would be. Health shows the day range and a live optical trace. Not run on the chip from this tree.
- [x] Streams: `cleanup_old_app` and `DestroyAllApps` unregister a pipe and release its `RES_PIPE` row before the app object is destroyed. A pool is a `RES_POOL` row from `establish_pool`. A pipe is a `RES_PIPE` row from `emplace_pipe`. Not run on the chip from this tree.

### Display and input

- [x] ST7789 probe follows the panel state machine. READY or SLEEP is present. ERROR is a failure. IDLE or PROBE is not finished, not absent, and does not enter rescue. There is no ID read.
- [ ] The first panel run has not happened. The order is in `ashtodo.md`.
- [x] Hit-testing and the widget tree exist. Face is a firmware app on that tree: a digit clock, a step count, and an arc. The menu lists it because it registered. A touch point reaches the focused app. Confirm the picture on the panel.
- [ ] Toolbar is a window class. Title bar uses the window name. Confirm that on the panel, not only on the desktop renderer.

### Radios and files

- [x] BLE peripheral. Service 0x0A10, write 0x0A11, notify 0x0A12. Heartbeat and the `53 4C` sleep window. `remote_handle_line` replies on the UART and on the notify. NimBLE if that stack is on, Bluedroid otherwise. The name in `bluetooth_autoconnect` is not dialed. Not run on the chip from this tree.
- [x] LoRa does not arm GPIO 10–13. Those defines are `GPIO_NUM_NC`. The probe returns not-found and does not configure a pin. The real chip select is still unnamed. Do not put the panel numbers back.
- [ ] CC1101 has no driver. `SPI_CS_RADIO` is commented out.
- [ ] exFAT mount, and a USB stick on the bench, are the open items in `ashtodo.md`. LittleFS and ext4 read/write are in the tree. FAT, NTFS list, ext4 inspect, query, HTTP get, eject, and `/sys` already go through `fs_command`.
- [ ] yapSys sends and receives. The compose screen is still the empty stub.

### Not required to leave experimental

Full DOM for a second chip. More fonts. A yap compose window. Device-mode USB MSC. The board respin. ext4 write is in the tree.

## Event listen

`wake_subscribe` resumes an app and leaves it up. `wake_listen` runs a function and returns. Listeners run first. `wake_service_return` sleeps afterward unless `wake_request_stay` or `force_wake` is set. Boot does not call it. The frame loop does not call it.

### The service

- [x] `wake_listen` / `wake_unlisten` beside `wake_sub`.
- [x] `wake_service_return` dispatches, then light-sleeps unless someone asked to stay. Nothing enters the first sleep yet.
- [x] Listeners registered from `wake_services_init` at the end of dplbs optional.

### Who listens

- [x] **LoRa send.** `yap_send` queues. The periodic listener arms one piece and does not spin. `DIO1` is not a wake source until its pin is a real GPIO, not the panel.
- [x] **LoRa receive.** The same kick calls `yap_poll` once.
- [x] **Notifications.** A stored note that asked to run during sleep fires here, and beeps if it asked. Alarm and timer writes go to the ULP fields when those symbols are linked.
- [x] **Buzzer.** That beep is `audio_tone`. It does not block.
- [x] **Heart rate.** One sample on the periodic wake, skipped while a live session is running. The LED is shut down after the drain.
- [x] **Shake.** Logs the motion sample and beeps if it is moving. Does not resume an app.
- [x] **BLE heartbeat.** No-op while BT is compiled out.
- [x] **Charge beep.** The listener is in. The pin is `GPIO_NUM_NC`, so it logs once.

These stay on `wake_subscribe`, not `wake_listen`: button, encoder, and an app the user opened. HTTP yap is not a sleep event. CC1101 is not a listener until a driver exists.
