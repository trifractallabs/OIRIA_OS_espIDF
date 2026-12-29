December 29, 2026, 02:20 CST
-overall goal: settings is its own app, and it lists the config the device actually has
-what specific changes you performed in this update: The app moved out of the ship folder into its own header, source, and this note, the same split as the face and the menu. The list is the fields in v_env. Enter or right raises a value, left lowers it. Phone, the sleep window, and stay-awake are extra because they are not fields. Clock, battery, temperatures, storage, boot count, the wifi and bluetooth tables, and the power mode are meters. They do not change.
-why: seven rows hid the rest of the config, and the app was sitting in the shared ship file.
