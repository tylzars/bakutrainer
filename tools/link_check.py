#!/usr/bin/env python3
"""Checks which decompiled units are ready to be linked (marked `complete` in delinks.txt).

For each unit it compares the compiled object with the original layout:
  - function order: the linker keeps the order functions have in the object (mwcc 2.0 emits them in source order,
    1.2 in reverse: tools/project.py emits_reversed), so the definitions must give the original addresses
    (forward-declare callees defined later; tools/reorder_functions.py does it);
  - other sections: a compiled `.data`/`.rodata`/`.bss`/`.ctor`/`.init` with contents needs a matching range in
    the unit's delinks entry, or linking would duplicate the original copy still in the gap.

  link_check.py [--all] [unit-substring ...]

  - calls through an lcf alias (`alias NAME BASE 0`) to code of the other mode: the alias is a bare address in the
    linker command file, so the link writes BL where the ROM has BLX: MODE, with each `alias -> base`.

Prints one line per unit: READY, ORDER (with the out-of-order functions), DATA (sections without a range) or MODE.
Run `ninja report` first so the objects exist.
"""
import argparse
import fcntl
import json
import os
import re
import struct
import sys
from pathlib import Path

from project import VERSION  # noqa: E402  (tools/project.py)
from objfile import ELFFile, RelocationSection

ROOT = Path(__file__).resolve().parent.parent
CFG = ROOT / f"config/{VERSION}/arm9"
BUILD = ROOT / f"build/{VERSION}"
SYM = re.compile(r"^(\S+) kind:(\S+) addr:(0x[0-9a-f]+)")
RANGE = re.compile(r"^\s+(\.\w+)\s+start:(0x[0-9a-f]+)\s+end:(0x[0-9a-f]+)")


def delinks_files():
    yield "main", CFG / "delinks.txt"
    for m in ["itcm", "dtcm"] + sorted(p.parent.name for p in CFG.glob("autoload_*/delinks.txt")):
        if (CFG / m / "delinks.txt").exists():
            yield m, CFG / m / "delinks.txt"
    for d in sorted((CFG / "overlays").iterdir()) if (CFG / "overlays").is_dir() else ():
        yield d.name, d / "delinks.txt"


def parse_units(path: Path):
    units = []
    cur = None
    for line in path.read_text().splitlines():
        if line and not line[0].isspace() and line.rstrip().endswith(":") and not line.startswith("//"):
            cur = {"file": line.rstrip()[:-1], "ranges": {}, "complete": False}
            units.append(cur)
        elif cur is not None and line.strip() == "complete":
            cur["complete"] = True
        elif cur is not None and (m := RANGE.match(line)):
            cur["ranges"][m.group(1)] = (int(m.group(2), 16), int(m.group(3), 16))
    return units


PART = re.compile(r"\.(?:main(init|ctor|rodata|data|bss)|auto(bss|data)_(\d+))$")


def part(name: str) -> tuple[str, str] | None:
    """(module, plain section name) of a range that lies in another module than its unit's code: `.maindata` in main, `.autobss_3` in
    autoload_3, `.itcm` (functions of a unit of main) in itcm. `.dtcm` keeps its name in dtcm: the object's section has it too, and the
    range can lie in the module's .data or its .bss. None for a range of the unit's own module."""
    if name == ".itcm":
        return "itcm", ".text"
    if name == ".dtcm":
        return "dtcm", ".dtcm"
    m = PART.match(name)
    return m and (("main", "." + m[1]) if m[1] else (f"autoload_{m[3]}", "." + m[2]))


def units_in(module: str, path: Path):
    """The units with ranges in the module, those ranges only: its own, and for main and an autoload also what units of other modules
    have there (`.maindata`, `.autobss_3`, ..; part()), under the plain section name."""
    out = [{**u, "ranges": {k: r for k, r in u["ranges"].items() if not part(k)}} for u in parse_units(path)]
    for m, p in delinks_files() if module in ("main", "itcm", "dtcm") or module.startswith("autoload_") else ():
        for u in parse_units(p) if m != module else ():
            if there := {x[1]: r for k, r in u["ranges"].items() if (x := part(k)) and x[0] == module}:
                out.append({**u, "ranges": there})
    return out


def load_symbols(module: str) -> dict[str, int]:
    path = CFG / "symbols.txt" if module == "main" else (
        CFG / module / "symbols.txt" if module in ("itcm", "dtcm") or module.startswith("autoload_") else CFG / "overlays" / module / "symbols.txt")
    out = {}
    for line in path.read_text().splitlines():
        if m := SYM.match(line):
            out.setdefault(m.group(1), int(m.group(3), 16))
    return out


_MODES: dict = {}
_ALIASES: dict = {}


def modes() -> dict[str, str]:
    """{name: 'arm' or 'thumb'} of every function and label row, every module."""
    if not _MODES:
        for p in [CFG / "symbols.txt"] + sorted(CFG.glob("*/symbols.txt")) + sorted(CFG.glob("overlays/*/symbols.txt")):
            if not p.exists():
                continue
            for m in re.finditer(r"^(\S+) kind:(?:function|label)\((arm|thumb)", p.read_text(), re.M):
                _MODES.setdefault(m.group(1), m.group(2))
    return _MODES


def aliases() -> dict[str, str]:
    """{name: base} of the `alias NAME BASE 0` lines of lcf_edits.txt: names the linker command file defines."""
    if not _ALIASES:
        p = CFG / "lcf_edits.txt"
        for line in p.read_text().splitlines() if p.exists() else ():
            w = line.split()
            if len(w) == 4 and w[0] == "alias" and int(w[3], 0) == 0:
                _ALIASES[w[1]] = w[2]
    return _ALIASES


# call relocations and the mode of the code they sit in
CALLER_MODE = {10: "thumb", 1: "arm", 28: "arm", 29: "arm"}   # R_ARM_THM_CALL; R_ARM_PC24, R_ARM_CALL, R_ARM_JUMP24


def mode_calls(elf) -> list[str]:
    """Calls of the object through an lcf alias whose target is in the other mode. The alias is a bare address in the
    linker command file: the linker cannot tell the target's mode and writes BL where the ROM has BLX (or the other
    way round). Each one costs a ROM build to find; the unit links once the caller names the target itself or the
    target's object defines the name."""
    al, out = aliases(), []
    if not al:
        return out
    md = modes()
    symtab = elf.get_section_by_name(".symtab")
    for sec in elf.iter_sections():
        if not isinstance(sec, RelocationSection) or not elf.get_section(sec["sh_info"]).name.startswith(".text"):
            continue
        for r in sec.iter_relocations():
            caller = CALLER_MODE.get(r["r_info_type"])
            name = symtab.get_symbol(r["r_info_sym"]).name
            if caller is None or name not in al:
                continue
            base, seen = al[name], {name}
            while base in al and base not in seen:   # an alias of an alias
                seen.add(base); base = al[base]
            if md.get(base) and md[base] != caller and f"{name} -> {base}" not in out:
                out.append(f"{name} -> {base}")
    return out


def write_whole(path: Path, text: str):
    tmp = path.with_name(path.name + f".{os.getpid()}.tmp")
    tmp.write_text(text)
    os.replace(tmp, path)


def weak_names(obj: Path):
    """The weak functions and class data (vtables, type records, their names, statics inside a function) an object defines: what several units can hold."""
    d = obj.read_bytes()
    shoff, shentsize, shnum = struct.unpack_from("<I", d, 32)[0], *struct.unpack_from("<HH", d, 46)
    secs = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    out = []
    for _, kind, _, _, off, size, link, *_ in secs:
        if kind != 2:   # SHT_SYMTAB
            continue
        text = secs[link][4]
        for at in range(off, off + size, 16):
            name, _, _, info, _, shndx = struct.unpack_from("<IIIBBH", d, at)
            if info >> 4 not in (0, 1) and shndx and (info & 15 == 2 or info & 15 == 1 and d[text + name:text + name + 4].startswith((b"_ZTV", b"_ZTI", b"_ZTS", b"_ZZ"))):
                out.append(d[text + name:d.index(b"\0", text + name)].decode())
    return out


def weak_owners():
    """{weak function or class data: the first unit in link order that defines it, whose copy the link keeps}. Kept in build/, read again for the objects that changed."""
    kept = BUILD / "weak_names.json"
    with open(BUILD / ".weak_names.lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        try:
            old = json.loads(kept.read_text())
        except (OSError, ValueError):
            old = {}
        new, owner = {}, {}
        for _, path in delinks_files():
            units = [u for u in parse_units(path) if ".text" in u["ranges"]]
            for u in sorted(units, key=lambda u: u["ranges"][".text"][0]):
                obj = BUILD / Path(u["file"]).with_suffix(".o")
                if not obj.exists():
                    continue
                stamp = obj.stat().st_mtime_ns
                e = old.get(u["file"])
                new[u["file"]] = e = e if e and e[0] == stamp else [stamp, weak_names(obj)]
                for n in e[1]:
                    owner.setdefault(n, u["file"])
        if new != old:
            write_whole(kept, json.dumps(new))
    return owner


def check(module: str, unit: dict, syms: dict[str, int]):
    obj = BUILD / Path(unit["file"]).with_suffix(".o")
    if not obj.exists():
        return "MISSING", [f"{obj} not built"]
    problems = []
    with obj.open("rb") as f:
        elf = ELFFile(f)
        symtab = elf.get_section_by_name(".symtab")
        funcs_by_sec: dict[int, list] = {}
        binds_by_sec: dict[int, set] = {}
        for s in symtab.iter_symbols():
            if isinstance(s["st_shndx"], int) and s["st_info"]["type"] == "STT_OBJECT":
                binds_by_sec.setdefault(s["st_shndx"], set()).add(s["st_info"]["bind"])
            if s["st_info"]["type"] == "STT_FUNC" and isinstance(s["st_shndx"], int) and not s.name.startswith("$"):
                funcs_by_sec.setdefault(s["st_shndx"], []).append(s)
        # sections something in the object that is loaded points to; the linker (-dead) strips a static nothing reads
        all_syms = list(symtab.iter_symbols())
        used = {all_syms[r["r_info_sym"]]["st_shndx"] for sec in elf.iter_sections() if isinstance(sec, RelocationSection)
                and elf.get_section(sec["sh_info"])["sh_flags"] & 2 for r in sec.iter_relocations()}
        order = []
        extra = {}
        for idx, sec in enumerate(elf.iter_sections()):
            if not sec["sh_flags"] & 2 or sec["sh_size"] == 0:  # SHF_ALLOC
                continue
            if sec.name == ".text":
                # One entry per function; C1/C2 (and D1/D2) aliases share an offset, use whichever is known.
                at: dict[int, list[str]] = {}
                for s in funcs_by_sec.get(idx, []):
                    at.setdefault(s["st_value"], []).append(s.name)
                for _, names in sorted(at.items()):
                    order.append(next((n for n in names if n in syms), names[0]))
            elif binds_by_sec.get(idx) and binds_by_sec[idx] <= {"STB_WEAK", 14}:
                continue  # demoted inline statics (singletons, guards): main's original copy wins
            elif binds_by_sec.get(idx) == {"STB_LOCAL"} and idx not in used:
                continue
            else:
                extra[sec.name] = extra.get(sec.name, 0) + sec["sh_size"]
        crossed = mode_calls(elf)
    addrs = [(syms.get(n), n) for n in order]
    unknown = [n for a, n in addrs if a is None]
    # a base-object copy (C2, D2) whose complete-object twin (C1, D1) symbols.txt has: the linker drops it when nothing
    # calls it, and keeps it (the module grows) when a derived class does; the ROM compare of the link decides
    twins = [n for n in unknown if re.search(r"[CD]2(?=E)", n)
             and re.sub(r"([CD])2(?=E)", lambda m: m.group(1) + "1", n, count=1) in syms]
    if twins:
        problems.append("base copies symbols.txt does not name, left to the link (dropped when unused): " + ", ".join(twins[:5]))
        unknown = [n for n in unknown if n not in twins]
        addrs = [(a, n) for a, n in addrs if n not in twins]
    # an inline function another unit before this one defines too: the link keeps that one
    first = weak_owners()
    copies = [n for a, n in addrs if first.get(n, unit["file"]) != unit["file"]]
    if copies:
        problems.append("copies of an earlier unit's inline functions, which the link drops: " + ", ".join(copies[:5]))
        unknown = [n for n in unknown if n not in copies]
        addrs = [(a, n) for a, n in addrs if n not in copies]
    # any other weak function symbols.txt has no row for: the linker drops it when nothing calls it; the ROM compare decides
    weak = [n for n in unknown if n in first]
    if weak:
        problems.append("weak functions symbols.txt does not name, left to the link (dropped when unused): " + ", ".join(weak[:5]))
        unknown = [n for n in unknown if n not in weak]
        addrs = [(a, n) for a, n in addrs if n not in weak]
    if unknown:
        problems.append("unknown symbols: " + ", ".join(unknown[:5]))
    lo, hi = unit["ranges"].get(".text", (0, 0))
    foreign = [n for a, n in addrs if a is not None and not lo <= a < hi]
    if foreign:
        problems.append("defined outside the unit's .text (inline copies?): " + ", ".join(foreign[:5]))
    known = [(a, n) for a, n in addrs if a is not None and lo <= a < hi]
    bad = [n for (a0, _), (a1, n) in zip(known, known[1:]) if a1 < a0]
    kind = None
    if bad:
        kind = "ORDER"
        problems.append("out of order: " + ", ".join(bad[:8]) + (" ..." if len(bad) > 8 else ""))
    ranged = {k if k == ".itcm" else (part(k) or (module, k))[1] for k in unit["ranges"]}   # the object has .itcm under that name
    missing = {k: v for k, v in extra.items() if k not in ranged}
    if missing:
        kind = kind or "DATA"
        problems.append("no range for " + ", ".join(f"{k} ({v:#x} bytes)" for k, v in sorted(missing.items())))
    if crossed:
        kind = kind or "MODE"
        problems.append("calls through an lcf alias to code of the other mode (the link writes BL for BLX): "
                        + ", ".join(crossed[:6]) + (f" (+{len(crossed) - 6})" if len(crossed) > 6 else ""))
    if (unknown or foreign) and kind is None:
        kind = "UNKNOWN" if unknown else "FOREIGN"
    return kind or "READY", problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("filter", nargs="*")
    ap.add_argument("--all", action="store_true", help="include units already marked complete")
    args = ap.parse_args()
    counts = {}
    for module, path in delinks_files():
        syms = None
        for unit in parse_units(path):
            if not unit["file"].startswith(("src/", "libs/")) or (unit["complete"] and not args.all):
                continue
            if args.filter and not any(f in unit["file"] for f in args.filter):
                continue
            syms = syms or load_symbols(module)
            kind, problems = check(module, unit, syms)
            counts[kind] = counts.get(kind, 0) + 1
            print(f"{kind:8} {unit['file']}" + "".join(f"\n         {p}" for p in problems))
    print(", ".join(f"{k}: {v}" for k, v in sorted(counts.items())), file=sys.stderr)


if __name__ == "__main__":
    main()
