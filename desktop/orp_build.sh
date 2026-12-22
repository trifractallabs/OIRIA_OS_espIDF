#!/bin/sh
# One C file to a .orp. The compiler is the ESP-IDF Xtensa gcc.
#   . ./export.sh
#   desktop/orp_build.sh apps/hello/hello.c hello NEEDS_WINDOW
# Writes <name>.orp in the repo root. Caps are AppCapability names.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
src=${1:?c file}
name=${2:?package name}
caps=${3:-NEEDS_WINDOW}
assets=${4:-}

if [ ! -f "$src" ]; then
    echo "no source $src" >&2
    exit 1
fi

cc=${XTENSA_GCC:-}
if [ -z "$cc" ]; then
    if command -v xtensa-esp32s3-elf-gcc >/dev/null 2>&1; then
        cc=xtensa-esp32s3-elf-gcc
    fi
fi
if [ -z "$cc" ]; then
    echo "xtensa-esp32s3-elf-gcc is not on PATH. Run the ESP-IDF export script." >&2
    exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"$cc" -mlongcalls -fPIC -shared -nostdlib -nostartfiles \
    -fdata-sections -ffunction-sections -fvisibility=hidden -fno-builtin \
    -Wl,--gc-sections -Wl,-e,entry \
    -I"$root/os_code/core/rShell/ext_programs" \
    -o "$work/app.elf" "$src"
strip=${cc%gcc}strip
if command -v "$strip" >/dev/null 2>&1; then
    "$strip" --strip-unneeded \
        --remove-section=.comment \
        --remove-section=.dynamic \
        --remove-section=.xt.lit \
        --remove-section=.xt.prop \
        --remove-section=.xtensa.info \
        "$work/app.elf"
fi
(
    cd "$root"
    python3 desktop/orp_pack.py "$work/app.elf" "$assets" "$name" "$caps"
)
echo "wrote $root/$name.orp"
