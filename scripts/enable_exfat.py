#!/usr/bin/env python3
"""Turn on FatFs exFAT in the ESP-IDF tree.

ESP-IDF 5.5 hardcodes `#define FF_FS_EXFAT 0` in
components/fatfs/src/ffconf.h. There is no Kconfig switch, and a -D on
the command line does not override that line. This script changes that
one 0 to 1. It does not touch FF_LBA64.

The same header does `#define FF_USE_LABEL CONFIG_FATFS_USE_LABEL`.
A bool that is n is absent from sdkconfig.h. `#if` treats that as 0.
The exFAT branch of dir_read uses it in a C if, which does not.
That line becomes 0 or 1.

Microsoft's exFAT license applies to a binary built with the flag on.
Run from the project CMake so a configure does the edit once.
"""
import os
import re
import sys

_EXFAT = re.compile(
    r"^(?P<pre>\s*#\s*define\s+FF_FS_EXFAT\s+)(?P<val>[01])(?P<rest>\s*(?:/\*.*)?)$",
    re.M,
)
_LABEL = re.compile(
    r"^[ \t]*#[ \t]*define[ \t]+FF_USE_LABEL[ \t]+CONFIG_FATFS_USE_LABEL[ \t]*$",
    re.M,
)
_LABEL_SAFE = (
    "#ifdef CONFIG_FATFS_USE_LABEL\n"
    "#define FF_USE_LABEL\t1\n"
    "#else\n"
    "#define FF_USE_LABEL\t0\n"
    "#endif"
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
    new = text
    notes = []

    m = _EXFAT.search(new)
    if not m:
        print("enable_exfat: FF_FS_EXFAT define not found in %s" % path, file=sys.stderr)
    elif m.group("val") == "0":
        new = new[: m.start("val")] + "1" + new[m.end("val") :]
        notes.append("FF_FS_EXFAT 1")
    else:
        notes.append("FF_FS_EXFAT already 1")

    if _LABEL.search(new):
        new = _LABEL.sub(_LABEL_SAFE, new, count=1)
        notes.append("FF_USE_LABEL is 0 when CONFIG_FATFS_USE_LABEL is unset")
    elif "#define FF_USE_LABEL" not in new:
        print("enable_exfat: FF_USE_LABEL define not found in %s" % path, file=sys.stderr)

    if new == text:
        print("enable_exfat: " + "; ".join(notes))
        return 0
    with open(path, "w", encoding="utf-8") as f:
        f.write(new)
    print("enable_exfat: %s (%s)" % (path, "; ".join(notes)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
