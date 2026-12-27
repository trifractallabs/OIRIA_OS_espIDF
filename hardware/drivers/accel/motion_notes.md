December 26, 2026, 23:20 CST
-overall goal: let the chip own the step count
-what specific changes you performed in this update: removed the host peak detector. The task still reads pose at 25 Hz. It reads the chip's step register once a second, and again when light sleep ends. The same fold is used both times, so a step is not added twice.
-why: the BMA400 already counts. The CPU only needs the total. The interrupt pin is not wired, so this is a read, not an IRQ. The 4-per-second cap went with the peak detector. The chip's own wrist detector is the counter now.

December 26, 2026, 23:03 CST
-overall goal: cap a sprint at 4 steps a second, and do not lose steps in light sleep
-what specific changes you performed in this update: the quiet gap is 250 ms. Before light sleep the poller parks and the chip drops to low-power with its own counter still on. On wake that delta is added, then the poller runs again.
-why: the poller is a CPU loop. Light sleep freezes it. The BMA400 already counts steps without the CPU, including in low-power. The 4-per-second cap is only the awake peak detector. The chip's own detector covers the sleep.
