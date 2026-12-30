#!/usr/bin/env python3
"""Finds where a decompiled unit's data sections live in the original module, to fill in its delinks.txt entry.

Every relocation in an exactly matching function points where the original's literal pool word points, so a
relocation against one of the unit's own data sections gives that section's original address:
    base = original word - symbol offset - addend.
Data sections found this way are scanned too (vtables, tables of string pointers), which places the sections
they point to. The result lists each compiled data section with its original address, checks that sections of
one kind are laid out in object order without overlaps, and prints the delinks lines.

Several units can emit one class's vtable and type records (weak symbols): the link keeps the copy of the first unit in
link order, so a unit's later copies are left out of its ranges (weak_owners).

  data_ranges.py src/Main/Some/Unit.c [--write]

A unit whose code is in ITCM, DTCM or an autoload can have data in main: a section placed there gets a `.mainrodata`, `.maindata` or
`.mainbss` range in the unit's own entry (dsd links it in main). Likewise a .bss or .data that lies in an autoload N of a unit of main or
another autoload: `.autobss_<N>`, `.autodata_<N>`.

--write replaces the unit's data ranges in delinks.txt (only when every section was placed consistently).
"""
import argparse
import fcntl
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from link_check import BUILD, CFG, delinks_files, load_symbols, parse_units, part, weak_owners, write_whole  # noqa: E402
from check_calls import repeated  # noqa: E402
from probe_compilers import module_bytes  # noqa: E402
from project import placeholder  # noqa: E402  (tools/project.py)
from objfile import ELFFile, RelocationSection   # noqa: E402


ROOT = Path(__file__).resolve().parent.parent
MAIN = (".maininit", ".mainrodata", ".mainctor", ".maindata", ".mainbss")   # ranges in main of a unit of another module
R_ARM_ABS32 = 2


def find_unit(src: str):
    for module, path in delinks_files():
        for unit in parse_units(path):
            if unit["file"] == src:
                return module, path, unit
    raise SystemExit(f"{src} not in any delinks.txt")


def matched_functions(src: str) -> set[str]:
    """Functions at 100% in the report, plus those whose bytes equal the original's with relocated words masked
    (objdiff counts a differently named relocation target, e.g. an `@N` static, as a mismatch)."""
    path = BUILD / "report.json"   # none in a fresh worktree: the bytes say it below
    report = json.loads(path.read_text()) if path.exists() else {"units": []}
    name = str(Path(src).with_suffix(""))
    good = set()
    for unit in report["units"]:
        if unit["name"] == name:
            good = {f["name"] for f in unit.get("functions", []) if f.get("fuzzy_match_percent", 0) == 100}
    try:
        module, _, _ = find_unit(src)
        syms = load_symbols(module)
        mbase, blob = module_bytes(module)
        with (BUILD / Path(src).with_suffix(".o")).open("rb") as fh:
            elf = ELFFile(fh)
            secs = list(elf.iter_sections())
            masked = {}
            for sec in secs:
                if isinstance(sec, RelocationSection):
                    masked.setdefault(sec["sh_info"], set()).update(
                        o & ~3 for r in sec.iter_relocations() for o in (r["r_offset"], r["r_offset"] + 3))   # a Thumb call can lie across two words
            for s in elf.get_section_by_name(".symtab").iter_symbols():
                if s["st_info"]["type"] != "STT_FUNC" or s.name in good or s.name not in syms or not s["st_size"]:
                    continue
                data = secs[s["st_shndx"]].data()[s["st_value"]:s["st_value"] + s["st_size"]]
                start = syms[s.name] - mbase
                orig = blob[start:start + len(data)]
                if len(orig) == len(data) and all(data[i:i + 4] == orig[i:i + 4] for i in range(0, len(data) - 3, 4)
                                                  if (s["st_value"] + i) not in masked.get(s["st_shndx"], ())):
                    good.add(s.name)
    except Exception:
        pass
    return good


def module_sections(delinks_path):
    """{section: (start, end)} of the module: the header of its delinks.txt."""
    bounds = {}
    for line in delinks_path.read_text().splitlines():
        if not line.startswith((" ", "\t")):
            if line.strip() and not line.startswith("//"):
                break
            continue
        if m := re.match(r"\s+(\.\w+)\s+start:(0x[0-9a-f]+)\s+end:(0x[0-9a-f]+)", line):
            bounds[m.group(1)] = (int(m.group(2), 16), int(m.group(3), 16))
    return bounds


def initializer(syms, blob, mbase, data, rels):
    """Address of a unit's static initializer: symbols.txt names it `__sinit_<address>`, the object after its file. The one
    row whose code is the same outside relocations and whose known targets agree. rels: [(offset, address the object
    expects there or None)]."""
    at = {o & ~3 for o, _ in rels}
    hits = []
    for name, addr in syms.items():
        off = addr - mbase
        if not name.startswith("__sinit_") or not 0 <= off <= len(blob) - len(data):
            continue
        orig = blob[off:off + len(data)]
        if all(data[i:i + 4] == orig[i:i + 4] for i in range(0, len(data) - 3, 4) if i not in at) and \
                all(t is None or struct.unpack_from("<I", orig, o)[0] & ~1 == t & ~1 for o, t in rels):
            hits.append((name, addr))
    return hits[0] if len(hits) == 1 else None


def resident(module: str) -> bool:
    """Is it a module other than main that is in memory with main: ITCM, DTCM, an autoload."""
    return module in ("itcm", "dtcm") or module.startswith("autoload_")


def autoloads(module: str) -> list[str]:
    """The autoload modules other than module, whose .bss and .data a unit of main, a TCM or an autoload can own a part of; DTCM too."""
    return [m for m, _ in delinks_files() if (m == "dtcm" or m.startswith("autoload_")) and m != module]


def analyse(src: str):
    module, delinks_path, unit = find_unit(src)
    syms = load_symbols(module)
    images = [module_bytes(module)]
    if resident(module):
        syms = {**load_symbols("main"), **syms}
        images.append(module_bytes("main"))
    if module == "main" or resident(module):
        for m in autoloads(module):
            syms = {**load_symbols(m), **syms}
            images.append(module_bytes(m))
    mbase, blob = images[0]
    good = matched_functions(src)
    obj = BUILD / Path(src).with_suffix(".o")

    with obj.open("rb") as fh:
        elf = ELFFile(fh)
        sections = list(elf.iter_sections())
        symtab = elf.get_section_by_name(".symtab")
        symbols = list(symtab.iter_symbols())
        relocs: dict[int, list] = {}
        for sec in sections:
            if isinstance(sec, RelocationSection):
                relocs.setdefault(sec["sh_info"], []).extend(sec.iter_relocations())
        data_secs, first, others = {}, weak_owners(), []
        elsewhere = set()   # sections of which the link keeps another unit's copy, and with it what only they read
        names_in: dict[int, list[str]] = {}
        binds_in: dict[int, set] = {}
        for s in symbols:
            if isinstance(s["st_shndx"], int) and s["st_info"]["type"] in ("STT_OBJECT", "STT_FUNC", "STT_NOTYPE"):
                if s.name and not s.name.startswith("$"):
                    names_in.setdefault(s["st_shndx"], []).append(s.name)
                if s["st_info"]["type"] == "STT_OBJECT":
                    binds_in.setdefault(s["st_shndx"], set()).add(s["st_info"]["bind"])
        for idx, sec in enumerate(sections):
            if sec["sh_flags"] & 2 and sec["sh_size"] and sec.name not in (".text", ".itcm"):
                weak = binds_in.get(idx) and binds_in[idx] <= {"STB_WEAK", 14}
                # In C++ code, weak singleton guards and instances are the kept copies of another unit (the first file
                # that used them); a weak function-local static of an inline accessor (a table) belongs to this unit.
                singleton = any(n.startswith("_ZGV") or n.endswith("GetEvE8instance") for n in names_in.get(idx, []))
                kept = next((first[n] for n in names_in.get(idx, []) if first.get(n, src) != src), None) if weak else None
                if kept:
                    others.append(f"{names_in[idx][0]}: the link keeps the copy of {kept}")
                    elsewhere.add(idx)
                elif not weak or not singleton:
                    data_secs[idx] = sec
        for s in symbols:
            if s["st_info"]["type"] == "STT_FUNC" and s["st_info"]["bind"] in ("STB_WEAK", 14) and first.get(s.name, src) != src:
                elsewhere.add(s["st_shndx"])
        # Who reads a section, the debug info left out. An object only this file can name and nothing the link keeps reads (a header's
        # constant, the strings of another unit's copy) is not in the ROM, also where symbols.txt has one of its name.
        users: dict[int, set] = {}
        for src_idx, rels in relocs.items():
            for r in rels if sections[src_idx]["sh_flags"] & 2 else ():
                tgt = symbols[r["r_info_sym"]]["st_shndx"]
                if isinstance(tgt, int) and tgt != src_idx:
                    users.setdefault(tgt, set()).add(src_idx)
        gone = set(elsewhere)
        while unread := [i for i, sec in data_secs.items() if sec.name in (".rodata", ".data", ".bss")
                         and binds_in.get(i) == {"STB_LOCAL"} and users.get(i, set()) <= gone]:
            for idx in unread:
                others.append(f"{names_in.get(idx, ['(no name)'])[0]}: nothing the link keeps reads it")
                del data_secs[idx]
                gone.add(idx)
        contents = {idx: (sec.data() if sec["sh_type"] != "SHT_NOBITS" else b"") for idx, sec in data_secs.items()}

        # Function sections -> original address (exact matches only).
        func_addr = {}
        for s in symbols:
            if s["st_shndx"] in elsewhere:
                continue
            if s["st_info"]["type"] == "STT_FUNC" and isinstance(s["st_shndx"], int) and s.name in good \
                    and s.name in syms and s["st_value"] == 0:
                func_addr[s["st_shndx"]] = syms[s.name]
        text_contents = {idx: sections[idx].data() for idx in func_addr}

        base: dict[int, int] = {}
        conflicts = []

        def place(idx, addr, why):
            if idx not in data_secs:
                return
            if idx in base and base[idx] != addr:
                conflicts.append(f"{data_secs[idx].name}#{idx} ({', '.join(names_in.get(idx, [])[:2])}): "
                                 f"{base[idx]:#x} vs {addr:#x} ({why})")
                return
            if idx not in base:
                base[idx] = addr
                queue.append(idx)

        def word(at):
            return next((struct.unpack_from("<I", b, at - lo)[0] for lo, b in images if 0 <= at - lo <= len(b) - 4), None)

        def scan(src_idx, src_addr, data):
            for r in relocs.get(src_idx, []):
                if r["r_info_type"] != R_ARM_ABS32:
                    continue
                sym = symbols[r["r_info_sym"]]
                tgt = sym["st_shndx"]
                if not isinstance(tgt, int) or tgt not in data_secs:
                    continue
                orig = word(src_addr + r["r_offset"])
                if orig is None:
                    continue
                addend = r["r_addend"] if r.is_RELA() else struct.unpack_from("<I", data, r["r_offset"])[0]
                value = sym["st_value"] if sym["st_info"]["type"] != "STT_SECTION" else 0
                if data_secs[tgt].name == ".init":
                    orig &= ~1   # a pointer to Thumb code
                place(tgt, (orig - value - addend) & 0xFFFFFFFF, f"from {src_addr + r['r_offset']:#x}")

        queue: list[int] = []
        for idx, addr in func_addr.items():
            scan(idx, addr, text_contents[idx])
        for idx, sec in data_secs.items():
            if idx in base or sec.name != ".init":
                continue
            rels = [(r["r_offset"], syms[s.name] + (r["r_addend"] if r.is_RELA() else 0)
                     if r["r_info_type"] == R_ARM_ABS32 and (s := symbols[r["r_info_sym"]]).name in syms else None)
                    for r in relocs.get(idx, [])]
            if hit := initializer(syms, blob, mbase, contents[idx], rels):
                place(idx, hit[1], hit[0])
                for ctor, s in data_secs.items():   # the pointer the start code calls it through
                    if s.name == ".ctor" and ".p" + hit[0] in syms:
                        place(ctor, syms[".p" + hit[0]], hit[0])
        # An exception index entry (function, its size, its table) sits where the ROM's index names that function.
        lo, hi = module_sections(delinks_path).get(".exceptix", (0, 0))
        for idx, sec in data_secs.items():
            first = next((symbols[r["r_info_sym"]].name for r in relocs.get(idx, []) if r["r_offset"] == 0), None)
            if sec.name == ".exceptix" and idx not in base and first in syms:
                at = [a for a in range(lo, hi, 12) if (word(a) or 0) & ~1 == syms[first]]
                if len(at) == 1:
                    place(idx, at[0], first)
        while queue:
            idx = queue.pop()
            if data_secs[idx]["sh_type"] != "SHT_NOBITS":
                scan(idx, base[idx], contents[idx])
        # Data sections addressed by a named symbol that symbols.txt already knows.
        # One with several rows (a header's static, a copy per file) says nothing: the bytes agree at every copy.
        several = repeated(module)
        for idx in data_secs:
            if idx not in base:
                for n in names_in.get(idx, []):
                    if n in syms and n not in several:
                        s = next(s for s in symbols if s.name == n and s["st_shndx"] == idx)
                        place(idx, syms[n] - s["st_value"], f"symbols.txt {n}")
                        break
        while queue:
            idx = queue.pop()
            if data_secs[idx]["sh_type"] != "SHT_NOBITS":
                scan(idx, base[idx], contents[idx])

        # The pointer to the start code, whatever its label is called: the one word of the ROM's .ctor that has the address.
        ctors = [i for i, s in data_secs.items() if s.name == ".ctor" and i not in base]
        inits = [i for i, s in data_secs.items() if s.name == ".init" and i in base]
        if len(ctors) == len(inits) == 1:
            lo, hi = module_sections(delinks_path).get(".ctor", (0, 0))
            at = [a for a in range(lo, hi, 4) if (word(a) or 0) & ~1 == base[inits[0]]]
            if len(at) == 1:
                place(ctors[0], at[0], "the start code's address")

    # Sections used only by functions the original doesn't have (e.g. the unused C2 copy of a C++ constructor,
    # which the linker strips along with its strings) are dropped from the unit.
    func_names = {}
    for sym in symbols:
        if sym["st_info"]["type"] == "STT_FUNC" and isinstance(sym["st_shndx"], int) and not sym.name.startswith("$"):
            func_names.setdefault(sym["st_shndx"], []).append(sym.name)
    # What only a dropped section reads goes with it (the type record of a stripped class, then its name), and so does the
    # exception index entry of a function the original doesn't have.
    stripped = {i for i, sec in enumerate(sections) if sec.name == ".text" and func_names.get(i)
                and (i in elsewhere or not any(n in syms for n in func_names[i]))}
    entry_of = {idx: next((symbols[r["r_info_sym"]]["st_shndx"] for r in relocs.get(idx, []) if r["r_offset"] == 0), None)
                for idx, sec in data_secs.items() if sec.name == ".exceptix"}
    while drop := [idx for idx in data_secs if idx not in base
                   and (entry_of[idx] in stripped if idx in entry_of else users.get(idx) and users[idx] <= stripped)]:
        for idx in drop:
            if any(sections[u].name != ".text" for u in users.get(idx, ())) or idx in entry_of:
                others.append(f"{names_in.get(idx, ['(no name)'])[0]}: only what the link strips uses it")
            stripped.add(idx)
            del data_secs[idx]
    reloc_offsets = {idx: [r["r_offset"] for r in relocs.get(idx, [])] for idx in data_secs}
    return module, delinks_path, unit, data_secs, names_in, base, conflicts, contents, images, reloc_offsets, others


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("source")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    (module, delinks_path, unit, data_secs, names_in, base, conflicts, contents, images,
     reloc_offsets, others) = analyse(args.source)
    for o in others if args.verbose else ():
        print(o)

    # The module's own section bounds (the header of its delinks.txt): a compiled .data section placed inside
    # the original's .rodata means the source disagrees about const-ness, and so on.
    bounds = module_sections(delinks_path)
    if resident(module):
        bounds.update({".main" + k[1:]: r for k, r in module_sections(CFG / "delinks.txt").items() if ".main" + k[1:] in MAIN})
    if module == "main" or resident(module):
        bounds.update({f".auto{k[1:]}_{m.split('_')[1]}": r for m in autoloads(module) if m != "dtcm"
                       for k, r in module_sections(CFG / m / "delinks.txt").items() if k in (".bss", ".data")})
        if "dtcm" in autoloads(module):   # one section of the object (`#pragma section DTCM begin`), initialized or not
            spans = [r for r in module_sections(CFG / "dtcm/delinks.txt").values() if r[0] < r[1]]
            if spans:
                bounds[".dtcm"] = (min(r[0] for r in spans), max(r[1] for r in spans))
    named = {}   # section index -> the name of its range: `.maindata` for a .data that lies in main

    def within(name, idx):
        lo, hi = bounds.get(name, (0, 0))
        return lo <= base[idx] and base[idx] + data_secs[idx]["sh_size"] <= hi
    for idx, sec in data_secs.items():
        other = [k for k in bounds if (p := part(k)) and p[1] == sec.name] if idx in base and not within(sec.name, idx) else []
        named[idx] = next((k for k in other if within(k, idx)), sec.name)
        if idx in base and named[idx] in bounds:
            lo, hi = bounds[named[idx]]
            if not (lo <= base[idx] and base[idx] + sec["sh_size"] <= hi):
                conflicts.append(f"{sec.name}#{idx} ({', '.join(names_in.get(idx, [])[:2])}) placed at "
                                 f"{base[idx]:#x}, outside the original {sec.name} {lo:#x}-{hi:#x}")
    ok = not conflicts
    for c in conflicts:
        print("conflict:", c)
    by_kind: dict[str, list] = {}
    for idx, sec in data_secs.items():
        by_kind.setdefault(named[idx], []).append(idx)
    ranges = {}
    for name, idxs in by_kind.items():
        print(f"{name}:")
        prev_end = None
        placed = [i for i in idxs if i in base]
        order_ok = placed == sorted(placed, key=lambda i: base[i])
        for i in idxs:
            sec = data_secs[i]
            b = base.get(i)
            label = ", ".join(names_in.get(i, [])[:3]) or "(anonymous)"
            same = ""
            if b is not None and sec["sh_type"] != "SHT_NOBITS":
                orig = bytearray(next((im[b - lo: b - lo + sec["sh_size"]] for lo, im in images if 0 <= b - lo < len(im)), b""))
                mine = bytearray(contents[i])
                for off in reloc_offsets.get(i, ()):
                    orig[off:off + 4] = mine[off:off + 4] = b"\0\0\0\0"
                same = " bytes-ok" if orig == mine else " BYTES-DIFFER"
                if orig != mine:
                    ok = False
            where = f"{b:#010x}" if b is not None else "??????????"
            gap = ""
            if b is not None and prev_end is not None and b != prev_end:
                gap = f"  (gap {b - prev_end:+#x})"
            if b is not None:
                prev_end = b + sec["sh_size"]
            if args.verbose or b is None or gap or "DIFFER" in same:
                print(f"  {where} size {sec['sh_size']:#6x} align {sec['sh_addralign']:2} {label}{same}{gap}")
        if any(i not in base for i in idxs):
            print(f"  {sum(i not in base for i in idxs)} of {len(idxs)} sections not placed")
            ok = False
            continue
        if not order_ok:
            print("  object order differs from address order")
            ok = False
        lo = min(base[i] for i in idxs)
        hi = max(base[i] + data_secs[i]["sh_size"] for i in idxs)
        # The padding up to the next object's (4-aligned) start belongs to this one: a range ending unaligned
        # would leave a gap object that the linker realigns.
        hi = (hi + 3) & ~3
        total = sum(data_secs[i]["sh_size"] for i in idxs)
        print(f"  range {lo:#010x}-{hi:#010x} ({hi - lo:#x} bytes, sections {total:#x})")
        ranges[name] = (lo, hi)
    for name, (lo, hi) in sorted(ranges.items()):
        print(f"    {name:<11} start:{lo:#010x} end:{hi:#010x}")
    if args.write:
        if not ok:
            raise SystemExit("not writing: unresolved sections or conflicts")
        # Nothing after the unit in its section: the range runs to the section's end (the tail is alignment
        # padding, and a boundary symbol there would name nothing in the linked binary).
        homes = {name: (part(name) or (module,))[0] for name in ranges}
        in_home = {m: load_symbols_any(m) for m in set(homes.values())}
        for name, (lo, hi) in list(ranges.items()):
            sym_addrs = in_home[homes[name]]
            if name in bounds and name != ".init" and not any(hi <= a < bounds[name][1] for a in sym_addrs):
                ranges[name] = (lo, bounds[name][1])
            # A range that already ran on to the section's end over zero fill keeps it: a name the linker script defines there is no object.
            old = unit["ranges"].get(name)
            if old and name in bounds and old[1] == bounds[name][1] and lo <= old[0] and hi < old[1] <= hi + 32:
                tail = next((im[hi - at:old[1] - at] for at, im in images if 0 <= hi - at < len(im)), b"")
                if len(tail) == old[1] - hi and not any(tail):
                    ranges[name] = (lo, old[1])
        # Several of these can run at once (tools/try_link.py): one writer at a time, and each file is replaced
        # whole so a reader never sees half of it.
        with open(BUILD / ".data_ranges.lock", "w") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            write_ranges(delinks_path, args.source, ranges)
            for m in in_home:
                add_boundaries(m, {n: r for n, r in ranges.items() if homes[n] == m}, bounds)


def write_ranges(path: Path, src: str, ranges: dict[str, tuple[int, int]]):
    order = [".text", ".exception", ".exceptix", ".init", ".rodata", ".ctor", ".data", ".bss", ".sbss", *MAIN]
    lines = path.read_text().splitlines()
    out, i = [], 0
    while i < len(lines):
        line = lines[i]
        out.append(line)
        if line.rstrip() == src + ":":
            body = []
            i += 1
            while i < len(lines) and lines[i].startswith((" ", "\t")) and lines[i].strip():
                body.append(lines[i])
                i += 1
            keep = [b for b in body if not re.match(r"\s+\.\w+\s+start:", b)]
            have = {re.match(r"\s+(\.\w+)", b).group(1): b for b in body if re.match(r"\s+\.\w+\s+start:", b)}
            for name, (lo, hi) in ranges.items():
                have[name] = f"    {name:<11} start:{lo:#010x} end:{hi:#010x}"
            out.extend(keep)
            out.extend(have[n] for n in sorted(have, key=lambda n: order.index(n) if n in order else 99))
            # drop the "code only" provisional note above the entry
            j = len(out) - len(keep) - len(have) - 2
            if j >= 0 and out[j].startswith("// provisional: code only"):
                del out[j]
            continue
        i += 1
    write_whole(path, "\n".join(out) + "\n")


def load_symbols_any(module: str) -> set[int]:
    path = CFG / "symbols.txt" if module == "main" else (
        CFG / module / "symbols.txt" if module in ("itcm", "dtcm") or module.startswith("autoload_") else CFG / "overlays" / module / "symbols.txt")
    return {int(m.group(1), 16) for ln in path.read_text().splitlines()
            if "kind:function" not in ln and (m := re.search(r" addr:(0x[0-9a-f]+)", ln))}


def add_boundaries(module: str, ranges: dict[str, tuple[int, int]], bounds: dict | None = None):
    """dsd sizes a data symbol up to the next symbol, so a range must not end inside one: add a symbol at the
    range's end (and start) when the symbols around it would straddle the boundary."""
    path = CFG / "symbols.txt" if module == "main" else (
        CFG / module / "symbols.txt" if module in ("itcm", "dtcm") or module.startswith("autoload_") else CFG / "overlays" / module / "symbols.txt")
    lines = path.read_text().splitlines()
    addr_re = re.compile(r" addr:(0x[0-9a-f]+)")
    data_lines = [(int(m.group(1), 16), i) for i, ln in enumerate(lines)
                  if (m := addr_re.search(ln)) and "kind:function" not in ln and "kind:label" not in ln]
    # A function's row (start code in .init) is a boundary as well: a second name there would name nothing in the linked binary.
    have = {a for a, _ in data_lines} | {int(m.group(1), 16) for ln in lines if "kind:function" in ln and (m := addr_re.search(ln))}
    new = []
    for name, (lo, hi) in ranges.items():
        kind = "bss" if name in (".bss", ".sbss", ".mainbss") or name.startswith(".autobss_") else "data(any)"
        if name == ".dtcm" and (b := module_sections(CFG / "dtcm/delinks.txt").get(".bss")) and b[0] <= lo < b[1]:
            kind = "bss"
        for at in (lo, hi):
            if at in have:
                continue
            if bounds and name in bounds and at == bounds[name][1]:
                continue  # the section ends here: nothing follows to straddle, and the name would be lost
            before = [a for a, _ in data_lines if a < at]
            if before:  # the symbol before would otherwise extend over the boundary
                new.append((at, f"{placeholder('data', at, module)} kind:{kind} addr:{at:#010x}"))
                have.add(at)
    if not new:
        return
    for at, line in new:
        idx = next((i for a, i in sorted(data_lines) if a > at), len(lines))
        lines.insert(idx, line)
        data_lines = [(a, i + 1 if i >= idx else i) for a, i in data_lines] + [(at, idx)]
    write_whole(path, "\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
