# Finish the device

The documentation is already split. This page does not replace those files. It says what each one is, what the tree already contains, and the short list that is still between this tree and a watch you can wear.

Nothing on this page has been run on the chip from this tree.

## Where it is written

| File | What it is |
|---|---|
| [README.md](README.md) | What the OS is for. |
| [BUILD.md](BUILD.md) | ESP-IDF 5.5.2, clone, `idf.py build`, flash. |
| [ORP.md](ORP.md) | The app package, the C and C++ subset, and the desktop build command. |
| [SPEC_FOUNDATION.md](SPEC_FOUNDATION.md) | What an app is allowed to assume. Corrected against the tree on 28 December 2026. |
| [MASTER_TODO.md](MASTER_TODO.md) | The open boxes. Do not copy them into a second list. |
| [ashtodo.md](ashtodo.md) | Things only a person at the board can do: the first panel run, exFAT, LittleFS, ext4 write, USB MSC. |
| [BOARD_REVISION_TODO.md](BOARD_REVISION_TODO.md) | The next PCB. Battery sense, charge pins, USB-C flip, temp sensor, protection, the expansion port. |
| [todo_suggested_apps.md](todo_suggested_apps.md) | Apps other watches ship. Not a commitment. |
| [styleguide.md](styleguide.md) | How code in this tree is written. |

`prereqs.md` is only a pointer. The old "next is sleep" line in it is finished.

## Done in the tree

Boot, sleep, and power. dplbs brings the device up. Idle is the menu, five minutes, no radio. Light sleep keeps apps in RAM and keeps the step counter on the BMA400. Hibernate writes pool files and the app names, then deep-sleeps. Shutdown keeps the names and does not reopen them. There is no fuel gauge. The board does not have the pins.

Drivers that probe. The panel, touch, accelerometer, heart-rate sensor, RTC, magnetometer, NFC, LoRa, encoder, button, and USB serial each have a probe. The panel cannot answer an ID read. Before init the probe returns not-finished, and that is not a rescue. BLE has no probe. The radio is started as a peripheral.

Motion and heart rate. Steps are the chip's own counter. The CPU reads it once a second and again after light sleep. A fitness session can be started, paused, and stopped with no screen. VO2 is an estimate and stays zero until a resting rate and a max rate exist.

Apps. An `.orp` is scanned from `/sdcard/apps`, checked, and relocated. A bad import is refused before relocate. The menu lists whatever was admitted, plus the firmware apps. Those are compiled in. They are not packages on the card. The set is the menu, Face, Watch, Files, Browser, Pong, Snake, 2048, SigGen, Scope, Health, Keyboard, Toplethos, Ducky, Phone, and Settings. Settings is its own folder, `os_code/applications/settings`, and edits `v_env` in RAM. It does not write `os.conf` back, so a reboot drops those edits. Phone starts Bluetooth or the USB terminal. Files is a horizontal browser and can show a picture or text. Browser is a touch reader. Health shows a day range and a live optical trace. SigGen does not drive the panel data pin. Scope does not sample the backlight. Pipes and pools are claimed and released. The desktop command that builds a package is `python desktop/orp_build.py`. It runs on Windows and Linux. A `.cpp` file is the subset in [ORP.md](ORP.md): no exceptions, no RTTI, no `new`, no libstdc++.

Files. FAT mount and reformat, ext4 inspect, and ext4 read/write through lwext4. LittleFS mounts the internal `sys` partition. NTFS list, eject, and `/fs` go through one command door. exFAT mount still needs `FF_FS_EXFAT` in the IDF tree. USB host MSC is compiled in. A stick has not been proven from here.

## Not required to call it finished

These stay open and do not block a first wearable:

- A full DOM, more fonts, a yap compose window.
- exFAT mount, until the IDF `ffconf.h` line is set. Device-mode MSC (the card as a PC drive).
- The CC1101. It is not on this board. It is a companion, off the expansion port.
- The board respin. Firmware does not invent battery, charge, or temperature pins.

## What is left

One step needs the board. The other four from the previous list are in the tree.

1. **PSRAM is already on.** `CONFIG_SPIRAM`, octal, 80 MHz, and `CONFIG_FREERTOS_HZ=1000` are set in `sdkconfig`. The earlier note that they were unset was wrong.
2. **Flash it and look at the panel.** This tree still has not been flashed from here. The checklist is in [ashtodo.md](ashtodo.md): ready log, black clear, boot text, the menu, then Face, no watchdog reset.
3. **The claim hole is closed for scripts.** Pin mode, digital write, and digital read call `claim_gpio`. `oiria_gpio_write` and `oiria_wireless` already did. The OS's own Wi-Fi start is not an app.
4. **Face is the widget app.** A digit clock, a step count, and an arc. The menu lists it because it registered. It has not been seen on the glass.
5. **LoRa is not armed.** The four pins are `GPIO_NUM_NC`. The probe returns not-found and does not configure GPIO 10–13. Put the real pins in `wiring.h` when they are named.

FAT, ext4 read/write, and LittleFS are in the tree. You were right. exFAT mount is still the one line in the IDF `ffconf.h`. USB host MSC is in the component manifest. A stick on the bench is the proof. The respin is still what makes the battery readable.

