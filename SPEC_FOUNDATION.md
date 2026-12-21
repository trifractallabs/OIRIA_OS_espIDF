# Foundation spec

One device. Apps sit on three foundations: drivers and kernel that are not finished, a kernel rework, and a loader with a builder. Nothing here is a separate product. A watch face and a signal tool are apps. They use the same boot, the same drivers, the same loader.

---

## 1. Subsystems the app system needs, that are not done

An app can assume these exist. Today several do not.

### Drivers

| Device | In table | Probe | Driver | Missing for apps |
|---|---|---|---|---|
| ST7789 | yes | yes | yes | Color swap is per-driver. Dirty-row redraw is not the default path. |
| Encoder | yes | no | yes | No probe. Absent encoder is not reported. |
| Button | yes | no | partial | No probe. Menu-hold path exists. No general press event. |
| CST816 | yes | yes | partial | One point. No pointer model, no double-tap, no hit-test into a window. |
| BMA400 | yes | yes | yes | Shake-wake works. No app-facing read of x/y/z. |
| MAX30102 | yes | yes | yes | Health app reads it. Not a shared sensor read. |
| SD | yes | yes | yes | FAT works. ext4 and NTFS are not behind the app API. |
| USB serial | yes | no | yes | Console works. No probe. Phone link is a separate app. |
| BLE | yes | no | no | `CONFIG_BT_ENABLED` unset. Entry is a placeholder. |
| LoRa1262 | yes | no | no | Entry only. No driver, no probe. |
| IST8310 mag | no | no | no | On the BOM. Not in the table. |
| DS3231 RTC | no | no | no | On the BOM. Time comes from elsewhere. |
| PN532 NFC | no | no | no | On the BOM. Not in the table. |

Complete when: every BOM part is a row. A row has a probe or an explicit "no probe, assume present". A present device has a read or write function an app can call. An absent device is degraded, not fatal, unless the active config says critical.

### Kernel pieces apps need

| Piece | State | Missing |
|---|---|---|
| Boot state machine | exists | Rescue, default, product configs exist. Role resolve is after table check. |
| Device table | exists | Mutable runtime table. Immutable registry is generated. |
| Wake reason | exists | An app subscribes (`wake_subscribe`). A matching wake resumes it. `wake_on_cpu_return` is the call after light sleep. |
| App manager | exists | Starts registered apps. Does not load from storage. |
| Capability checks | partial | GPIO, wireless, wake, SD are gated. GPIO and wireless are also exclusive rows. |
| Resource table | exists | `res_claim` / `res_release_app`. GPIO and wireless refuse a second owner. |
| Performance mode | exists | `enter_performance` / `leave_performance`. Pauses every other app. Screen and input are not apps. |
| Unload | partial | `unload_app` drops the shared_ptr. Bad ELF still risks a reboot. |

Complete when: an app starts, holds only what it was given, can be stopped, and the master can say what it held. A missing driver does not stop boot unless the config marks it critical.

---

## 2. Kernel rework

The kernel is the boot machine, the device table, wake, and who gets the CPU. rshell owns apps. Do not merge them.

### Keep

- dplbs states, in order: debug terminal, time, ULP, boot reason, emergency exit, light hardware, screen, table check, role resolve, medium, heavy, optional.
- Configs: rescue, default, product. Rescue is serial-only. Degraded never rescues.
- Device table: generated registry plus runtime status.
- Wake reason enum and priority. ULP force tag.

### Change

- **Subscribe.** `wake_subscribe` names a reason. `wake_dispatch` (boot) and `wake_on_cpu_return` (after light sleep) call the resume hook. A reason with no subscriber is logged, not dropped.
- **Resource table.** `res_claim` records pools, pipes, GPIO, wireless, SD, and wake. `res_release_app` runs on stop. A second app asking for the same GPIO or the wireless row is refused.
- **Performance mode.** `enter_performance(name)` pauses every other running app. `leave_performance` resumes only those. Screen and input are not in the app list, so they keep running.
- **Probe completion.** Encoder, button, USB serial get probes. BLE and LoRa stay absent until a driver exists, and the table says so.
- **BOM rows.** IST8310, DS3231, PN532 get `hrs_*.h` rows with a null probe and a note. They are visible. They are not pretended to work.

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

Today: menu entry "Load test_app" with a hardcoded name. `rshell_elif_link` can load an ELF from a path. No picker. No install directory. A bad ELF can take the device down.

Spec, superseded by the decisions above where they disagree. The package is an ORP file, not a separate `app.json`. The checks below still apply.

- Install directory: `/sdcard/apps/<name>/app.elf` plus `app.json` (name, version, capabilities).
- Picker: file viewer, or a loader entry, lists `app.json` files and loads the matching ELF.
- Load calls the existing ELF path. No second loader.
- Failure: bad magic, missing import, or crash on start unloads and returns to the menu. A message. No reboot.
- Unload drops pools, pipes, GPIO, and the shared_ptr before `esp_elf_unload`.
- Capabilities in `app.json` are checked against the resource table before start. Denied means not started.
- Menu lists only apps that are registered or present in the install directory. Settings, Remote, Wireless, Calc, Stopwatch, Timer stay out until a real app is there.

### Builder (off device)

Not in this repo. A desktop tool takes app source and emits `app.elf` and `app.json`. This repo consumes the artifact. The README claim of an in-tree builder is removed or pointed at the other repo.

Spec for the artifact:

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

Wake subscribe, the resource table, and performance mode are in. Light sleep itself is still not entered by an idle policy.

- Scan `/sdcard/apps/<name>/`, read `app.json`, call the existing loader.
- A bad file unloads and returns to the menu.
- Capabilities in `app.json` are checked against the resource table before start.
