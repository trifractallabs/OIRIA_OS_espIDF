December 26, 2026
-overall goal: the boot table can see the accelerometer
-what specific changes you performed in this update: `probe_bma400` reads the chip id at 0x14, then 0x15, and removes the bus device. `motion_start` still does the real init.
-why: the only `probe_bma400` in the tree was the weak stub, so the table said the part was absent.
