December 20, 2026, 21:40 CST
- Deep sleep closes the running apps. Light sleep and the periodic deep wake do not.
- `commit_deep` writes each pool to `/sdcard/rpool/<app>_<index>.rpool` through `DataPool::save_to_rpool`, then the names and the hibernate flag to NVS `appsleep`. Shutdown keeps the names and does not reopen. Hibernate reopens them after dplbs. An empty running list does not replace the saved names. A package open with no window gets a text window via `registerWindow`.
- Pools are the unit `save_to_rpool` already writes. The app-manager call is the one door. The early boot menu has no apps, so that call only flips the flag. `add_window` is not a method on the window manager.
