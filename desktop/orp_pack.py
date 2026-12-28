#!/usr/bin/env python3
"""Pack a Xtensa ELF and an assets blob into a .orp.
Header is fixed. No compression. See ORP.md.

An undefined ELF symbol that is not in oiria_syms.inc, and is not
oiria_attach, is refused. libc and libgcc belong in the ELF, not as imports.

Caps are AppCapability names, comma-separated:
  python3 desktop/orp_pack.py app.elf assets.bin Name NEEDS_WINDOW,TAKES_INPUT
Omitted caps stay 0. Every host call that checks a capability then returns -1.
"""
import re, struct, sys, pathlib

PERMS = 128
RESERVED = 64
ROOT = pathlib.Path(__file__).resolve().parents[1]
CAP_HEADER = ROOT / "os_code/core/rShell/rshell_appFramework.hpp"
SYM_LIST = ROOT / "os_code/core/rShell/ext_programs/oiria_syms.inc"

ELF_CLASS_32 = 1
ELF_DATA_LSB = 1
SHT_SYMTAB = 2
SHT_DYNSYM = 11
SHN_UNDEF = 0
STB_GLOBAL = 1
STB_WEAK = 2
EM_XTENSA = 94


def pack(elf: bytes, assets: bytes, name: str, ver: str, dev: str, caps: int, hw: int) -> bytes:
    perms = struct.pack("<II", caps, hw)
    perms += name.encode()[:31].ljust(32, b"\0")
    perms += ver.encode()[:15].ljust(16, b"\0")
    perms += dev.encode()[:31].ljust(32, b"\0")
    perms = perms.ljust(PERMS, b"\0")
    head_len = 4 + 2 + 2 + PERMS + RESERVED + 28
    elf_off = head_len
    assets_off = elf_off + len(elf)
    hdr = b"ORP1"
    hdr += struct.pack("<HH", 1, 0)
    hdr += perms
    hdr += b"\0" * RESERVED
    hdr += struct.pack("<IIIIIII", elf_off, len(elf), assets_off, len(assets), 0, 0, 0)
    return hdr + elf + assets


def capability_bits(text: str) -> dict:
    start = text.find("enum class AppCapability")
    end = text.find("};", start)
    body = text[start:end]
    bits = {"NONE": 0}
    for name, shift in re.findall(r"(\w+)\s*=\s*1\s*<<\s*(\d+)", body):
        bits[name] = 1 << int(shift)
    return bits


def parse_caps(arg: str, bits: dict) -> int:
    value = 0
    if not arg:
        return 0
    for name in arg.split(","):
        name = name.strip()
        if not name:
            continue
        if name not in bits:
            raise SystemExit("unknown capability " + name)
        value |= bits[name]
    return value


def host_symbols(text: str) -> set:
    names = set(re.findall(r"OIRIA_SYM\((\w+)\)", text))
    names.add("oiria_attach")
    return names


def _u16(b, off):
    return b[off] | (b[off + 1] << 8)


def _u32(b, off):
    return b[off] | (b[off + 1] << 8) | (b[off + 2] << 16) | (b[off + 3] << 24)


def _in_range(n, off, length):
    return off <= n and length <= n - off


def undefined_imports(elf: bytes):
    """Names of undefined global and weak symbols.
    Returns (names, error). error is a string, or None.
    """
    n = len(elf)
    if n < 52 or elf[:4] != b"\x7fELF":
        return [], "not an ELF"
    if elf[4] != ELF_CLASS_32 or elf[5] != ELF_DATA_LSB:
        return [], "not ELF32 little-endian"
    shoff = _u32(elf, 32)
    shentsize = _u16(elf, 46)
    shnum = _u16(elf, 48)
    if shentsize < 40 or shoff == 0:
        return [], "no section headers"
    if shnum == 0:
        if not _in_range(n, shoff, shentsize):
            return [], "truncated section header"
        shnum = _u32(elf, shoff + 20)
        if shnum == 0 or shnum > 512:
            return [], "bad section count"
    if shoff + shentsize * shnum > n:
        return [], "section headers past the end"
    names = []
    saw = False
    for i in range(shnum):
        sh = shoff + i * shentsize
        typ = _u32(elf, sh + 4)
        if typ != SHT_SYMTAB and typ != SHT_DYNSYM:
            continue
        saw = True
        off = _u32(elf, sh + 16)
        size = _u32(elf, sh + 20)
        link = _u32(elf, sh + 24)
        entsize = _u32(elf, sh + 36) or 16
        if entsize < 16 or link >= shnum or not _in_range(n, off, size):
            return [], "bad symbol table"
        strsh = shoff + link * shentsize
        stroff = _u32(elf, strsh + 16)
        strsz = _u32(elf, strsh + 20)
        if not _in_range(n, stroff, strsz):
            return [], "bad string table"
        count = size // entsize
        for s in range(count):
            sym = off + s * entsize
            name_off = _u32(elf, sym)
            bind = elf[sym + 12] >> 4
            shndx = _u16(elf, sym + 14)
            if shndx != SHN_UNDEF or name_off == 0:
                continue
            if bind != STB_GLOBAL and bind != STB_WEAK:
                continue
            if name_off >= strsz:
                return [], "symbol name past the string table"
            chunk = elf[stroff + name_off:stroff + strsz]
            cut = chunk.find(b"\0")
            if cut < 0:
                return [], "symbol name is not terminated"
            names.append(chunk[:cut].decode("ascii", "replace"))
    if not saw:
        return [], "elf has no symbol table"
    return names, None


def is_xtensa(elf: bytes) -> bool:
    return len(elf) >= 20 and _u16(elf, 18) == EM_XTENSA


def cpp_runtime_why(name: str) -> str:
    if name.startswith("__cxa_") or name.startswith("__gxx_"):
        return "C++ runtime is not on the watch"
    if name in ("__dso_handle",):
        return "global destructors must use .fini_array, not __cxa_atexit"
    if name.startswith("_Znw") or name.startswith("_Zna"):
        return "new is not in the subset"
    if name.startswith("_Zdl") or name.startswith("_Zda"):
        return "delete is not in the subset"
    if name.startswith("_ZT"):
        return "RTTI is not in the subset"
    return ""


def refuse_unknown(elf: bytes, allowed: set) -> None:
    names, err = undefined_imports(elf)
    if err:
        raise SystemExit(err)
    bad = [nm for nm in names if nm not in allowed]
    if not bad:
        return
    lines = []
    for nm in bad:
        why = cpp_runtime_why(nm)
        if why:
            lines.append(nm + " (" + why + ")")
        else:
            lines.append(nm)
    raise SystemExit("import not in host list: " + ", ".join(lines))


def write_orp(elf_path, assets_path, name, cap_arg):
    elf = pathlib.Path(elf_path).read_bytes()
    assets = b""
    if assets_path:
        assets = pathlib.Path(assets_path).read_bytes()
    bits = capability_bits(CAP_HEADER.read_text())
    allowed = host_symbols(SYM_LIST.read_text())
    caps = parse_caps(cap_arg, bits)
    if not is_xtensa(elf):
        raise SystemExit("not a Xtensa ELF")
    refuse_unknown(elf, allowed)
    out = pack(elf, assets, name, "0.1", "sera5m", caps, 0)
    dest = pathlib.Path(name + ".orp")
    dest.write_bytes(out)
    print("wrote", dest, len(out), "caps=0x%x" % caps)
    return dest


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("usage: orp_pack.py app.elf [assets.bin] [Name] [CAP,CAP]")
    elf = sys.argv[1]
    assets = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] else ""
    name = sys.argv[3] if len(sys.argv) > 3 else "app"
    cap_arg = sys.argv[4] if len(sys.argv) > 4 else ""
    write_orp(elf, assets, name, cap_arg)
