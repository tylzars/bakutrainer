#!/usr/bin/env python3
"""Checks every source unit's .text range in delinks.txt against the original functions and the compiled object.

For each unit: the range starts at a function and is 4-byte aligned at both ends, no function runs past its end,
bytes after the last function are zero padding, units don't overlap, and the compiled object defines exactly the
original functions in the range and in the unit's .init range (labels excepted; a stub unit named by an lcf_edits.txt
`place` edit is checked against the object of the unit it places). A function the source defines that the link strips
(absent from the linked build/<ver>/arm9.o) is not a problem: it is listed as a note (layout placeholders). Checks
every module with a delinks.txt (main, ITCM, DTCM). Run `ninja report` first so the objects exist. Exit status 1 on any
problem.

  check_units.py
"""
import multiprocessing
import os
import re
from bisect import bisect_left

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from project import BUILD, module_base, module_paths, modules  # noqa: E402  (tools/project.py)
from objfile import ELFFile   # noqa: E402

# C++ constructor/destructor variants (C1/C2, D0/D1/D2): the compiler emits a variant the original link dropped.
XTOR = re.compile(r"([CD])[0-2](E)")
SYM = re.compile(r"(\S+) kind:function\(\w+,size=(0x[0-9a-f]+)\S*\) addr:(0x[0-9a-f]+)")


def linked_names():
    """Symbol names of the linked image, or None before the first link."""
    linked = BUILD / "arm9.o"
    if not linked.exists():
        return None
    with open(linked, "rb") as f:
        elf = ELFFile(f)
        return {s.name for s in elf.get_section_by_name(".symtab").iter_symbols()}


_FUNCS = {}


def there(module, lo, hi):
    """Names of another module's functions in [lo, hi): the static initializers an autoload unit places in main, the ITCM functions of a
    unit of main."""
    if module not in _FUNCS:
        cfg, _, _ = module_paths(module)
        _FUNCS[module] = [(int(m.group(3), 16), m.group(1)) for m in SYM.finditer((cfg / "symbols.txt").read_text())]
    return {n for a, n in _FUNCS[module] if lo <= a < hi}


def load_module(module, linked):
    """What check_unit reads for one module, or None for a module without a delinks.txt."""
    cfg, extracted, _ = module_paths(module)
    if not (cfg / "delinks.txt").is_file():
        return None
    text = (cfg / "symbols.txt").read_text()
    funcs = sorted((int(m.group(3), 16), int(m.group(2), 16), m.group(1)) for m in SYM.finditer(text))
    labels = set(re.findall(r"^(\S+) kind:label", text, re.M))
    data_starts = {int(m.group(2), 16): m.group(1)
                   for m in re.finditer(r"^(\S+) kind:data\S* addr:(0x[0-9a-f]+)", text, re.M)}
    # `place <stub>.o <function or .text> <unit>.o` edits: the stub's range is compiled in <unit>
    placed = {}
    edits = cfg / "lcf_edits.txt"
    for line in edits.read_text().splitlines() if edits.is_file() else ():
        words = line.split("#", 1)[0].split()
        if len(words) == 4 and words[0] == "place":
            placed[words[1].removesuffix(".o")] = (words[2], words[3].removesuffix(".o"))
    sources = re.findall(r"^(\S+\.(?:c|cpp|s)):$", (cfg / "delinks.txt").read_text(), re.M)
    units = []
    for m in re.finditer(r"^(\S+\.(?:c|cpp|s)):\n((?:    .*\n?)+)", (cfg / "delinks.txt").read_text(), re.M):
        t = re.search(r"\.text\s+start:(0x[0-9a-f]+) end:(0x[0-9a-f]+)", m.group(2))
        # the unit's static initializer (`__sinit_<file>`) sits in the module's .init section, in its own range
        i = re.search(r"\.init\s+start:(0x[0-9a-f]+) end:(0x[0-9a-f]+)", m.group(2))
        # an autoload unit's static initializer sits in main's .init section, given as `.maininit`; its rows are in
        # main's symbols.txt
        mi = re.search(r"\.maininit\s+start:(0x[0-9a-f]+) end:(0x[0-9a-f]+)", m.group(2))
        # functions a unit of main has in ITCM (`#pragma section ITCM begin`), given as `.itcm`; their rows are in ITCM's symbols.txt
        it = re.search(r"\.itcm\s+start:(0x[0-9a-f]+) end:(0x[0-9a-f]+)", m.group(2))
        away = {n for mod, r in (("main", mi), ("itcm", it)) if r for n in there(mod, int(r.group(1), 16), int(r.group(2), 16))}
        if t:
            units.append((int(t.group(1), 16), int(t.group(2), 16), m.group(1), "complete" in m.group(2),
                          (int(i.group(1), 16), int(i.group(2), 16)) if i else None,
                          away))
    units.sort()
    return (module, linked, funcs, [f[0] for f in funcs], labels, data_starts, placed, sources, units,
            module_base(module), extracted.read_bytes())


MODS = []  # load_module() of every module with units; set before the worker processes are forked


NUMBERED = re.compile(r"\$\d+$")


def check_unit(job):
    """(True if the unit has problems, its line) for job (module index in MODS, unit index)."""
    module, linked, funcs, addrs, labels, data_starts, placed, sources, units, base, code = MODS[job[0]]
    i = job[1]
    start, end, src, done, init, away = units[i]
    probs = []
    stripped = []
    orig = funcs[bisect_left(addrs, start):bisect_left(addrs, end)]
    data_only = not orig and start in data_starts  # a unit of data only (an assembled table)
    # An assembler unit may open with padding or a table and carry pools and tables after its last routine.
    assembled = src.endswith(".s")
    if (not orig or orig[0][0] != start) and not data_only and not assembled:
        probs.append(f"start {start:#x} is not a function start")
    if start % 4 or end % 4:
        # The linker places every section on a 4-byte boundary: an end at a halfword (after a Thumb function)
        # moves everything after the unit. End the range after the padding.
        probs.append(f"range {start:#x}-{end:#x} is not 4-byte aligned")
    last = max((f[0] + f[1] for f in orig), default=end if data_only else start)
    if last > end:
        probs.append(f"a function runs past the end ({last:#x})")
    elif any(code[last - base:end - base]) and not assembled:
        probs.append(f"non-zero bytes after the last function ({last:#x}-{end:#x})")
    if i + 1 < len(units) and units[i + 1][0] < end:
        probs.append(f"overlaps {units[i + 1][2]}")
    obj = BUILD / re.sub(r"\.(c|cpp|s)$", ".o", src)
    place = placed.get(Path(src).stem)
    if place:
        unit_src = next(u for u in sources if Path(u).stem == place[1])
        obj = BUILD / re.sub(r"\.(c|cpp|s)$", ".o", unit_src)
    if obj.exists():
        # every defined function symbol, whatever its binding (inline C++ functions get an unusual one)
        with open(obj, "rb") as f:
            elf = ELFFile(f)
            kind = "STT_OBJECT" if data_only else "STT_FUNC"  # a data unit holds objects, a code unit functions
            syms_ = [sym for sym in elf.get_section_by_name(".symtab").iter_symbols()
                     if sym["st_info"]["type"] == kind and sym["st_shndx"] != "SHN_UNDEF"
                     and not sym.name.startswith(("$", "@", "."))]
            defined = {sym.name for sym in syms_}
            # the copies mwcc emits of another class's inline functions (STB_WEAK, or its processor-specific
            # bind 13/14): the link keeps one of them, wherever the ROM has it, so they are no unit problem
            weak = {sym.name for sym in syms_ if sym["st_info"]["bind"] == "STB_WEAK"
                    or isinstance(sym["st_info"]["bind"], int) and sym["st_info"]["bind"] >= 13}
        if place and place[0] != ".text":
            defined &= {place[0]}  # one function placed from a unit defining others
        # a data-only unit holds every data symbol in its range
        names = {f[2] for f in orig} | ({n for a, n in data_starts.items() if start <= a < end} if data_only else set())
        if init or away:
            inits = ({f[2] for f in funcs[bisect_left(addrs, init[0]):bisect_left(addrs, init[1])]} if init else set()) | away
            # dsd names a static initializer __sinit_<addr>, and a row can carry an older file name; the link renames
            # the one row to the compiled __sinit_<file> (sync_linked_symbols.py), so the unit's one compiled
            # initializer stands for it
            dsd = {n for n in inits if n.startswith("__sinit_") and n not in defined}
            own = {n for n in defined if n.startswith("__sinit_")}
            if len(dsd) == 1 and len(own) == 1:
                inits = inits - dsd | own
            names |= inits
        # numbered compiler names (`__arraydtor$N`, `x$N`) renumber after any source edit; dsd's symbol check and
        # sync_linked_symbols.py let `x$N` stand for any `x$M`, so pair them by name without the number here too
        for key in {NUMBERED.sub("$", n) for n in names | defined if NUMBERED.search(n)}:
            a = sorted(n for n in names - defined if NUMBERED.sub("$", n) == key)
            b = sorted(n for n in defined - names if NUMBERED.sub("$", n) == key)
            k = min(len(a), len(b))
            names, defined = names - set(a[:k]), defined - set(b[:k])
        if missing := sorted(names - defined - labels):
            probs.append("in the range but not in the source: " + ", ".join(missing))
        variants = {XTOR.sub(r"\1?\2", n) for n in names}
        extra = sorted(n for n in defined - names if XTOR.sub(r"\1?\2", n) not in variants and n not in weak)
        if done and linked is not None:
            stripped = [n for n in extra if n not in linked]
            extra = [n for n in extra if n in linked]
        if extra:
            probs.append("in the source but not in the range: " + ", ".join(extra))
    else:
        probs.append("no object (run ninja report)")
    state = "linked " if done else "pending"
    note = f" (stripped by the link: {', '.join(stripped)})" if stripped else ""
    return bool(probs), f"{module:5} {state} {src:44} {start:#x}-{end:#x} " + ("; ".join(probs) or "OK") + note


def main():
    linked = linked_names()
    MODS[:] = [d for d in (load_module(m, linked) for m in modules()) if d]
    # one line per unit, module by module in unit order; the units are read in forked worker processes
    jobs = [(k, i) for k, d in enumerate(MODS) for i in range(len(d[8]))]
    failed = 0
    with multiprocessing.get_context("fork").Pool(min(8, os.cpu_count() or 1)) as pool:
        for bad, line in pool.imap(check_unit, jobs, chunksize=16):
            failed += bad
            print(line)
    # summary last: verify.sh shows a check's last line
    print(f"{failed} unit(s) with problems")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
