December 26, 2026, 23:03 CST
-overall goal: read the chip's own step count
-what specific changes you performed in this update: `bma400_step_counter_on` sets INT_CONFIG1.step_int_en without clearing the other bits. `bma400_step_count` reads the 24-bit STEP_CNT burst.
-why: that counter is what keeps going while the CPU is in light sleep. The wrist profile is already the reset default, so the 24 config registers are left alone.

December 26, 2026
-overall goal: the boot table can see the accelerometer
-what specific changes you performed in this update: `probe_bma400` reads the chip id at 0x14, then 0x15, and removes the bus device. `motion_start` still does the real init.
-why: the only `probe_bma400` in the tree was the weak stub, so the table said the part was absent.
