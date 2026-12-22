December 21, 2026, 20:38 CST
-overall goal: light sleep pauses packages that asked to sleep
-what specific changes you performed in this update: `wake_sleep_if_idle` calls `apps_pause_sleepable(1)` before `esp_light_sleep_start` and `apps_pause_sleepable(0)` after, including when sleep is rejected.
-why: light sleep leaves the apps in RAM. A package with `SLEEPABLE` needs `on_pause` and `on_resume`. Firmware apps are not paused here.
