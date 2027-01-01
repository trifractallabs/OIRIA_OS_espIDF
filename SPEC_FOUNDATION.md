# Foundation spec

One device. Apps sit on three foundations: drivers and kernel, a kernel rework, and a loader with a builder. Nothing here is a separate product. A watch face and a signal tool are apps. They use the same boot, the same drivers, the same loader.

Corrected 1 January 2027 against the tree. The driver table and the claim line below had fallen behind [FINISH.md](FINISH.md) and [MASTER_TODO.md](MASTER_TODO.md). The decisions in section 3 still hold. Where this file still says `app.json`, the package is an ORP header. See [ORP.md](ORP.md).

---

## 1. Subsystems the app system needs

### Drivers

A row is done when the part has a probe, or an explicit "no probe", and a present part has a call an app can make. An absent optional part logs and boot continues.

| Device | Probe | What an app can call | Still open |
|---|---|---|---|
| ST7789 | yes, no ID read | the window and canvas calls | First panel run. See [ashtodo.md](ashtodo.md). |
| Encoder | yes | input events | Confirm on the board. |
| Button | yes | input events | Confirm on the board. |
| CST816 | yes | one point, hit-testing | The point reaches the focused app. There is no gesture recognizer. |
| BMA400 | yes | `oiria_sensor` motion, the step counter | The interrupt pin is not wired. |
| MAX30102 | yes | heart rate, the fitness session, the day range, a live optical trace | VO2 needs a resting rate and a max. |
| SD | yes | `oiria_file_*` | exFAT mount, and a USB stick on the bench. LittleFS and ext4 write are in. [ashtodo.md](ashtodo.md). |
| USB serial | yes | the console | Phone file sync is the BLE path, not this probe. |
| BLE | no probe | the peripheral in [MASTER_TODO.md](MASTER_TODO.md) | `hrs_ble.h` has a null probe on purpose. |
| LoRa1262 | yes | yap send and poll | Do not arm GPIO 10–13. Those are the panel. |
| IST8310 | yes | the mag driver | Not an app call yet. |
| DS3231 | yes | the RTC driver | Not an app call yet. |
| PN532 | yes | the NFC driver | Not an app call yet. |
| CC1101 | no | nothing | Not on this board. |

### Kernel pieces apps need

| Piece | State |
|---|---|
| Boot state machine | dplbs. Rescue, default, product. A missing optional part does not rescue. |
| Device table | Generated registry plus the runtime table. |
| Wake | `wake_subscribe` resumes an app. `wake_listen` runs a function and returns. Light sleep is `wake_sleep_if_idle`. |
| App manager | Starts a registered app. Loads an ORP from the card. Scan admits and does not open. |
| Capabilities | Granted at load. A missing bit returns -1 from the host call. |
| Resource table | `res_claim` / `res_release_app`. A script pin mode, write, or read calls `claim_gpio`. `oiria_gpio_write` and `oiria_wireless` claim. `on_syscall` is unused. |
| Performance mode | `enter_performance` / `leave_performance`. |
| Unload | Stops the task, drops the app, then `esp_elf_deinit`. |

Complete when: an app starts, holds only what it was given, can be stopped, and a missing driver does not stop boot unless the config marks it critical. That is met in the tree. It has not been run on the chip.

---

## 2. Kernel rework

The kernel is the boot machine, the device table, wake, and who gets the CPU. rshell owns apps. Do not merge them.

### Keep

- dplbs states, in order: debug terminal, time, ULP, boot reason, emergency exit, light hardware, screen, table check, role resolve, medium, heavy, optional.
- Configs: rescue, default, product. Rescue is serial-only. Degraded never rescues.
- Device table: generated registry plus runtime status.
- Wake reason enum and priority. ULP force tag.

### Change

These were the rework. They are in the tree.

- **Subscribe.** `wake_subscribe` names a reason. `wake_dispatch` and `wake_on_cpu_return` call the resume hook. `wake_listen` is the path that runs and returns.
- **Resource table.** `res_claim` records pools, pipes, GPIO, wireless, SD, and wake. `res_release_app` runs on stop. A script pin or wireless use goes through the claim.
- **Performance mode.** `enter_performance(name)` pauses every other running app. `leave_performance` resumes only those.
- **Probes.** Encoder, button, USB serial, LoRa, the RTC, the magnetometer, and NFC have probes. BLE stays a null probe.
- **BOM rows.** IST8310, DS3231, and PN532 are real rows with real probes. They are not app-facing calls yet.

### Do not

- Do not add a second scheduler.
- Do not give apps a way to start a task the master does not know about.
- Do not make a missing optional device a rescue.

### Done when

Boot on a bare board reaches the menu or the serial prompt. A missing sensor is a log line. An app can be pinned and released. The master can print what every running app holds.

---

## 3. App loader and builder

### Decided 2026-12-20

- An installed app is an ORP package in `/sdcard/apps/<name>/`: an ELF plus the offsets the package format already has. That is the same idea as a manifest next to an ELF. There is no second loader.
- Before the loader, two tables. The resource table, and a component version table in the Arch sense: the package names the capabilities, the hardware, and the `major.minor` it needs. A different major refuses the load. A required minor newer than the firmware refuses. An older or equal minor runs. A deprecated component logs a warning and still runs.
- A capability is granted at load and not again. Pin access is one of those capabilities. If the package did not ask for it, the write does not happen. There is no mutex on the pin write.
- A loaded app may call the firmware. The proof that it loaded is a window with text.
- Deep sleep closes the app processes. A little state (the app names, and whether to reopen them) goes to NVS. The pools go to the SD card, one overwritten file per pool. Light sleep leaves the apps in RAM and does not tear them down. A periodic wake does not restore apps and does not write the name list.
- FAT, exFAT, LittleFS, and ext4 all need to partition, read, and write.
- USB waits. The connector can be host or device. The firmware later picks host, device, or charge-only.

The menu lists registered apps. Those names are the packages admitted from `/sdcard/apps` and any firmware app that registered. A failed start stays on the menu. Not run on the chip from this tree.

Spec, superseded by the decisions above where they disagree. The package is an ORP file, not a separate `app.json`. The checks below still apply.

- Install directory: `/sdcard/apps/<name>/app.elf` plus `app.json` (name, version, capabilities).
- Picker: file viewer, or a loader entry, lists `app.json` files and loads the matching ELF.
- Load calls the existing ELF path. No second loader.
- Failure: bad magic, missing import, or crash on start unloads and returns to the menu. A message. No reboot.
- Unload drops pools, pipes, GPIO, and the shared_ptr before `esp_elf_unload`.
- Capabilities in `app.json` are checked against the resource table before start. Denied means not started.
- Menu lists only apps that are registered or present in the install directory. Settings, Remote, Wireless, Calc, Stopwatch, Timer stay out until a real app is there.

### Builder

In this repo. `python desktop/orp_build.py` compiles one C or C++ file with the Xtensa toolchain and packs a `.orp`. The packer refuses an undefined symbol that is not in `oiria_syms.inc` or `oiria_attach`. There is no `app.json`. The capability bits, the name, and the hardware word are the ORP header. See [ORP.md](ORP.md).

The old paragraph that said the builder lived in another repo is wrong.

The artifact is a `.orp`, not `app.elf` plus `app.json`. The list below is the old shape. Do not build that.

- `app.elf`: Xtensa ELF, linked against the exported host symbols. The list of symbols is generated from the firmware build and checked in.
- `app.json`: name, version, capabilities (`sd`, `gpio`, `wireless`, `wake`), entry symbol.
- The builder refuses to emit an ELF that imports a symbol not in the list.

### App requirements and component versions (note, 2026-12-13)

`app.json`, and the ORP header for ORP apps, state three separate things. The loader checks each one before start. A missing or denied item means not started, with a message.

1. **Capabilities** (`sd`, `gpio`, `wireless`, `wake`). What the app is allowed to touch. Checked against the resource table and enforced at the claim door. A capability the app did not declare is refused when it asks.
2. **Required hardware** (`bma400`, `lora1262`, ...). Physical devices that must be present in `g_device_table`. Names match the `HRS_ENTRY` name and the `ORP_HW_*` name. A required device that is absent means not started. An optional device that is absent is the app's problem, not the loader's.
3. **Required components and versions** (`window_env`, `fb_text`, `yap`, ...). OS APIs the app calls, each with a minimum `major.minor` ABI version.

**Component version table (compile-time).** Same drop-in pattern as `HRS_ENTRY`. Each OS component declares `COMP_ENTRY(name, major, minor, status)` in its own header, with status `active` or `deprecated`. A generator collects them into one compile-time table, the way `gen_hw_regtable.py` builds the hardware registry.

**Loader rule and deprecation path.**

- `major` must match exactly. A different major is a breaking ABI change.
- OS `minor` must be `>=` the required `minor`.
- Bumping `minor` adds features, or marks old APIs deprecated. The loader logs a deprecation warning and the app still runs.
- Bumping `major` removes the deprecated APIs. An app built for the old major is refused with a version mismatch message. It does not crash.

**Builder tie-in (off device).** The component version table is exported next to the host symbol list. The ELF builder checks the app's required component versions at build time, and the loader checks them again at load time.

Example `app.json`:

```json
{
  "name": "signal_tool",
  "version": "0.3.0",
  "entry": "app_main",
  "capabilities": ["sd", "gpio"],
  "hardware": ["bma400", "lora1262"],
  "components": {
    "window_env": "1.2",
    "fb_text": "1.0",
    "yap": "2.1"
  }
}
```

### Done when

You copy `app.elf` and `app.json` to `/sdcard/apps/<name>/`, pick it on the device, and it draws a window. A bad file returns to the menu. Removing the directory removes the app.

---

## Order of work

1. Finish probes and BOM rows. Apps cannot target a device the table hides.
2. Resource table and wake subscribe. In. `res_table`, `wake_sub`, `enter_performance`.
3. Loader picker and failure path. Builder repo emits the artifact.
4. Apps. After the three above.


---

## Next: the loader around the existing ELF call

The menu is the picker. It draws the registry. A bad file is not admitted. A start that throws unloads and leaves the menu up. Light sleep is the idle path in `MASTER_TODO.md`. Not run on the chip from this tree.
