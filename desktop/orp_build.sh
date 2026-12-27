#!/bin/sh
# Linux shortcut. Windows uses the same Python file directly:
#   python desktop/orp_build.py apps/hello/hello.c hello NEEDS_WINDOW
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"
exec python3 desktop/orp_build.py "$@"
