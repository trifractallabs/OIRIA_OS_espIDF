December 28, 2026, 16:01 CST
-overall goal: the old app list, on the widget tree
-what specific changes you performed in this update: Watch, Files, Browser, Pong, Snake, 2048, SigGen, Scope, Health, Settings, Keyboard, Toplethos, and Ducky register beside the menu. The menu is already the new launcher. Face stays the simple clock.
-why: the copies under `_deprecated` do not build. Each new one is smaller. SigGen plays on GPIO 35 because GPIO 4 is the panel data pin. Scope does not sample GPIO 1 because that is the backlight. Ducky types only if USB HID is already on. Browser shows the start of a fetched file instead of parsing HTML.
