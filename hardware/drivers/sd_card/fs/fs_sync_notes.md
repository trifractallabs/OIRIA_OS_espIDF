December 23, 2026, 19:55 CST
-overall goal: the phone can put a file on the card, or take one off, without a second protocol
-what specific changes you performed in this update: `/fs push <path> <size>` opens a file under `/sdcard` and the following BLE writes are the bytes. `/fs pull <path>` notifies `fs: <size>` and then the bytes. `/fs abort` as a whole write cancels a push. Anything over 256 KiB is refused. `/fs expose` was already the USB path: the card becomes a drive and local `/sdcard` goes down until eject.
-why: a notify reply cannot carry a file, and the USB expose path is the wrong tool for one package. A path outside `/sdcard`, or one that contains `..`, is refused.
