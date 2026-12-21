# Boot system — pre-rework notes (2026-12-02)

Intent: ordered state machine (dplbs) that merges /sss, ULP, boot reason, and the device table. Debug terminal first. Do not remove capabilities.

## What the system does today (before rework)

Entry: `app_main` in `tusb_hid_example_main.cpp`.

Order of calls (linear, no table):

1. `nvs_flash_init` (erase+retry on no-free-pages / new-version).
2. `device_table_boot` + dump. Rescue flag set on critical miss. Probes run before buses exist, so most return NOT_FOUND.
3. `v_env.headless = false`. Always start as master (SOLO).
4. `boot_check_why_awake()` → `wake_check_t`. Result currently discarded.
5. `boot_mode_select_if_held()` → early role. Menu-held path is LCD+encoder. Serial rescue window (3000 ms) listens for `/bootseq` even if button not held. Commands: setconfvar mode, getconfvar, shutdown, flash, help, status.
6. PM config from `v_env` defaults. light_sleep off.
7. Input queue create (32 × InputEvent). `startInputTask()`.
8. `stage_1_encoders()`.
9. `boot_stage2andaHalf()`.
10. `stage_3_spi_set(true)`.
11. `stage_3_sd_mount()`.
12. `os_conf_load("/sdcard/conf/os.conf")` + `os_conf_apply_power()`. Depends on SD. No fallback if mount failed.
13. `notification_system_init()`.
14. `hr_metrics_init()`, `hr_live_init()`, `hr_profile_init()`.
15. `load_ulp()` — loads RISC-V binary, wakeup period 60 s, runs.
16. `ble_link_start()`.
17. `bootloader_final_app()`:
    - delay 50 ms
    - `boot_role_resolve()` — may demote to PUPPET or switch to TYRANT
    - `v_env.headless = !boot_has_display(role)`
    - continues into app start (details in same function)

Other capabilities present:

- `/sss` shared state (`sss/shared_state.c`) reads ULP hour/minute/wake_main_now.
- Serial rescue always available on console UART0 115200. Same text can later feed rshell.
- Wake reason enum and priority exist. ULP force-wake tag bits exist.
- Device table: compile-time registry + runtime entries, criticality, dump, add for virtual devices.
- Stages live in `Fboot/bootfunctions.cpp`: encoders, i2c scan, stage2andaHalf, spi set/deinit, sd mount/unmount/remount, lcd deinit/reinit.

## Intent for rework

- Name: dplbs (data-table polymorphic lean boot system).
- Ordered state machine with clean handoffs.
- Sequence (simplified, user-specified):
  1. Debug terminal first (serial rescue ready immediately).
  2. Time.
  3. ULP.
  4. Boot reason.
  5. Check for emergency exit.
  6. Load light hardware.
  7. Load screen.
  8. Check table for non-critical hardware.
  9. Load medium hardware.
  10. Load heavy hardware.
  11. Optional checks.
- Per-role default load sequence (SOLO / TYRANT / PUPPET).
- Hardware table split by category. Sequence consults device table.
- Merge existing: /sss, ULP, boot reason, device table, serial rescue, all current stages.
- Do not remove any capability. Every current call remains reachable.

## Capabilities that must survive

- NVS init with erase retry.
- Serial rescue window and `/bootseq` commands.
- Menu-held early role select.
- Master-first until `boot_role_resolve`.
- Wake reason capture.
- PM config.
- Input queue + input task.
- Encoder stage.
- I2C / stage2andaHalf.
- SPI + SD mount.
- os.conf load + power apply.
- Notification init.
- HR metrics/live/profile init.
- ULP load and run.
- BLE start.
- Final role resolve and app start.
- Device table probe/dump/add.
- /sss shared state read from ULP.
- LCD/SD deinit/reinit helpers.

## After rework (dplbs)

- New files: `dplbs.h`, `dplbs.c`.
- `app_main` keeps: NVS, device_table_boot+dump, headless=false, boot_check_why_awake, boot_mode_select_if_held, PM is now inside LIGHT_HW, input queue + startInputTask.
- Former linear calls moved into dplbs states:
  - DEBUG_TERM: notes serial rescue (already started by mode select).
  - TIME: baseline log.
  - ULP: load_ulp.
  - BOOT_REASON: boot_check_why_awake, stores primary.
  - EMERGENCY_EXIT: checks rescue flag.
  - LIGHT_HW: PM, stage_1_encoders, boot_stage2andaHalf, stage_3_spi_set.
  - SCREEN: checks device table for st7789.
  - TABLE_CHECK: dump + critical check.
  - MEDIUM_HW: sd mount, os.conf, notifications.
  - HEAVY_HW: HR inits, ble_link_start.
  - OPTIONAL: placeholder.
  - ROLE_RESOLVE: bootloader_final_app unless rescue.
- No capability removed. Every former call is still invoked from a state or from the early path.
- Per-role sequences and conf fallback are noted as next. SOLO sequence is the default.

## Order

Medium (card mount, `os.conf`, power) runs before the screen and before role resolve. The role is then:

1. menu or `/bootseq` this boot
2. `bootRole` in the file that loaded
3. `headless = true` in that file
4. NVS, only if the file named no role
5. solo

Puppet skips the screen and the heavy stage. Rescue still skips app start inside role resolve. A periodic deep wake never enters this sequence.

## Boot reason expansion

S_BOOT_REASON now:
- Stores full wake_check_t fields in dplbs_ctx (primary, reasons, force_wake, ulp_raw).
- Sets stay_awake when force_wake is true. Later PM/sleep must honor it.
- Clears ulp_force_tag after read (weak symbol) so the next boot does not see a stale tag.
- Logs the record. Notification system is not up yet; the ctx is the handoff until MEDIUM.

## Hardware registration (compile-time)

- `hardware/hrs/hrs_<device>.h` — one HRS_ENTRY per peripheral. Immutable description.
- `scripts/gen_hw_regtable.py` — scans `hrs_*.h` recursively under `hardware/` and `components/` (skipping `hrs_common.h` and directories starting with `_deprecated`, `build`, or `.`), in relative-path order, and writes `os_code/core/com/hardware_auto_regtable.{h,c}`. A drop-in driver can keep its `hrs_<name>.h` next to its code. Two entries with the same device name are an error that names both files.
- Regenerated every build: the CMake target `hw_regtable` always runs the script, and the script only rewrites the outputs when they change, so an unchanged registry does not rebuild.
- Immutable: g_hw_auto_registry (const).
- Mutable: g_device_table (runtime status, filled by device_table_boot).
- Probes are weak stubs returning NOT_FOUND until a driver provides a real probe.
- Registered: st7789, cst816, encoder, button, bma400, max30102, sd, ble, usb_ser, lora1262.

## Per-role sequences

- SOLO: full path including screen.
- TYRANT: same as SOLO (collective link is a later optional).
- PUPPET: skips screen. Table check and role resolve still run.

December 20, 2026, 21:40 CST
- Boot on a bench must keep running when a later-board part is missing, and deep sleep must close apps without dropping their pools.
- Default hw config is bench (`HW_CFG_DEFAULT`). An unknown `/bootseq setconfvar hwcfg` is rejected instead of becoming product. The device table treats NOT_FINISHED as PROBE, and only ABSENT or ERROR count as down. `probe_sd` is the mounted card. Component versions are `comp_require`. Names and the hibernate flag also go to NVS namespace `appsleep`. Pools go to `/sdcard/rpool`.
- A typo on hwcfg used to select product and refuse the boot. A probe that has not run is not a missing chip. The periodic deep wake must not write the name list.

