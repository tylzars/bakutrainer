#!/usr/bin/env python3
"""Checks that calls and pointers in the compiled objects go where the original's go.

Function matching masks relocated words, so a function can "match" while calling the wrong function (e.g. `_fdiv`
where the original calls `_fmul`; both are a plain `bl`). For every compiled function whose address is known from
symbols.txt, this decodes each branch the original makes at the same offset and compares it with the address of
the symbol the object calls (when that symbol's address is known; an ARM branch to a linker's ARM-to-Thumb stub counts as one
to the function behind the stub, through_stub). Pointer words in the function's literal pool
(a tail call through a register, a function pointer, a global's address) are checked the same way: the original's
word at that offset must be the referenced symbol's address (plus the addend). String literals and other file-local
data have no address before linking; check_strings.py and data_ranges.py cover them. Run after `ninja` and
`sync_symbols.py`.

Only fully matching functions are checked (from build/<ver>/report.json; run `ninja report` first).

Usage: check_calls.py [object.o ...]   (default: every object under build/<ver>/src and build/<ver>/libs)
       check_calls.py --objdir DIR object.o ...   objects compiled outside the build (DIR/<source path>.o):
       a function counts as matching when its code equals the original's with relocated words masked (no report.json
       needed)
"""
import functools
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from probe_compilers import module_bytes, thumb_branch_target  # noqa: E402
from project import VERSION, module_paths, modules  # noqa: E402  (tools/project.py)
from objfile import ELFFile   # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OBJROOT = ROOT / f"build/{VERSION}"   # where objects sit by their source path (--objdir moves it)
LINE = re.compile(r"^(\S+) kind:(\S+).* addr:(0x[0-9a-f]+)")
RANGE = re.compile(r"\s+(\.\w+)\s+start:(0x[0-9a-f]+)\s+end:(0x[0-9a-f]+)")


def load_symbols() -> dict[str, dict[str, int]]:
    """{module: {name: address}} for every module (main, TCMs, autoloads, overlays)."""
    tables = {}
    for module in modules():
        path = module_paths(module)[0] / "symbols.txt"
        table = {}
        for line in path.read_text().splitlines() if path.is_file() else ():
            if m := LINE.match(line):
                table.setdefault(m.group(1), int(m.group(3), 16))
        tables[module] = table
    for name, addr in linker_names().items():
        tables["main"].setdefault(name, addr)
    return tables


@functools.cache
def repeated(module: str) -> dict[str, list[tuple[int, bool]]]:
    """{name: [(address, has the `local` mark)]} of the names with several rows in the module's symbols.txt: a static of a header
    that two files include has one copy, and one row, per file."""
    path = module_paths(module)[0] / "symbols.txt"
    rows = {}
    for line in path.read_text().splitlines() if path.is_file() else ():
        if m := LINE.match(line):
            rows.setdefault(m.group(1), []).append((int(m.group(3), 16), "local" in line.split()[2:]))
    return {n: r for n, r in rows.items() if len(r) > 1}


def own_names(tables, module: str, unit: str, elf) -> dict[str, int | None]:
    """The module's {name: address} as this unit's object means it. Of a name with several rows, one the object defines is the row
    inside the unit's own ranges of that section, and one it only refers to is the row without the `local` mark. None (not compared): data
    the object defines in a section the unit has no range for, so nothing says which copy is its own."""
    table = dict(tables[module])
    ranges = units().get(unit, (None, None, []))[2]
    several = {**{n: r for n, r in repeated("main").items() if n not in table}, **repeated(module)}
    for s in elf.get_section_by_name(".symtab").iter_symbols() if several else ():
        if s.name not in several:
            continue
        rows = several[s.name]
        if isinstance(s["st_shndx"], int):
            sec = elf.get_section(s["st_shndx"]).name
            held = [(lo, hi) for n, lo, hi in ranges if n in (sec, ".main" + sec[1:])]
            fits = {a for a, _ in rows if any(lo <= a < hi for lo, hi in held)}
            if not held and s["st_info"]["type"] == "STT_OBJECT":
                table[s.name] = None
        else:
            fits = {a for a, own in rows if not own}
        if len(fits) == 1:
            table[s.name] = fits.pop()
    return table


def linker_names() -> dict[str, int]:
    """Names the linker script defines at a section's edge, by the section lines of the main delinks.txt: source names
    the exception table and the static initializer table by them, so a pointer to one is checked like any other."""
    path = module_paths("main")[0] / "delinks.txt"
    out = {}
    for line in path.read_text().splitlines() if path.is_file() else ():
        if line and not line[0].isspace():
            break   # the first unit: the section lines are over
        if m := re.match(r"\s+(\.\w+)\s+start:(0x[0-9a-f]+)\s+end:(0x[0-9a-f]+)", line):
            if m.group(1) == ".exceptix" and m.group(2) != m.group(3):
                out["__exception_table_start__"] = int(m.group(2), 16)
                out["__exception_table_end__"] = int(m.group(3), 16)
            elif m.group(1) == ".ctor":
                out["__sinit__"] = int(m.group(2), 16)
    return out


@functools.cache
def units() -> dict[str, tuple[str, tuple[int, int] | None, list[tuple[str, int, int]]]]:
    """{unit path without extension: (module, its .text range or None, [(section, start, end)] of all its ranges)} of every delinks.txt; the first module that lists it."""
    out = {}
    for module in modules():
        path = module_paths(module)[0] / "delinks.txt"
        cur = None
        for line in path.read_text().splitlines() if path.is_file() else ():
            if line and not line[0].isspace() and line.rstrip().endswith((".cpp:", ".c:")):
                cur = line.rstrip()[:-1].rsplit(".", 1)[0]
                if cur in out:
                    cur = None
                else:
                    out[cur] = module, None, []
            elif cur and (m := RANGE.match(line)):
                _, text, ranges = out[cur]
                ranges.append((m.group(1), int(m.group(2), 16), int(m.group(3), 16)))
                if text is None and m.group(1) == ".text":
                    out[cur] = module, ranges[-1][1:], ranges
    return out


def module_of(obj: Path) -> str | None:
    return units().get(obj.relative_to(OBJROOT).with_suffix("").as_posix(), (None,))[0]


def matched_functions() -> set[str]:
    """Functions objdiff reports as fully matching (only these have code at the same offsets)."""
    report = ROOT / f"build/{VERSION}/report.json"
    if not report.exists():
        return set()
    names = set()
    for unit in json.loads(report.read_text())["units"]:
        for fn in unit.get("functions", []):
            if fn.get("fuzzy_match_percent", 0) >= 100:
                names.add(fn["name"])
    return names


ARM_TO_THUMB = bytes.fromhex("00c09fe51cff2fe1")   # ldr ip, [pc]; bx ip


def through_stub(blob: bytes, base: int, target: int) -> int:
    """Where an ARM branch to target ends up: an ARM b or bl cannot reach a Thumb function, so the linker sends it to a
    12-byte stub (`ldr ip, [pc]; bx ip; .word f + 1`). Returns f for such a stub, else target. The word must carry the Thumb
    bit: with an even one it is a tail call written in C, a function of its own."""
    i = target - base
    if target & 3 or not 0 <= i <= len(blob) - 12 or blob[i:i + 8] != ARM_TO_THUMB:
        return target
    word = struct.unpack_from("<I", blob, i + 8)[0]
    return word & ~1 if word & 1 else target


def check_pointer(obj, r, funcs, syms, code, local, tables, base, blob) -> int:
    """1 if the original's pool word at this relocation isn't the address of the symbol the object points to."""
    fn = next((s for s in funcs if s["st_value"] <= r["r_offset"] < s["st_value"] + s["st_size"]), None)
    target = syms[r["r_info_sym"]]
    if fn is None or not target.name or target["st_info"]["type"] == "STT_SECTION" or target.name[0] in "@$":
        return 0  # file-local data: no address before linking
    want = local.get(target.name, tables["main"].get(target.name))
    if want is None:
        return 0
    off = r["r_offset"]
    site = local[fn.name] + off - fn["st_value"]
    if not base <= site <= base + len(blob) - 4:
        return 0
    # mwcc writes RELA (the addend is in the entry); a REL object keeps it in the word itself
    addend = r["r_addend"] if r.is_RELA() else struct.unpack_from("<I", code, off)[0]
    actual = struct.unpack_from("<I", blob, site - base)[0]
    if (actual | 1) == ((want + addend) | 1):  # a Thumb function pointer carries the Thumb bit
        return 0
    names = [n for t in tables.values() for n, a in t.items() if a == actual & ~1]
    print(f"{obj.relative_to(OBJROOT if not obj.is_relative_to(ROOT) else ROOT)}: {fn.name}+{off - fn['st_value']:#x} points to {target.name} "
          f"({want + addend:#010x}); the original points to {actual:#010x} {names[:1]}")
    return 1


def main():
    if any(a in ("-h", "--help") for a in sys.argv[1:]):
        print(__doc__)
        sys.exit(0)
    global OBJROOT
    args = sys.argv[1:]
    bytes_match = "--objdir" in args
    if bytes_match:
        i = args.index("--objdir"); OBJROOT = Path(args[i + 1]).resolve(); del args[i:i + 2]
    tables = load_symbols()
    matched = matched_functions() if not bytes_match else None
    objs = [Path(p).resolve() for p in args] or sorted([*(ROOT / f"build/{VERSION}/src").rglob("*.o"), *(ROOT / f"build/{VERSION}/libs").rglob("*.o")])
    problems = 0
    for obj in objs:
        unit = obj.relative_to(OBJROOT).with_suffix("").as_posix()
        module, rng, _ = units().get(unit, (None, None, None))
        if module is None:
            continue
        base, blob = module_bytes(module)
        with open(obj, "rb") as fh:
            elf = ELFFile(fh)
            local = own_names(tables, module, unit, elf)
            syms = list(elf.get_section_by_name(".symtab").iter_symbols())
            if bytes_match:   # the functions whose code is the original's, relocated words masked
                matched = set()
                rels = {}
                for sec in elf.iter_sections():
                    if sec.name.startswith(".rel"):
                        rels.setdefault(sec["sh_info"], []).extend(r["r_offset"] for r in sec.iter_relocations())
                for s_ in syms:
                    if s_["st_info"]["type"] != "STT_FUNC" or not isinstance(s_["st_shndx"], int) or not s_["st_size"] \
                            or s_.name not in local:
                        continue
                    v, n, a = s_["st_value"] & ~1, s_["st_size"], local[s_.name] & ~1
                    if not base <= a <= base + len(blob) - n:
                        continue
                    code, rom = bytearray(elf.get_section(s_["st_shndx"]).data()[v:v + n]), bytearray(blob[a - base:a - base + n])
                    for o in rels.get(s_["st_shndx"], ()):
                        if v <= o < v + n:
                            code[o - v:o - v + 4] = rom[o - v:o - v + 4] = bytes(len(code[o - v:o - v + 4]))
                    if code == rom:
                        matched.add(s_.name)
            for sec in elf.iter_sections():
                if not sec.name.startswith(".rel"):
                    continue
                # a function this object emits but another unit owns (a C++ virtual destructor copy, an inline
                # out-of-line copy) is checked in its own unit: only functions inside this unit's range count
                funcs = [s for s in syms if s["st_info"]["type"] == "STT_FUNC" and s["st_shndx"] == sec["sh_info"]
                         and s["st_size"] and s.name in local and s.name in matched
                         and (rng is None or rng[0] <= local[s.name] < rng[1])]
                code = elf.get_section(sec["sh_info"]).data()
                for r in sec.iter_relocations():
                    if r["r_info_type"] == 2:  # R_ARM_ABS32: a pointer word in a literal pool
                        problems += check_pointer(obj, r, funcs, syms, code, local, tables, base, blob)
                        continue
                    if r["r_info_type"] not in (1, 10, 28, 29):  # ARM branches, Thumb bl/blx (10)
                        continue
                    fn = next((s for s in funcs if s["st_value"] <= r["r_offset"] < s["st_value"] + s["st_size"]), None)
                    if fn is None:
                        continue
                    target = syms[r["r_info_sym"]].name
                    want = local.get(target, tables["main"].get(target))
                    if want is None:   # a TCM, autoload or other module's function: when one address has that name
                        found = {t[target] for t in tables.values() if target in t}
                        want = found.pop() if len(found) == 1 else None
                    if want is None:
                        continue
                    site = local[fn.name] + r["r_offset"] - fn["st_value"]
                    if not base <= site < base + len(blob):
                        continue
                    stub = None
                    if r["r_info_type"] == 10:
                        hi, lo = struct.unpack_from("<HH", blob, site - base)
                        if hi & 0xF800 != 0xF000 or lo & 0xE800 != 0xE800:  # not a bl/blx pair in the original
                            continue
                        actual = thumb_branch_target(blob, site - base, site)
                    else:
                        word = struct.unpack_from("<I", blob, site - base)[0]
                        if word & 0x0E000000 != 0x0A000000:  # not a branch in the original
                            continue
                        disp = word & 0xFFFFFF
                        if disp & 0x800000:
                            disp -= 1 << 24
                        actual = site + 8 + disp * 4
                        if word >> 28 == 0xF:  # BLX: bit 24 adds a halfword
                            actual += (word >> 24 & 1) * 2
                        elif (actual | 1) != (want | 1):
                            to = through_stub(blob, base, actual)
                            stub, actual = (actual, to) if to != actual else (None, actual)
                    if (actual | 1) != (want | 1):  # ignore the Thumb bit
                        names = [n for t in tables.values() for n, a in t.items() if a == actual]
                        print(f"{obj.relative_to(OBJROOT if not obj.is_relative_to(ROOT) else ROOT)}: {fn.name}+{r['r_offset'] - fn['st_value']:#x} calls {target} "
                              f"({want:#010x}); the original calls {actual:#010x} {names[:1]}"
                              + (f" through the linker's stub at {stub:#010x}" if stub else ""))
                        problems += 1
    print(f"{problems} call(s) or pointer(s) differ")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
