December 28, 2026, 16:56 CST
-overall goal: a live heart-rate session has to keep getting samples
-what specific changes you performed in this update: The wake sample and the session share one device. `max30102_session_pump` leaves the LED on and drains the FIFO while a live session is running. `max30102_session_rest` turns it off. The wake path still does nothing during that session.
-why: the wake sample returned immediately while a session was running, and nothing else drained the FIFO, so the session stayed empty.

December 28, 2026, 17:02 CST
-overall goal: a day of rates, and a live pulse wave
-what specific changes you performed in this update: Each accepted rate updates the hour it landed in. The 24 ranges are kept in NVS for that calendar day. `max30102_trace` leaves the LED on and returns the IR wave with the average removed, which is the live trace.
-why: the log had no clock hour, so a day chart could not be drawn, and nothing exposed the pulse wave.

