#!/usr/bin/env python3
"""Turn on FatFs exFAT in the ESP-IDF tree.

ESP-IDF 5.5 hardcodes `#define FF_FS_EXFAT 0` in
components/fatfs/src/ffconf.h. There is no Kconfig switch, and a -D on
the command line does not override that line. This script changes that
one 0 to 1. It does not touch FF_LBA64.

Microsoft's exFAT license applies to a binary built with the flag on.
Run from the project CMake so a configure does the edit once.
"""
import os
import re
import sys

_LINE = re.compile(
    r"^(?P<pre>\s*#\s*define\s+FF_FS_EXFAT\s+)(?P<val>[01])(?P<rest>\s*(?:/\*.*)?)$",
    re.M,
)


def main():
    idf = os.environ.get("IDF_PATH")
    if not idf:
        print("enable_exfat: IDF_PATH unset; left ffconf.h alone", file=sys.stderr)
        return 0
    path = os.path.join(idf, "components", "fatfs", "src", "ffconf.h")
    if not os.path.isfile(path):
        print("enable_exfat: %s missing; left it alone" % path, file=sys.stderr)
        return 0
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    m = _LINE.search(text)
    if not m:
        print("enable_exfat: FF_FS_EXFAT define not found in %s" % path, file=sys.stderr)
        return 0
    if m.group("val") == "1":
        print("enable_exfat: FF_FS_EXFAT already 1")
        return 0
    new = text[: m.start("val")] + "1" + text[m.end("val") :]
    with open(path, "w", encoding="utf-8") as f:
        f.write(new)
    print("enable_exfat: set FF_FS_EXFAT 1 in %s" % path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
