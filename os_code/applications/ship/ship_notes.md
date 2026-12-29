December 28, 2026, 16:01 CST
-overall goal: the old app list, on the widget tree
-what specific changes you performed in this update: Watch, Files, Browser, Pong, Snake, 2048, SigGen, Scope, Health, Settings, Keyboard, Toplethos, and Ducky register beside the menu. The menu is already the new launcher. Face stays the simple clock.
-why: the copies under `_deprecated` do not build. Each new one is smaller. SigGen plays on GPIO 35 because GPIO 4 is the panel data pin. Scope does not sample GPIO 1 because that is the backlight. Ducky types only if USB HID is already on. Browser shows the start of a fetched file instead of parsing HTML.

December 28, 2026, 16:08 CST
-overall goal: the file app should keep the path on screen the way Strata does
-what specific changes you performed in this update: Files is two text columns. The left is the directory, directories first. The right is the selection, either the next folder or the start of a text file. Right enters. Left climbs. A file scrolls in the right column instead of replacing the list.
-why: one stacked list hid the folder you came from, and it treated a failed open as a directory. The columns are the split that fits a narrow panel.

December 28, 2026, 16:12 CST
-overall goal: the picture and the text edit live in the file app
-what specific changes you performed in this update: Enter on a text file or an image collapses the names to about a tenth of the width. The rest is the picture, or the lines. Up and down move a line, or change the character under the caret once Enter starts an edit. Back writes the text and returns to the columns.
-why: a separate viewer replaced the folder. The rail stays so the file you opened is still on screen.

December 28, 2026, 16:56 CST
-overall goal: a health screen on the session that already exists
-what specific changes you performed in this update: Health shows the rate, oxygen, steps, a spark of the recent rates, and a walk, run, ride, or strength session. Enter starts, pauses, and resumes. Back stops and writes it. While the session is running the optical sensor stays on and is drained from the app tick. The wake sample still refuses to run during that session, then the LED goes off when the session ends.
-why: the previous screen only printed the log, and starting a live session stopped the only sampler.

December 28, 2026, 17:02 CST
-overall goal: the day chart and the live trace other watches show
-what specific changes you performed in this update: Right moves from today to a 24-hour range chart, then to a live pulse wave. Each hour keeps its lowest and highest rate and that chart is stored for the day. The live page leaves the optical sensor on and draws the pulse. It is not EEG. This watch has no electrodes for that.
-why: a single number is not the screen people expect, and calling the optical wave EEG would be false.

December 28, 2026, 19:18 MST
-overall goal: a browser you can read with a finger
-what specific changes you performed in this update: The browser reads a static page into lines, keeps the links, and drops scripts and styles. A drag scrolls. A tap on a link follows it. Swipes also move. The start page points at Neocities and GitHub Pages. A fetch stops at 48 KiB, and https uses the certificate bundle when the build has one.
-why: the old screen showed the first bytes of a bookmark, and a touch never reached the app.

December 28, 2026, 23:59 CST
-overall goal: a picture placeholder, a phone link, and a settings list
-what specific changes you performed in this update: An image in a page is four lines, in brackets, saying the chip cannot load that element. Phone starts bluetooth (the watch name is Oiria) or the USB serial terminal. Settings is a list: phone, sleep window, stay awake, brightness, clock, battery, and debug. Starting bluetooth a second time does nothing.
-why: the page skipped pictures with no mark, and settings was one line of time and a link flag.

December 29, 2026, 02:20 CST
-overall goal: settings does not live in this folder
-what specific changes you performed in this update: The settings source left ship. It is os_code/applications/settings, with its own header and note. The menu still reaches it because register_shipped calls register_settings.
-why: it is its own app, and the ship file was the wrong place for the whole config.





