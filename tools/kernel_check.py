#!/usr/bin/env python3
"""Checks the linked kernel plugin (kernel/kernel.ld, kernel/start.S) before it is turned into a
flat blob:

  - every absolute 64-bit relocation (R_PPC64_ADDR64) is inside [__reloc_start, __reloc_end),
    the range start.S rewrites at load time; one outside would keep its link-time address
  - no other absolute relocation types (start.S's own table of link-time addresses is read, not
    relocated, so ADDR64 there is fine)
  - the TOC start.S loads (its table's 4th entry) is the one in every function descriptor, which
    is what the compiled code addresses data from
  - _start is the first byte of the blob

Usage: kernel_check.py <readelf> <elf>   (the ELF linked with -Wl,-q so relocations are kept)"""

import re
import struct
import subprocess
import sys

RK_BASE = 0x5233504100000000
# Relocations that are fine anywhere: relative branches, TOC-relative accesses.
OK = re.compile(r"R_PPC64_(REL24|REL14|REL32|REL64|TOC16\w*|TOC|NONE)$")


def run(readelf, *args):
    return subprocess.run([readelf, *args], check=True, capture_output=True, text=True).stdout


def elf_sections(path):
    """{name: bytes} of a big-endian ELF64"""
    with open(path, "rb") as file:
        data = file.read()
    shoff, = struct.unpack(">Q", data[0x28:0x30])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", data[0x3A:0x40])
    headers = [struct.unpack(">IIQQQQIIQQ", data[shoff + i * shentsize:shoff + (i + 1) * shentsize])
               for i in range(shnum)]
    names = headers[shstrndx]
    strtab = data[names[4]:names[4] + names[5]]
    out = {}
    for h in headers:
        name = strtab[h[0]:strtab.index(b"\0", h[0])].decode()
        out[name] = data[h[4]:h[4] + h[5]]
    return out


def main():
    readelf, elf = sys.argv[1], sys.argv[2]
    syms = {}
    for line in run(readelf, "-sW", elf).splitlines():
        f = line.split()
        if len(f) >= 8 and re.fullmatch(r"[0-9a-f]{16}", f[1]):
            syms.setdefault(f[7], int(f[1], 16))

    lo, hi = syms["__reloc_start"], syms["__reloc_end"]
    errors = []

    if syms.get("_start") != RK_BASE:
        errors.append(f"_start at {syms.get('_start', 0):#x}, not at the blob's start {RK_BASE:#x}")
    sections = elf_sections(elf)
    start = sections[".start"]
    opd = sections[".opd"]
    toc = struct.unpack(">Q", start[0x2C:0x34])[0]  # the table after "bl": 0b, start, end, toc
    descs = {struct.unpack(">Q", opd[i + 8:i + 16])[0] for i in range(0, len(opd) - 15, 24)}
    if descs != {toc}:
        errors.append(f"start.S loads TOC {toc:#x}, function descriptors use "
                      + ", ".join(f"{d:#x}" for d in sorted(descs)))

    section = ""
    n64 = 0
    for line in run(readelf, "-rW", elf).splitlines():
        m = re.match(r"Relocation section '([^']+)'", line)
        if m:
            section = m.group(1)
            continue
        f = line.split()
        if len(f) < 3 or not re.fullmatch(r"[0-9a-f]{16}", f[0]):
            continue
        off, rtype = int(f[0], 16), f[2]
        if section.startswith((".rela.debug", ".rela.eh_frame", ".rela.comment")):
            continue
        if rtype == "R_PPC64_ADDR64":
            if section.endswith(".start"):
                continue
            n64 += 1
            if not lo <= off < hi:
                errors.append(f"{section}: ADDR64 at {off:#x} outside the relocated range")
        elif not OK.match(rtype):
            errors.append(f"{section}: unexpected {rtype} at {off:#x}")

    if errors:
        print("kernel_check: " + "\n  ".join(errors), file=sys.stderr)
        sys.exit(1)
    print(f"kernel_check: ok ({n64} pointer(s) relocated at load, "
          f"blob {syms.get('__reloc_end', 0) - RK_BASE:#x} bytes)")


if __name__ == "__main__":
    main()
