December 22, 2026, 12:05 CST
-overall goal: the menu lists the install directory and stays up when a package does not start
-what specific changes you performed in this update: `menu_app` is in the build. Its rows are `list_registered_apps()`, which is the scan of `/sdcard/apps` plus any firmware app that registered. `MenuApp` is not a row. Enter calls `open_app`. Not-found and a failed start leave the menu up and draw the line for two seconds. Boot opens this menu. The deprecated launcher is not compiled.
-why: the old menu hardcoded names that are not in the build. A failed open has to come back here, not reboot.
