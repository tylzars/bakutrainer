#!/usr/bin/env python3
"""linked_data.py REPORT: count the data of linked units that the ROM proves. Run by `ninja report` on objdiff's fresh report.

objdiff compares a unit's object with the delinked one symbol by symbol: a section counts only when it is the same whole, so data that is
right in the ROM reads as unmatched when a symbol ends before its padding ("tycho.sad" is 10 bytes, the delinked symbol runs on to 12), or
the compiler made two sections of it. For a `complete` unit the linked image settles it. Its data counts as matched when, over each of its
data ranges in delinks.txt (KINDS), which must add up to all of its data:
  - the module the link wrote holds the ROM's bytes (.bss has none), and
  - the unit's own compiled object defines what is linked there (an entry of .exceptix is found by the function address it begins with: the
    link writes the @EX@ names of these entries one entry late); what no object of it covers is zero, shorter than 32 bytes and holds no
    symbol of another unit.
Everything else stays as objdiff counted it; a linked unit that fails is named with the reason."""
import json
import sys
from pathlib import Path

from link_check import BUILD, delinks_files, units_in
from project import module_base, module_paths
from objfile import ELFFile

KINDS = (".data", ".rodata", ".bss", ".exception", ".exceptix", ".ctor", ".dtcm")
PAD = 32   # the largest alignment gap the linker leaves


def defined(elf, sections=None):
    """[(section index, name, offset, size, is it an object)] of the named symbols an ELF file defines."""
    for y in elf.get_section_by_name(".symtab").iter_symbols():
        i = y["st_shndx"]
        if isinstance(i, int) and i and y.name and (y.name[0] not in ".$" or y.name.startswith(".p__sinit_")) and (sections is None or i in sections):
            yield i, y.name.replace("\\$", "$"), y["st_value"], y["st_size"], y["st_info"]["type"] == "STT_OBJECT"


class Image:
    """What the link made: per module the addresses of each name, and its objects (arm9.o holds the symbols, no bytes)."""

    def __init__(self, path):
        self.at, self.objects = {}, {}
        with open(path, "rb") as f:
            elf = ELFFile(f)
            names = {i: s.name for i, s in enumerate(elf.iter_sections()) if s.name[:1] not in ("", ".")}
            for i, name, at, size, is_object in defined(elf, names):
                self.at.setdefault(names[i], {}).setdefault(name, []).append(at)
                if is_object:
                    self.objects.setdefault(names[i], []).append((at, size))


def own(obj):
    """{kind: [(size, {name: offset})]} of the sections of a unit's compiled object."""
    out = {k: [] for k in KINDS}
    with open(obj, "rb") as f:
        elf = ELFFile(f)
        secs = {i: s for i, s in enumerate(elf.iter_sections()) if s.name in out and s["sh_size"]}
        names = {}
        for i, name, at, _, _ in defined(elf, secs):
            names.setdefault(i, {})[name] = at
        for i, s in secs.items():
            out[s.name].append((s["sh_size"], names.get(i, {})))
    return out


def entry_of(names, at, linked, lo):
    """Where the entry of an exception index section was linked: the place whose first word is the address of its function."""
    functions = {a for n in names if n.startswith("@EX@") for a in at.get(n[4:], ())}
    return next((lo + i for i in range(0, len(linked) - 11, 12) if int.from_bytes(linked[i:i + 4], "little") in functions), None)


def wrong(module, kind, lo, hi, mine, image, rom, built, base):
    """Why the range is not proved, or None."""
    bss = kind == ".bss" or kind == ".dtcm" and lo - base >= len(rom)   # past the bytes the ROM has for DTCM
    linked = built[lo - base:hi - base] if not bss else b""
    if not bss and (len(linked) != hi - lo or linked != rom[lo - base:hi - base]):
        return "the linked bytes are not the ROM's"
    at, got = image.at.get(module, {}), []
    for size, names in mine:
        if kind == ".exceptix":
            start = entry_of(names, at, linked, lo)
        else:
            start = next((a - off for n, off in names.items() for a in at.get(n, ()) if lo <= a - off < hi), None)
        if start is not None:
            got.append((start, start + size))
    end = lo
    for a, b in sorted(got) + [(hi, hi)]:
        if a > end and (a - end >= PAD or any(linked[end - lo:a - lo])
                        or any(x < a and x + max(n, 1) > end for x, n in image.objects.get(module, ()))):
            return f"{end:#010x}-{a:#010x} is not from the unit's own object"
        end = max(end, b)
    return f"its object runs to {end:#010x}, past the range" if end > hi else None


def main():
    path = Path(sys.argv[1])
    report = json.loads(path.read_text())
    short = {u["name"]: u for u in report["units"] if u.get("metadata", {}).get("complete")
             and int(u["measures"].get("matched_data", 0)) != int(u["measures"].get("total_data", 0))}
    image, why, sizes, gained = Image(BUILD / "arm9.o") if short else None, {}, {}, 0
    for module, delinks in delinks_files() if short else ():
        files = None
        for unit in units_in(module, delinks):
            name = str(Path(unit["file"]).with_suffix(""))
            for kind in KINDS if name in short and unit["complete"] else ():
                if kind in unit["ranges"]:
                    files = files or [p.read_bytes() for p in module_paths(module)[1:]]
                    lo, hi = unit["ranges"][kind]
                    sizes[name] = sizes.get(name, 0) + hi - lo
                    r = wrong("ARM9" if module == "main" else module.upper(), kind, lo, hi,
                              own(BUILD / f"{name}.o")[kind], image, *files, module_base(module))
                    if r:
                        why.setdefault(name, f"{kind} {r}")
    for name, unit in short.items():
        m = unit["measures"]
        if sizes.get(name, 0) != int(m["total_data"]):
            why.setdefault(name, f"delinks.txt has {sizes.get(name, 0)} of its {m['total_data']} data bytes in {' '.join(KINDS)}")
        if name in why:
            print(f"linked_data: {name}: {why[name]}")
            continue
        gained += int(m["total_data"]) - int(m.get("matched_data", 0))
        m["matched_data"], m["matched_data_percent"] = m["total_data"], 100.0
        for s in unit.get("sections", ()):
            if s["name"].split("$")[0] in KINDS:
                s["fuzzy_match_percent"] = 100.0
    if gained:
        m = report["measures"]
        m["matched_data"] = str(int(m.get("matched_data", 0)) + gained)
        m["matched_data_percent"] = 100 * int(m["matched_data"]) / int(m["total_data"])
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(report, separators=(",", ":")))
        tmp.replace(path)
    print(f"linked_data: {gained} more data bytes proved by the ROM in {len(short) - len(why)} linked unit(s), {len(why)} not proved")


if __name__ == "__main__":
    main()
