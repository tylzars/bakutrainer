#!/usr/bin/env python3
"""Adds a `$d` mapping symbol where a data object starts inside a code section of a delinked object.

`dsd delink` writes mapping symbols only for code. objdiff reads a code section without a `$d` as instructions, so
data kept in .text (a table after a function, a build block) is decoded as code and scores about 40% against the
compiled object, which does carry `$d` there. A `$d` is added at each data object that follows code or starts the
section; objects that follow another data object stay inside the same run. (dsd's `-M` adds `$d` for every literal
pool too, which makes the compiled functions score lower.)

A section dsd names .autobss_<n> / .autodata_<n> (a unit's .bss / .data placed in an autoload) is renamed to
.bss / .data, the name the compiled object gives it.

With `--edits lcf_edits.txt` (the delinked objects only): a name that an `alias <name> <base> <offset>` or an
`inner <base> <size>` edit places inside <base>, and that sits inside <base> in the same delinked object (the address
point of a vtable inside its _ZTV row), gets size 0. The compiled object has no symbol of that name, so objdiff
would score that row 0% and the unit's data below 100% whenever the byte diff also falls short (weak copies of main's
vtables in the compiled .data); at size 0 objdiff skips the row and <base> still compares every byte.

Run on the delinked objects after `dsd delink` and on each compiled object. Arguments may also come from a shell-quoted response file (`@path`).
"""
import re
import os
import shlex
import shutil
import struct
import subprocess
import sys
from collections import namedtuple
from pathlib import Path

from objfile import ELFFile

SHF_EXECINSTR = 4
Sym = namedtuple("Sym", "index name value size shndx")
OBJCOPY = shutil.which("arm-none-eabi-objcopy") or shutil.which("llvm-objcopy") or "objcopy"



def add_marks(path, marks):
    """Inserts a local `$d` at each (section index, offset). objcopy finds a section by name, which is not enough for
    an object with several sections of one name."""
    d = bytearray(path.read_bytes())
    shoff, = struct.unpack_from("<I", d, 32)
    entsize, count = struct.unpack_from("<HH", d, 46)
    secs = [list(struct.unpack_from("<10I", d, shoff + i * entsize)) for i in range(count)]
    tab = next(i for i, s in enumerate(secs) if s[1] == 2)
    strtab = secs[tab][6]
    strs = bytearray(d[secs[strtab][4]:secs[strtab][4] + secs[strtab][5]])
    name = len(strs)
    strs += b"$d\0"
    syms = bytes(d[secs[tab][4]:secs[tab][4] + secs[tab][5]])
    first = secs[tab][7]  # index of the first global
    new = b"".join(struct.pack("<IIIBBH", name, off, 0, 0, 0, sec) for sec, off in marks)
    for s in secs:
        if s[1] in (4, 9) and s[6] == tab:
            for r in range(s[4], s[4] + s[5], s[9]):
                info, = struct.unpack_from("<I", d, r + 4)
                if info >> 8 >= first:
                    struct.pack_into("<I", d, r + 4, info + (len(marks) << 8))
    for i, data in ((tab, syms[:first * 16] + new + syms[first * 16:]), (strtab, bytes(strs))):
        d += b"\0" * (-len(d) % 4)
        secs[i][4], secs[i][5] = len(d), len(data)
        d += data
    secs[tab][7] = first + len(marks)
    for i, s in enumerate(secs):
        struct.pack_into("<10I", d, shoff + i * entsize, *s)
    path.write_bytes(d)


def gap_objects(paths):
    """`dsd json delinks` and `dsd objdiff` count gaps without the migrated sections (.autobss_N), so they can list
    gap objects that `dsd delink` does not write. Write those as empty objects (no sections, no symbols): the link
    script does not name them and objdiff counts 0 bytes for them."""
    have = next((Path(p) for p in paths if Path(p).exists() and not Path(p).name.startswith("_dsd_gap@")), None)
    for path in map(Path, paths):
        if path.name.startswith("_dsd_gap@") and not path.exists() and have is not None:
            secs = [s.name for s in ELFFile(have.open("rb")).iter_sections() if s.name and s.name != ".shstrtab"]
            subprocess.run([OBJCOPY, "--strip-all"] + [a for n in secs for a in ("-R", n)] + [str(have), str(path)],
                           check=True)
        elif path.name.startswith("_dsd_gap@") and path.exists() and have is not None \
                and path.stat().st_mtime < have.stat().st_mtime:
            # an empty gap object dsd did not write this run: its bytes stay, its time follows the run, else ninja
            # sees the delink step as never finished after any config change (a stale report in verify --rom)
            os.utime(path)


def mark(path):
    with open(path, "rb") as f:
        elf = ELFFile(f)
    symtab = elf.get_section_by_name(".symtab")
    if symtab is None:
        return
    syms = {}  # section index -> [(offset, name, symbol type)]
    for s in symtab.iter_symbols():
        idx = s["st_shndx"]   # a name for a symbol of no section
        if isinstance(idx, int) and elf.get_section(idx)["sh_flags"] & SHF_EXECINSTR:
            syms.setdefault(idx, []).append((s["st_value"], s.name, s["st_info"]["type"]))
    adds = []
    for sec, lst in syms.items():
        lst.sort(key=lambda s: (s[0], s[1] != "$d"))
        have = {off for off, name, _ in lst if name == "$d"}
        prev_data = False
        for off, name, typ in lst:
            if name == "$d":
                prev_data = True
                continue
            if name.startswith("$"):
                prev_data = False
                continue
            if typ == "STT_OBJECT":
                if not prev_data and off not in have:
                    adds.append((sec, off))
                prev_data = True
            elif typ == "STT_FUNC":
                prev_data = False
    names = [s.name for s in elf.iter_sections()]
    # a unit's .bss / .data placed in an autoload: dsd delinks it as .autobss_<n> / .autodata_<n>; the compiled
    # object holds it in .bss / .data, and lcf_force_active.py links that line as .bss / .data
    main_sec = {".main" + n: "." + n for n in ("init", "ctor", "rodata", "data", "bss")}   # the same for one placed in main
    ren = [(n, ".bss" if n.startswith(".autobss_") else ".data") for n in names
           if re.fullmatch(r"\.auto(bss|data)_\d+", n)] + [(n, main_sec[n]) for n in names if n in main_sec]
    if ren:
        subprocess.run([OBJCOPY] + [a for n, to in ren for a in ("--rename-section", f"{n}={to}")] + [str(path)],
                       check=True)
    if adds and all(names.count(names[sec]) == 1 for sec, _ in adds):
        cmd = [OBJCOPY]
        cmd += [a for sec, off in adds for a in ("--add-symbol", f"$d={names[sec]}:{off},local")]
        cmd += [str(path)]
        subprocess.run(cmd, check=True)
    elif adds:
        add_marks(path, adds)


def read_inner(edits):
    """(name, base, offset or None) of each alias / inner edit: the names the link defines inside another symbol.
    An inner edit gives (None, base, size): every name inside base's size bytes."""
    out = []
    for line in edits.read_text().splitlines():
        words = line.split("#", 1)[0].split()
        if len(words) == 4 and words[0] == "alias" and int(words[3], 0):
            out.append((words[1], words[2], int(words[3], 0)))
        elif len(words) == 3 and words[0] == "inner":
            out.append((None, words[1].split(":", 1)[-1], int(words[2], 0)))   # MODULE:NAME names the module for the lcf only
    return out


def zero_inner(path, inner):
    """Size 0 for each symbol an alias / inner edit names inside its base, where both sit in this object."""
    with open(path, "rb") as f:
        elf = ELFFile(f)
    d, symtab = bytearray(elf.bytes), elf.get_section_by_name(".symtab")
    if symtab is None:
        return
    syms = [Sym(i, s.name, s["st_value"], s["st_size"], s["st_shndx"]) for i, s in enumerate(symtab.iter_symbols())
            if isinstance(s["st_shndx"], int) and s.name]
    by_name = {s.name: s for s in syms}
    hits = []
    for name, base, off in inner:
        b = by_name.get(base)
        if b is None:
            continue
        if name is None:  # inner edit: every name strictly inside base's size bytes and inside base's symbol
            hits += [s for s in syms if s.shndx == b.shndx and b.value < s.value < b.value + off
                     and s.value + s.size <= b.value + b.size]
        elif (s := by_name.get(name)) and s.shndx == b.shndx and s.value == b.value + off \
                and s.value + s.size <= b.value + b.size:
            hits.append(s)
    for s in hits:
        if s.size:
            struct.pack_into("<I", d, symtab["sh_offset"] + s.index * symtab["sh_entsize"] + 8, 0)
    if any(s.size for s in hits):
        path.write_bytes(d)


if __name__ == "__main__":
    paths, inner, args = [], [], iter(sys.argv[1:])
    for arg in args:
        if arg == "--edits":
            inner = read_inner(Path(next(args)))
            continue
        paths.extend(shlex.split(Path(arg[1:]).read_text()) if arg.startswith("@") else [arg])
    gap_objects(paths)
    for path in map(Path, paths):
        mark(path)
        if inner and path.exists():
            zero_inner(path, inner)
