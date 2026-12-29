December 28, 2026, 19:18 MST
-overall goal: a page fetch that can reach https and cannot fill the card
-what specific changes you performed in this update: `fs_http_get_n` stops after a byte cap. Zero still means no cap, which is what `fs_http_get` uses. The client sends `Oiria` as the user agent. If the build has the certificate bundle, https uses it.
-why: GitHub Pages and Neocities are https, and a page should not be allowed to write without a limit.
