December 22, 2026, 12:05 CST
-overall goal: a pipe is gone before the app object, and a start that throws does not stay running
-what specific changes you performed in this update: `drop_pipes_for` unregisters the pipe and releases its `RES_PIPE` row while the `AppBase` is still alive. `cleanup_old_app` does that first. `DestroyAllApps` clears the pipes before `force_close`. `start_task` returns false when the task is not created or `on_start` throws. `open_app` then drops pipes, releases the rows, and unloads a package. Pools were already `RES_POOL` rows from `establish_pool`.
-why: the pump was holding the pipe until after the apps were destroyed. A package that throws in `on_start` has to be unmapped, and the menu has to remain.
