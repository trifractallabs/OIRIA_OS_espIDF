#!/usr/bin/env python3
"""One C or C++ file to a .orp. Same flags on Windows and Linux.

  python desktop/orp_build.py apps/hello/hello.c hello NEEDS_WINDOW
  python desktop/orp_build.py apps/hello/hello.cpp hello NEEDS_WINDOW
  python desktop/orp_build.py apps/mine/app.c Mine NEEDS_WINDOW,TAKES_INPUT assets.bin

The compiler is the ESP-IDF Xtensa gcc or g++. Host gcc will not pack.
XTENSA_GCC may point at the gcc binary. g++ is the same path with g++ in the name.
Otherwise this looks on PATH, then in ~/.espressif/tools, or under IDF_TOOLS_PATH.

C++ is a subset. Exceptions, RTTI, new/delete, and libstdc++ are off.
A class, a namespace, a template, and a stack object are fine.
The entry symbol must be extern "C". A global constructor runs before
entry, so it must not call oiria_*.
"""
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import orp_pack

ROOT = Path(__file__).resolve().parents[1]
GCC_NAME = "xtensa-esp32s3-elf-gcc"
CPP_SUFFIXES = {".cc", ".cpp", ".cxx", ".C"}

# These keep g++ from emitting a runtime the watch does not have.
# -fno-use-cxa-atexit puts global destructors in .fini_array.
# The loader runs that array from esp_elf_deinit. It does not call __cxa_finalize.
CPP_FLAGS = [
    "-std=gnu++17",
    "-fno-exceptions",
    "-fno-rtti",
    "-fno-threadsafe-statics",
    "-fno-use-cxa-atexit",
    "-fno-unwind-tables",
    "-fno-asynchronous-unwind-tables",
]


def find_gcc():
    given = os.environ.get("XTENSA_GCC", "").strip()
    if given and Path(given).is_file():
        return given
    for name in (GCC_NAME, GCC_NAME + ".exe"):
        found = shutil.which(name)
        if found:
            return found
    tools_roots = []
    idf_tools = os.environ.get("IDF_TOOLS_PATH", "").strip()
    if idf_tools:
        tools_roots.append(Path(idf_tools) / "tools" / "xtensa-esp-elf")
    tools_roots.append(Path.home() / ".espressif" / "tools" / "xtensa-esp-elf")
    cands = []
    for tools in tools_roots:
        if not tools.is_dir():
            continue
        cands.extend(tools.glob("*/xtensa-esp-elf/bin/" + GCC_NAME))
        cands.extend(tools.glob("*/xtensa-esp-elf/bin/" + GCC_NAME + ".exe"))
    if not cands:
        return ""
    cands.sort(key=lambda p: p.as_posix())
    return str(cands[-1])


def sibling_tool(gcc, token):
    name = Path(gcc).name
    swapped = name.replace("gcc", token)
    path = str(Path(gcc).with_name(swapped))
    if Path(path).is_file() or shutil.which(path):
        return path
    return ""


def compiler_for(gcc, src):
    if src.suffix not in CPP_SUFFIXES:
        return gcc, []
    gxx = sibling_tool(gcc, "g++")
    if not gxx:
        raise SystemExit(
            "C++ file, but xtensa g++ was not next to " + gcc)
    return gxx, CPP_FLAGS


def compile_one(gcc, src, elf):
    cc, extra = compiler_for(gcc, src)
    cmd = [
        cc, "-mlongcalls", "-fPIC", "-shared", "-nostdlib", "-nostartfiles",
        "-fdata-sections", "-ffunction-sections", "-fvisibility=hidden", "-fno-builtin",
    ]
    cmd.extend(extra)
    cmd.extend([
        "-Wl,--gc-sections", "-Wl,-e,entry",
        "-I" + str(ROOT / "os_code/core/rShell/ext_programs"),
        "-o", str(elf), str(src),
    ])
    subprocess.run(cmd, check=True)
    strip = sibling_tool(gcc, "strip")
    if strip:
        subprocess.run([
            strip, "--strip-unneeded",
            "--remove-section=.comment",
            "--remove-section=.dynamic",
            "--remove-section=.xt.lit",
            "--remove-section=.xt.prop",
            "--remove-section=.xtensa.info",
            str(elf),
        ], check=False)


def main(argv):
    if len(argv) < 3:
        raise SystemExit(
            "usage: orp_build.py file.c Name [CAP,CAP] [assets.bin]\n"
            "       orp_build.py file.cpp Name [CAP,CAP] [assets.bin]")
    src = Path(argv[1])
    name = argv[2]
    caps = argv[3] if len(argv) > 3 else "NEEDS_WINDOW"
    assets = argv[4] if len(argv) > 4 else ""
    if not src.is_file():
        raise SystemExit("no source " + str(src))
    gcc = find_gcc()
    if not gcc:
        raise SystemExit(
            "xtensa-esp32s3-elf-gcc was not found. Install ESP-IDF, "
            "or set XTENSA_GCC to the compiler.")
    work = Path(tempfile.mkdtemp(prefix="orp-"))
    try:
        elf = work / "app.elf"
        compile_one(gcc, src, elf)
        os.chdir(ROOT)
        orp_pack.write_orp(elf, assets, name, caps)
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main(sys.argv)
