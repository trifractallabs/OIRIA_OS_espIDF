December 26, 2026, 22:42 CST
-overall goal: an exercise session the firmware can run without a screen
-what specific changes you performed in this update: `fitness_start`, pause, resume, stop, and discard. Steps are the motion counter for the time the session is active. Heart rate is the live session this module starts. VO2max is 15.3 times max rate over rest rate. Current VO2 moves from one MET up to that max by heart-rate reserve, and only after the optical sensor has produced a rate this session.
-why: steps and heart rate already had their own services. A session is the piece that was missing. VO2 is an estimate. It stays zero when age and a resting rate were never given.
