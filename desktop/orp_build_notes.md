December 28, 2026, 15:01 CST
-overall goal: a C++ subset that still packs as one .orp
-what specific changes you performed in this update: a `.cpp` file is compiled with Xtensa g++ and `-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit`. The packer names the runtime symbol it refused (`new`, RTTI, `__cxa_*`). `apps/hello/hello.cpp` is a class, a template, and an `extern "C"` entry.
-why: the loader runs `.init_array` and `.fini_array`, but it does not ship libstdc++ or an exception personality. Turning those flags on is what keeps the ELF inside the host symbol list. A global must not call into the host, because its constructor runs before `entry`.

December 26, 2026, 23:44 CST
-overall goal: one app build command on Windows and Linux
-what specific changes you performed in this update: `orp_build.py` finds `xtensa-esp32s3-elf-gcc` (or the `.exe`) on PATH or under `~/.espressif/tools`, compiles with the same flags the shell script used, and calls `orp_pack.write_orp`. `orp_build.sh` only execs that Python. `ORP.md` shows the Python command first.
-why: the packer was already Python. The shell script was the part that needed `sh`, `mktemp`, and `python3`, which Windows does not have unless Git Bash is installed. No new window was added. The GTK tree stays a leftover.
