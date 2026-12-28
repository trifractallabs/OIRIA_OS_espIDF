December 28, 2026, 15:25 CST
-overall goal: a script pin write has to pass the same claim as a package
-what specific changes you performed in this update: pin mode, digital write, and digital read call `claim_gpio` on the focused app. A missing capability or a pin another app holds does not touch the pin.
-why: the capability check alone still wrote. `oiria_gpio_write` and `oiria_wireless` already claim. The script host was the path that did not.
