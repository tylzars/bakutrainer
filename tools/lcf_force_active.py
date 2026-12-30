#!/usr/bin/env python3
"""Prepends a FORCE_ACTIVE block to the dsd-generated LCF.

In a game with overlays it keeps each overlay's entry function (looked up by address in the overlay's symbols.txt):
main reaches every overlay through one shared load address, which dsd links against the first overlay only, so
-dead would strip the others. This game has no overlays.

It keeps the symbols (data or functions) listed in <config-dir>/force_active.txt (one per line, `#` comments): objects the
original link kept although nothing references them, which -dead would otherwise strip from a unit linked from
source.

It also applies <config-dir>/lcf_edits.txt (one edit per line, `#` comments), for what dsd's per-unit ranges can't say:
  place <stub>.o <function> <unit>.o   the stub unit's line becomes OBJECT(<function>, <unit>.o): one function of a
                                       unit placed apart from the rest of it
  place <stub>.o .text <unit>.o        the stub unit's line becomes <unit>.o(.text): all the code of a unit whose
                                       data sits elsewhere in link order (its delinks entry has no .text range)
  org <unit>.o <address>               sets the location counter to <address> before the unit's .text line: zero
                                       fill the link lays down before a unit placed at a fixed address
  drop_unused <section>                the generated script keeps every <section> piece (KEEP_SECTION: .init, .ctor, .exceptix); with this
                                       a piece stays only with what uses it. For .exceptix: a file with exceptions on has an entry for each
                                       function, and each entry kept holds a function the ROM may lack
  reserve <unit>.o <section> <symbol> <size>
                                       after the unit's <section> line, defines <symbol> at the next multiple of 4
                                       and advances it by <size>: zero space the linker script itself lays down
                                       (several reserves after one unit follow each other in file order)
  alias <symbol> <base> <offset>       defines <symbol> = <base> + <offset>, for names other units use for a point
                                       inside an object of a linked unit (a field of a singleton instance)
  inner <symbol> <size>                aliases every symbols.txt name inside <symbol>'s <size> bytes to <symbol> +
                                       offset (names of fields of a big global that other units still use)

(mwldarm's -force_active flag would be simpler but segfaults under wibo.)
"""
import argparse
import re
from pathlib import Path
from project import LCF_SYMBOLS  # noqa: E402  (tools/project.py)

parser = argparse.ArgumentParser()
parser.add_argument("lcf_in", type=Path)
parser.add_argument("lcf_out", type=Path)
parser.add_argument("--config-dir", type=Path, required=True, help="config/<ver>/arm9")
args = parser.parse_args()

TEXT_START = re.compile(r"^\s*\.text\s+start:(0x[0-9a-fA-F]+)")
SYMBOL = re.compile(r"^(\S+)\s+kind:function\S*\s+addr:(0x[0-9a-fA-F]+)")

entries: list[str] = []
ov_root = args.config_dir / "overlays"
for ov_dir in sorted(ov_root.iterdir()) if ov_root.is_dir() else ():  # a game may have no overlays
    base = None
    for line in (ov_dir / "delinks.txt").read_text().splitlines():
        if m := TEXT_START.match(line):
            base = int(m.group(1), 16)
            break
    if base is None:   # a data-only overlay has no code to keep alive
        continue
    for line in (ov_dir / "symbols.txt").read_text().splitlines():
        if (m := SYMBOL.match(line)) and int(m.group(2), 16) == base:
            entries.append(m.group(1))
            break
    else:
        raise SystemExit(f"{ov_dir}: no function symbol at overlay base {base:#010x}")

# BuildInfo: nothing in the code references it (dsd reads it for the ROM header), so the linker would strip the object
# it sits in when a unit ends right before it and it opens an object of its own
if re.search(r"^BuildInfo kind:", (args.config_dir / "symbols.txt").read_text(), re.M):
    entries.append("BuildInfo")

# Every delinked object stays: a unit that is not complete, and every gap between units, is cut from the ROM as one
# section; code reached only through a table or a pointer is referenced by no symbol, so -dead would strip the
# whole object and shift everything after it. Its first function symbol in FORCE_ACTIVE keeps the section.
FUNC = re.compile(r"^(\S+)\s+kind:function\S*\s+addr:(0x[0-9a-fA-F]+)")
UNIT_RE = re.compile(r"^(\S+\.(?:c|cpp|s)):\n((?:[ \t]+[^\n]*\n?)*)", re.M)
SEC_RE = re.compile(r"\.text\s+start:(0x[0-9a-fA-F]+)\s+end:(0x[0-9a-fA-F]+)")
edits_file = args.config_dir / "lcf_edits.txt"
orgs = {int(w[2], 0) for l in (edits_file.read_text().splitlines() if edits_file.is_file() else ()) if (w := l.split()) and w[0] == "org"}
mod_dirs = [args.config_dir] + sorted(p for p in args.config_dir.iterdir() if p.is_dir() and p.name != "overlays") + \
    (sorted(p for p in ov_root.iterdir() if p.is_dir()) if ov_root.is_dir() else [])
for d in mod_dirs:
    dl, sy = d / "delinks.txt", d / "symbols.txt"
    if not dl.is_file() or not sy.is_file():
        continue
    text = dl.read_text()
    whole = SEC_RE.search(text.split("\n\n", 1)[0])   # the module's own .text range (the header block)
    funcs = sorted((int(m.group(2), 16), m.group(1)) for l in sy.read_text().splitlines() if (m := FUNC.match(l)))
    units = []
    for m in UNIT_RE.finditer(text):
        t = SEC_RE.search(m.group(2))
        if t:
            units.append((int(t.group(1), 16), int(t.group(2), 16), "complete" in m.group(2)))
    units.sort()
    keep = [(a_, b_) for a_, b_, done in units if not done]
    if whole:
        cur = int(whole.group(1), 16)
        for a_, b_, _ in units:
            if a_ > cur:
                keep.append((cur, a_))   # a gap object
            cur = max(cur, b_)
        if cur < int(whole.group(2), 16):
            keep.append((cur, int(whole.group(2), 16)))
    anysym = sorted((int(m.group(2), 16), m.group(1)) for l in sy.read_text().splitlines()
                    if (m := re.match(r"^(\S+)\s+kind:\S+\s+addr:(0x[0-9a-fA-F]+)", l)) and not m.group(1).startswith("."))
    for a_, b_ in keep:
        # its first function, else its first symbol of any kind: FORCE_ACTIVE needs a name inside the object
        first = next((n for addr, n in funcs if a_ <= addr < b_), None) or next((n for addr, n in anysym if a_ <= addr < b_), None)
        if first and first not in entries:
            entries.append(first)
        elif not first and b_ in orgs:
            continue   # an `org` edit lays down these zeros itself
        elif not first:
            raise SystemExit(f"{d.name}: the delinked range {a_:#010x}-{b_:#010x} holds no symbol, so nothing keeps it in "
                             f"the link: add one at {a_:#010x} to symbols.txt (data_{a_:08x} kind:data(any))")

extra = args.config_dir / "force_active.txt"
if extra.exists():
    for line in extra.read_text().splitlines():
        name = line.split("#", 1)[0].strip()
        if name:
            entries.append(name)

lcf = args.lcf_in.read_text()
# A unit with a section in another module (`.autobss_<n>`, `.autodata_<n>`: an autoload; `.maininit`, `.mainctor`, `.mainrodata`, `.maindata`,
# `.mainbss`: main) is linked there under that name; the object has the section under its own
lcf = re.sub(r"(\.o)\(\.(?:auto(bss|data)_\d+|main(init|ctor|rodata|data|bss))\)", lambda m: f"{m[1]}(.{m[2] or m[3]})", lcf)
# The runtime walks the main static initializer table from __sinit__, the start of the ARM9 .ctor section (dsd names
# its words .p__sinit_<addr>, which no object defines: code that reads the table names __sinit__)
lcf = lcf.replace("        ARM9_CTOR_START = .;\n", "        ARM9_CTOR_START = .;\n        __sinit__ = .;\n", 1)
# Linker-defined constants the linker script has to provide (values read from the original's literal pools):
# overlay ids under their SDK names, and the IRQ/system stack sizes.
sdk = [f"    SDK_OVERLAY_OV{n:03d}_ID = {n};" for n in range(lcf.count("_ID = "))]
sdk += [f"    {name} = {value};" for name, value in LCF_SYMBOLS.items()]
# Aliases of main symbols go at the end of the ARM9 block, where their bases have addresses. mwldarm files a symbol
# that the script defines outside every block under the last section (the last overlay), which tells `dsd check symbols` it
# belongs to overlay 8; inside the block it is filed under ARM9 like its base. Absolute aliases stay outside.
aliases = []  # (block name or None for outside, line)
main_syms = {}
for ln in (args.config_dir / "symbols.txt").read_text().splitlines():
    if m := re.match(r"(\S+) kind:\S+ addr:(0x[0-9a-fA-F]+)", ln):
        main_syms.setdefault(m.group(1), int(m.group(2), 16))
# An alias of an overlay symbol goes in that overlay's block (filed under the overlay like its base); outside every
# block mwldarm would file it under the last overlay. {name: (block, {data name: address})}
ov_syms = {}
# {module folder name: (block, {name: address})}, for an edit that names its base as MODULE:NAME (a local @N / name$N is
# in several modules, and a plain name is looked up in the first one that has it)
mod_syms = {"main": ("ARM9", main_syms)}
# Autoload modules (config dir autoload_N, itcm, dtcm; link block AUTOLOAD_N, ITCM, DTCM) are looked up the same way.
autoloads = sorted(d for d in args.config_dir.iterdir() if d.is_dir() and re.fullmatch(r"autoload_\d+|itcm|dtcm", d.name))
for d in (sorted(ov_root.iterdir()) if ov_root.is_dir() else []) + autoloads:
    sy = d / "symbols.txt"
    if not sy.exists():
        continue
    names = {}
    for ln in sy.read_text().splitlines():
        if m := re.match(r"(\S+) kind:\S+ addr:(0x[0-9a-fA-F]+)", ln):
            names.setdefault(m.group(1), int(m.group(2), 16))
    mod_syms[d.name] = (d.name.upper(), names)
    for n_ in names:
        ov_syms.setdefault(n_, (d.name.upper(), names))


def block_of(base):
    if base in main_syms:
        return "ARM9", main_syms
    if base in ov_syms:
        return ov_syms[base]
    return None, {}
edits = args.config_dir / "lcf_edits.txt"
reserved = {}  # (unit, section) -> the last lines a reserve edit inserted after that unit's line
if edits.exists():
    for line in edits.read_text().splitlines():
        words = line.split("#", 1)[0].split()
        if not words:
            continue
        if words[0] == "place":
            stub, func, unit = words[1:]
            old = f"        {stub}(.text)\n"
            if old not in lcf:
                raise SystemExit(f"lcf_edits: no line for {stub} in the LCF")
            new = f"        {unit}(.text)\n" if func == ".text" else f"        OBJECT({func}, {unit})\n"
            lcf = lcf.replace(old, new, 1)
        elif words[0] == "org":
            unit, address = words[1:]
            old = f"        {unit}(.text)\n"
            if old not in lcf:
                raise SystemExit(f"lcf_edits: no line for {unit} in the LCF")
            lcf = lcf.replace(old, f"        . = {address};\n{old}", 1)
        elif words[0] == "drop_unused":
            block = re.search(r"KEEP_SECTION\s*\{([^}]*)\}", lcf)
            kept = [s.strip() for s in block[1].split(",")] if block else []
            if words[1] not in kept:
                raise SystemExit(f"lcf_edits: KEEP_SECTION of the LCF has no {words[1]}")
            kept.remove(words[1])
            new = "KEEP_SECTION {\n" + ",\n".join(f"    {s}" for s in kept) + "\n}" if kept else ""
            lcf = lcf[:block.start()] + new + lcf[block.end():]
        elif words[0] == "reserve":
            unit, section, name, size = words[1:]
            anchor = reserved.get((unit, section), f"        {unit}({section})\n")
            if anchor not in lcf:
                raise SystemExit(f"lcf_edits: no {section} line for {unit} in the LCF")
            line = f"        . = ALIGN(4);\n        {name} = .;\n        . = . + {size};\n"
            lcf = lcf.replace(anchor, anchor + line, 1)
            reserved[(unit, section)] = line
        elif words[0] == "alias":
            name, base, offset = words[1:]
            aliases.append((block_of(base)[0], f"    {name} = {base} + {offset};"))
        elif words[0] == "inner":
            base, size = words[1], int(words[2], 0)
            if ":" in base:
                mod, base = base.split(":", 1)
                blk, addrs = mod_syms[mod]
            else:
                blk, addrs = block_of(base)
            start = addrs[base]
            for name, addr in sorted(addrs.items(), key=lambda kv: kv[1]):
                if start < addr < start + size:
                    # a compiler-local object (@N, name$N) is no linker symbol: its inner names get the plain address
                    value = f"{addr:#x}" if base.startswith("@") or "$" in base else f"{base} + {addr - start:#x}"
                    aliases.append((blk, f"        {name} = {value};"))
        else:
            raise SystemExit(f"lcf_edits: unknown edit {words[0]!r}")
lcf = lcf.replace("SECTIONS {\n", "SECTIONS {\n" + "\n".join(sdk) + "\n", 1)
outside = [line for blk, line in aliases if blk is None]
for blk in dict.fromkeys(b for b, _ in aliases if b):
    inside = [line.strip() for b, line in aliases if b == blk]
    end = lcf.index(f"    }} > {blk}\n")
    lcf = lcf[:end] + "".join(f"        {line}\n" for line in inside) + lcf[end:]
if outside:
    end = lcf.rstrip().rfind("}")
    lcf = lcf[:end] + "\n".join(outside) + "\n" + lcf[end:]
# mwldarm rejects an empty block (a game without overlays and force_active entries has none).
force = f"FORCE_ACTIVE {{ {', '.join(entries)} }}\n\n" if entries else ""
args.lcf_out.write_text(f"{force}{lcf}")
