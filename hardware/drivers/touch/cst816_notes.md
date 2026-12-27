December 26, 2026
-overall goal: the boot table can see the touch controller
-what specific changes you performed in this update: `probe_cst816` reads register 0xA7 and accepts 0xB4, 0xB5, or 0xB6, then drops the bus device.
-why: the weak stub was the only probe, so touch was always absent. Input still calls `cst816_init` later.
