#!/usr/bin/env python3
"""Adjusts the dsd-written objdiff.json: per-file scratch flags, and objects for functions placed apart.

dsd gives every unit's decomp.me scratch the same compiler and flags. Each unit with a source file gets that file's
own: its compiler's decomp.me id (DECOMP_ME_IDS) and flags (tools/project.py source_flags: per-path drops and
additions such as -thumb, and -lang=c or -lang=c++).

A `place <stub>.o <function> <unit>.o` edit leaves the stub unit's compiled object empty; its function is compiled in
<unit>. This makes objdiff compare the stub's original against <unit>'s object, so the function is scored where it is
really defined.

A unit's static initializer is __sinit_<addr> in symbols.txt and __sinit_<file> in its object: the unit's
symbol_mappings pair them, so the report scores it.

  objdiff_place.py objdiff.json config/<ver>/arm9/lcf_edits.txt
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from project import DECOMP_ME_IDS, MWCC_VERSION, source_flags  # noqa: E402  (tools/project.py)

cfg_path, edits_path = Path(sys.argv[1]), Path(sys.argv[2])
cfg = json.loads(cfg_path.read_text())
for unit in cfg["units"]:
    src = unit.get("metadata", {}).get("source_path")
    if src and "scratch" in unit:
        version, flags = source_flags(src)
        if (version or MWCC_VERSION) not in DECOMP_ME_IDS:  # no decomp.me id for this build (DSi): no scratch
            del unit["scratch"]
            continue
        unit["scratch"]["c_flags"] = " ".join(flags)
        unit["scratch"]["compiler"] = DECOMP_ME_IDS[version or MWCC_VERSION]
stem = lambda o: o.removesuffix(".o")
for line in edits_path.read_text().splitlines():
    words = line.split("#", 1)[0].split()
    if not words or words[0] != "place":
        continue
    stub, _, unit = words[1:]
    units = {Path(u["name"]).name: u for u in cfg["units"]}
    if stem(stub) in units and stem(unit) in units:
        units[stem(stub)]["base_path"] = units[stem(unit)]["base_path"]
# A unit's static initializer: dsd names it __sinit_<addr> (the row in its .init range), the compiler __sinit_<file>
# (the source file's name): objdiff pairs the two only through the unit's symbol_mappings
import re  # noqa: E402
by_src = {u.get("metadata", {}).get("source_path"): u for u in cfg["units"]}
for dl in edits_path.parent.glob("**/delinks.txt"):
    rows = [(int(a, 16), n) for syms in {dl.parent / "symbols.txt", edits_path.parent / "symbols.txt"} if syms.exists()
            for n, a in re.findall(r"^(__sinit_\S*) kind:function\S* addr:(0x[0-9a-f]+)", syms.read_text(), re.M)]
    for m in re.finditer(r"^(\S+\.(?:c|cpp)):\n((?:    .*\n?)+)", dl.read_text(), re.M):
        i = re.search(r"\.(?:main)?init\s+start:(0x[0-9a-f]+) end:(0x[0-9a-f]+)", m.group(2))   # .maininit: a TCM or autoload unit's, in main
        unit = by_src.get(m.group(1))
        if not i or not unit:
            continue
        lo, hi = int(i.group(1), 16), int(i.group(2), 16)
        named = [n for a, n in rows if lo <= a < hi]
        own = "__sinit_" + Path(m.group(1)).name
        if len(named) == 1 and named[0] != own:
            unit.setdefault("symbol_mappings", {})[named[0]] = own
# Second copies of one inline function (the same structor emitted by two files) can't share a config name: the copy
# gets a placeholder name, and objdiff_pairs.txt (`source_path original_name our_name`) pairs it with what we emit.
pairs = edits_path.parent / "objdiff_pairs.txt"
for line in pairs.read_text().splitlines() if pairs.exists() else ():
    words = line.split("#")[0].split()
    if len(words) == 3 and words[0] in by_src:
        by_src[words[0]].setdefault("symbol_mappings", {})[words[1]] = words[2]
cfg_path.write_text(json.dumps(cfg, indent=2) + "\n")
