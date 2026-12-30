#!/usr/bin/env python3
"""Renames symbols in config/<ver>/arm9/**/symbols.txt to the names used by compiled source.

Source refers to other code by its real name (mangled, in C++ code), but symbols.txt starts out with
address-based names. Once a function matches, every relocation in its compiled object sits exactly where
the original has a branch or literal, so the referenced address can be read from the ROM. This tool:

  1. finds each compiled function in the module by exact (relocation-masked) byte match,
  2. renames the function's own symbol to the compiled name,
  3. for every relocation against a named symbol, reads the target address from the original code and
     renames the symbol at that address.

Existing non-address names are never overwritten, and a name that already belongs to another symbol (in any
module) is never given out a second time; both are reported as conflicts. Dry run unless --write.

  sync_symbols.py build/<ver>/src/Main/Some/Unit.o ov001 [--write]
"""
import argparse
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from probe_compilers import ROOT, module_bytes, thumb_branch_target  # noqa: E402

from project import PLACEHOLDER, VERSION, main_end, module_base, tcm_module  # noqa: E402  (tools/project.py)
from objfile import ELFFile, RelocationSection   # noqa: E402

CFG = ROOT / f"config/{VERSION}/arm9"
LINE = re.compile(r"^(\S+) (kind:\S+) addr:(0x[0-9a-f]+)(.*)$")
PINS: dict = {}  # name -> address from --assume (a names file): names this run moves
FORCE = False  # set by --force: replace existing non-address names (after a signature change in a header)
class _AddressName:
    """func_/data_ placeholders (tools/project.py PLACEHOLDER), and dsd's __sinit_<addr> for a static initializer."""
    SINIT = re.compile(r"^__sinit_(?:ov\d{3}_)?[0-9a-f]{8}$")

    def match(self, name):
        return PLACEHOLDER.match(name) or self.SINIT.match(name)


ADDRESS_NAME = _AddressName()


def symbols_path(module: str) -> Path:
    if module == "main":
        return CFG / "symbols.txt"
    if module in ("itcm", "dtcm") or module.startswith("autoload_"):
        return CFG / module / "symbols.txt"
    return CFG / "overlays" / module / "symbols.txt"


def module_of(addr: int, current: str) -> str:
    if tcm := tcm_module(addr):
        return tcm
    if module_base("main") <= addr < main_end():
        return "main"
    return current  # overlay space is shared; assume the module being synced


LOADED: dict[str, "Symbols"] = {}  # module -> its symbols.txt, as edited so far in this run


def all_modules() -> list[str]:
    mods = ["main"] + [m for m in ("itcm", "dtcm") if (CFG / m / "symbols.txt").is_file()]
    mods += sorted(p.parent.name for p in CFG.glob("autoload_*/symbols.txt"))
    return mods + sorted(p.parent.name for p in (CFG / "overlays").glob("*/symbols.txt"))


def name_taken(name: str, module: str, addr: int):
    """Where `name` already names a symbol other than the one at `addr` in `module` (every module is checked:
    overlays share one address space and one link), or None."""
    for mod in all_modules():
        if mod in LOADED:
            lines = LOADED[mod].lines
        elif name + " " in (text := symbols_path(mod).read_text()):
            lines = text.splitlines()
        else:
            continue
        for line in lines:
            if line.startswith(name + " ") and (m := LINE.match(line)):
                where = int(m.group(3), 16)
                if (mod, where) != (module, addr):
                    return f"{mod} {where:#010x}"
    return None


_DEFINED: set = set()


def defined_in_source(name: str) -> bool:
    """Whether some .c/.cpp under src/ or libs/ defines name (by its Class::method spelling for a mangled method,
    by Class plus a structor for a mangled structor). Unknown spellings count as defined (never renamed)."""
    if not _DEFINED:
        rx = re.compile(r"^(?:[A-Za-z_][^\n;=(]*?[\s\*&])?((?:\w+::)*~?\w+)\s*\([^;]*$", re.M)
        for d in ("src", "libs"):
            for p in (ROOT / d).rglob("*.c*"):
                if p.suffix in (".c", ".cpp"):
                    _DEFINED.update(rx.findall(p.read_text(errors="replace")))
        _DEFINED.add("")
    if not name.startswith("_Z"):
        return name in _DEFINED
    if (q := qualified(name)) is not None:
        return q in _DEFINED
    m = re.match(r"_ZN(\d+)(\w+)", name)
    if m and re.fullmatch(r"(C[12]|D[012])E\w*", m.group(2)[int(m.group(1)):]):
        cl = m.group(2)[:int(m.group(1))]
        return f"{cl}::{cl}" in _DEFINED or f"{cl}::~{cl}" in _DEFINED
    return True


def qualified(mangled: str):
    """The qualified name of a mangled function without its parameter types (`_ZN3Foo3barEi` -> `Foo::bar`,
    `_Z3bari` -> `bar`); None for anything else, structors included (they are named by kind)."""
    m = re.match(r"_Z(N?)", mangled)
    if not m:
        return None
    i, parts = m.end(), []
    while (n := re.match(r"\d+", mangled[i:])):
        i += len(n.group(0)); parts.append(mangled[i:i + int(n.group(0))]); i += int(n.group(0))
        if not m.group(1):
            break
    if not parts or (m.group(1) and mangled[i:i + 1] != "E"):
        return None
    return "::".join(parts)


_PARSED: dict = {}  # symbols.txt -> its text, lines, {address: line numbers}, functions and {size: their addresses}


def parsed(path: Path) -> tuple:
    text = path.read_text()
    if path not in _PARSED or _PARSED[path][0] != text:
        lines, by_addr, funcs, by_size = text.splitlines(), {}, [], {}
        for i, line in enumerate(lines):
            if m := LINE.match(line):
                addr = int(m.group(3), 16)
                by_addr.setdefault(addr, []).append(i)
                if m.group(2).startswith("kind:function"):
                    size = int(re.search(r"size=(0x[0-9a-f]+)", m.group(2)).group(1), 16)
                    funcs.append((m.group(1), addr, size))
                    by_size.setdefault(size, []).append(addr)
        _PARSED[path] = text, lines, by_addr, funcs, by_size
    return _PARSED[path]


class Symbols:
    def __init__(self, module: str):
        LOADED[module] = self
        self.module = module
        self.path = symbols_path(module)
        _, lines, self.by_addr, self.funcs, self.by_size = parsed(self.path)   # as the file has them
        self.lines = list(lines)
        self.changed = False
        self.retarget: list[tuple[int, int]] = []

    def address_of(self, name: str):
        for line in self.lines:
            if line.startswith(name + " ") and (m := LINE.match(line)):
                return int(m.group(3), 16)
        return None

    def functions(self):
        for line in self.lines:
            if (m := LINE.match(line)) and m.group(2).startswith("kind:function"):
                size = int(re.search(r"size=(0x[0-9a-f]+)", m.group(2)).group(1), 16)
                yield m.group(1), int(m.group(3), 16), size

    def rename(self, addr: int, new: str, want_function: bool | None) -> str:
        """want_function: True/False to require a kind, None to take whichever symbol is there."""
        for i in self.by_addr.get(addr, []):
            m = LINE.match(self.lines[i])
            name, kind = m.group(1), m.group(2)
            if name.startswith(".L") or (want_function is not None and kind.startswith("kind:function") != want_function):
                continue
            if name == new:
                return "ok"
            # a placeholder in another C++ spelling (the mangled name of func_<this address> with other parameter
            # types: the signature was fixed) is still a placeholder: renamed without --force
            same_ph = lambda x: (m_ := re.search(r"func_(?:[a-z]+_)?(?:ov\d{3}_)?([0-9a-f]{8})", x)) and int(m_.group(1), 16) == addr
            # a compiler-numbered name (`__arraydtor$2978`, `@123`) follows the source's numbering: renamed too
            numbered = lambda x: re.fullmatch(r"(.+\$|@)\d+", x)
            renumbered = numbered(name) and numbered(new) and numbered(name).group(1) == numbered(new).group(1)
            # the same function with other parameter types (its signature was fixed): renamed too
            retyped = qualified(name) is not None and qualified(name) == qualified(new)
            # a constructor or destructor of the same class and kind with other parameter types (a typedef changed what
            # a parameter's type mangles as): the same function at this address, renamed too
            def structor_of(x):
                m2 = re.match(r"_ZN(\d+)", x)
                if not m2:
                    return None
                n2 = int(m2.group(1)); k2 = re.match(r"(C[12]|D[012])E", x[m2.end() + n2:])
                return (x[m2.end():m2.end() + n2], k2.group(1)) if k2 else None
            retyped = retyped or (structor_of(name) is not None and structor_of(name) == structor_of(new))
            # a placeholder method of a class that is that class's constructor or destructor: renamed too
            st_ = re.match(r"_ZN(\d+)", new)
            structor = st_ and same_ph(name) and re.fullmatch(r"(C[12]|D[012])E\w*", new[st_.end() + int(st_.group(1)):]) \
                and (qualified(name) or "").split("::")[0] == new[st_.end():st_.end() + int(st_.group(1))]
            # a name no source defines any more (the function was renamed, retyped or re-classed): stale, renamed
            stale = not defined_in_source(name)
            # a name this run pins to another address (the names file moves it): the move frees this address
            moved = PINS.get(name, addr) != addr and PINS.get(new) == addr
            if not ADDRESS_NAME.match(name) and not FORCE and not (name.startswith("_Z") and same_ph(name) and same_ph(new)) \
                    and not renumbered and not retyped and not structor and not stale and not moved:
                return f"CONFLICT: {addr:#010x} is already '{name}', source says '{new}' (use --force to rename)"
            if (other := name_taken(new, self.module, addr)) and PINS.get(new) == addr \
                    and other.split()[0] == self.module and any(v == int(other.split()[1], 16) and n != new for n, v in PINS.items()):
                # the name is moving here from an address this run pins to another name: free it there first (its
                # placeholder; the other pin then names it)
                oa = int(other.split()[1], 16)
                ov = "" if self.module == "main" or not self.module.startswith("ov") else f"{self.module}_"
                for j in self.by_addr.get(oa, []):
                    if (mo := LINE.match(self.lines[j])) and mo.group(1) == new:
                        self.lines[j] = f"func_{ov}{oa:08x} {mo.group(2)} addr:{mo.group(3)}{mo.group(4)}"
                other = name_taken(new, self.module, addr)
            if other:
                return f"CONFLICT: '{new}' already names the symbol at {other}; rename that one first"
            self.lines[i] = f"{new} {kind} addr:{m.group(3)}{m.group(4)}"
            self.changed = True
            return f"rename {name} -> {new}"
        return f"MISSING: no symbol at {addr:#010x} for '{new}'"

    def unname(self, addr: int, name: str) -> bool:
        """Give the function at addr its placeholder back when it carries name (a structor twin's mate)."""
        for i in self.by_addr.get(addr, []):
            m = LINE.match(self.lines[i])
            if m.group(1) == name:
                ov = "" if self.module == "main" or not self.module.startswith("ov") else f"{self.module}_"
                self.lines[i] = f"func_{ov}{addr:08x} {m.group(2)} addr:{m.group(3)}{m.group(4)}"
                self.changed = True
                return True
        return False

    def insert_vtable(self, addr: int, new: str, interior: int) -> str:
        """C++ vtable symbols start 8 bytes before the address code uses; dsd only knows the latter."""
        if addr in self.by_addr:
            return self.rename(addr, new, None)
        idx = None
        for i in self.by_addr.get(interior, []):
            m = LINE.match(self.lines[i])
            if not m.group(2).startswith("kind:function") and ADDRESS_NAME.match(m.group(1)):
                idx = i
        if idx is None:
            return f"MISSING: no data symbol at {interior:#010x} to anchor vtable '{new}'"
        if other := name_taken(new, self.module, addr):
            return f"CONFLICT: '{new}' already names the symbol at {other}; rename that one first"
        kind = LINE.match(self.lines[idx]).group(2)
        self.lines[idx] = f"{new} {kind} addr:{addr:#010x}"
        self.changed = True
        self.retarget.append((interior, addr))
        return f"vtable {new} placed at {addr:#010x} (replaces interior symbol at {interior:#010x})"

    def mark_weak(self, addr: int, name: str):
        for i in self.by_addr.get(addr, []):
            line = self.lines[i]
            if line.startswith(name + " ") and not line.endswith(" weak"):
                self.lines[i] = line + " weak"
                self.changed = True

    def save(self):
        if self.changed:
            self.path.write_text("\n".join(self.lines) + "\n")


def weakish(bind) -> bool:
    """STB_WEAK, or a processor-specific bind (13 to 15) mwcc gives the structor and vtable copies it emits; the ELF reader names 13 and 15."""
    return bind in ("STB_WEAK", "STB_LOPROC", "STB_HIPROC") or isinstance(bind, int) and bind >= 13


def tu_text_range(obj: Path, module: str):
    """Finds the .text range of the delinks.txt entry that produces obj (build/<ver>/<source>.o)."""
    parts = obj.with_suffix("").parts
    if "build" not in parts:
        return None
    rel = Path(*parts[parts.index("build") + 2:])
    delinks = symbols_path(module).with_name("delinks.txt")
    text, seen = delinks.read_text(), False
    for head in re.finditer(rf"^({re.escape(str(rel))}.*):[ \t]*$", text, re.M):
        if Path(head.group(1)).with_suffix("") == rel:
            seen = True
            end = re.compile(r"^\S.*:[ \t]*$", re.M).search(text, head.end())
            if m := re.search(r"^[ \t]+\.text[ \t]+start:(0x[0-9a-f]+) end:(0x[0-9a-f]+)",
                              text[head.end():end.start() if end else len(text)], re.M):
                return int(m.group(1), 16), int(m.group(2), 16)
    # a unit with no .text (an .init-only static-initializer unit) owns no function by bytes: an empty range
    return (0, 0) if seen else None


def reloc_targets(field: str, module: str) -> bool:
    """True if a relocs.txt `module:` field names exactly `module` (main, itcm, dtcm or ovNNN)."""
    if module.startswith("ov"):
        return field == f"overlay({int(module[2:])})"
    return field == module


def retarget_relocs(interior: int, start: int, module: str) -> int:
    """Points relocations at `interior` in `module` to `start` with an addend instead, in every module's relocs.txt.

    Overlays share one address range, so only relocations whose `module:` field names `module` are touched.
    """
    pattern = re.compile(rf"to:{interior:#010x}(?: add:(0x[0-9a-f]+))? module:(\S+)")
    count = 0

    def fix(m: re.Match) -> str:
        nonlocal count
        if not reloc_targets(m.group(2), module):
            return m.group(0)
        count += 1
        add = int(m.group(1), 16) if m.group(1) else 0
        return f"to:{start:#010x} add:{add + interior - start:#x} module:{m.group(2)}"

    for path in CFG.rglob("relocs.txt"):
        text = path.read_text()
        new = pattern.sub(fix, text)
        if new != text:
            path.write_text(new)
    return count


def branch_target(word: int, pc: int) -> int:
    off = word & 0xFFFFFF
    if off & 0x800000:
        off -= 1 << 24
    target = pc + 8 + off * 4
    if (word >> 28) == 0xF:  # blx imm: H bit adds 2
        target += ((word >> 24) & 1) * 2
    return target


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("obj", type=Path)
    ap.add_argument("module")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--assume-embedded", action="store_true",
                    help="also assume every function whose name embeds its address (func_<addr>, func_ovNNN_<addr>) "
                         "lives at that address")
    ap.add_argument("--assume", action="append", default=[], metavar="NAME=ADDR",
                    help="place a non-matching function at ADDR, or pick ADDR among identical candidates. With the same size its "
                         "relocations are read too (only safe when the mismatch doesn't shift code); with a "
                         "different size only the function is renamed")
    ap.add_argument("--defined-only", action="store_true",
                    help="rename only the functions the object defines, never what they call or load")
    ap.add_argument("--force", action="store_true",
                    help="rename symbols that already have a non-address name (review the dry run first)")
    a = ap.parse_args()
    global FORCE
    FORCE = a.force
    given = {n: int(v, 16) for n, v in (x.split("=") for x in a.assume)}
    PINS.update(given)
    pin_owner = {}
    for x_ in a.assume:
        n_, v_ = x_.split("=")
        pin_owner.setdefault(int(v_, 16), n_)   # the first --assume for an address is the one that counts
    rng = tu_text_range(a.obj, a.module)

    base, blob = module_bytes(a.module)
    tables = LOADED
    Symbols(a.module)

    def table(mod):
        if mod not in tables:
            Symbols(mod)
        return tables[mod]

    with open(a.obj, "rb") as fh:
        elf = ELFFile(fh)
        symtab = elf.get_section_by_name(".symtab")
        relocs: dict[int, list] = {}
        for sec in elf.iter_sections():
            if isinstance(sec, RelocationSection):
                relocs.setdefault(sec["sh_info"], []).extend(sec.iter_relocations())

        rom_funcs, by_size = tables[a.module].funcs, tables[a.module].by_size
        report = []
        # In C++ code mwcc emits identical base-object (C2/D2) and complete-object (C1/D1) structors. The link drops
        # the unreferenced ones, so a ROM keeps one copy (the complete-object name) or both (a derived class calls the
        # base-object one). Identical functions of one object sit in the ROM in the object's order: when the unit has
        # as many identical copies as the object defines, the n-th of them is the n-th address.
        names = {s.name for s in symtab.iter_symbols()}

        def masked(sym):
            data = elf.get_section(sym["st_shndx"]).data()
            value, size = sym["st_value"] & ~1, sym["st_size"]
            code = bytearray(data[value:value + size])
            for r in relocs.get(sym["st_shndx"], []):
                for k in range(4):
                    if 0 <= r["r_offset"] - value + k < size:
                        code[r["r_offset"] - value + k] = 0
            # the same code calling or loading other symbols is not a copy: the targets are part of the key
            tg = sorted((r["r_offset"] - value, symtab.get_symbol(r["r_info_sym"]).name)
                        for r in relocs.get(sym["st_shndx"], []) if value <= r["r_offset"] < value + size)
            return bytes(code), tuple(tg)

        same: dict[tuple, list] = {}
        for s_ in symtab.iter_symbols():
            if s_["st_info"]["type"] == "STT_FUNC" and isinstance(s_["st_shndx"], int) and s_["st_size"]:
                same.setdefault(masked(s_), []).append((s_["st_shndx"], s_["st_value"], s_.name))
        twins = {n: sorted(g) for g in same.values() if len(g) > 1 for _, _, n in g}
        binds = {s_.name: s_["st_info"]["bind"] for s_ in symtab.iter_symbols()}
        sym_bind = binds.get

        OWN_EMBEDDED = {}   # address -> the function of this object whose name carries it (func_ovNNN_<addr>)
        for s_ in symtab.iter_symbols():
            if s_["st_info"]["type"] == "STT_FUNC" and (m_ := re.search(r"func_(?:[a-z]+_)?(?:ov\d{3}_)?([0-9a-f]{8})", s_.name)):
                OWN_EMBEDDED.setdefault(int(m_.group(1), 16), s_.name)
        for sym in symtab.iter_symbols():
            if sym["st_info"]["type"] != "STT_FUNC" or not isinstance(sym["st_shndx"], int) or sym["st_size"] == 0:
                continue
            data = elf.get_section(sym["st_shndx"]).data()
            value, size = sym["st_value"] & ~1, sym["st_size"]
            code = data[value:value + size]
            rels = [r for r in relocs.get(sym["st_shndx"], []) if value <= r["r_offset"] < value + size]
            # The bytes between the relocated words: a Thumb bl pair can straddle a word boundary.
            fixed, at = [], 0
            for o in sorted(r["r_offset"] - value for r in rels):
                fixed.append((at, o))
                at = o + 4
            fixed.append((at, size))
            # a match outside the unit's own range is another unit's twin (same bytes): never this function
            hits = [h for h in by_size.get(size, []) if (not rng or rng[0] <= h < rng[1])
                    and all(code[i:j] == blob[h - base + i:h - base + j] for i, j in fixed if i < j)]
            assumed = dict(given)
            if a.assume_embedded and sym.name not in assumed:
                if (m := PLACEHOLDER.match(sym.name)) and m.group(1) == "func":
                    assumed[sym.name] = int(m.group(4), 16)
                elif sym.name.startswith("_Z") and (m := re.search(r"func_(?:[a-z]+_)?(?:ov\d{3}_)?([0-9a-f]{8})", sym.name)):
                    assumed[sym.name] = int(m.group(1), 16)   # a C++ method keeps its placeholder inside the mangled name
            if sym.name in assumed and pin_owner.get(assumed[sym.name], sym.name) != sym.name:
                continue   # another name is pinned to this address first (a structor twin)
            if sym.name not in assumed:
                # an address another name is pinned to (--assume from a names file) is not taken by a
                # compiler-emitted copy that happens to have the same bytes
                hits = [h for h in hits if h not in pin_owner]
                # likewise an address that symbols.txt already names with a real mangled name (not a placeholder
                # spelling of this address): a same-bytes copy of another class never renames it
                tw_ = re.match(r"(_ZN\d+\w+?[CD])([12])Ev$", sym.name)
                tw_mate = tw_ and tw_.group(1) + ("2" if tw_.group(2) == "1" else "1") + "Ev"

                def real_named(h):
                    for i in tables[a.module].by_addr.get(h, []):
                        m_ = LINE.match(tables[a.module].lines[i])
                        n_ = m_.group(1) if m_ else ""
                        # the pair's own other name is not a reason: the twin step below settles which copy is which
                        if n_.startswith("_Z") and n_ not in (sym.name, tw_mate) and not re.search(r"func_(?:[a-z]+_)?(?:ov\d{3}_)?[0-9a-f]{8}", n_):
                            return True
                    return False
                hits = [h for h in hits if not real_named(h)]
            only_name = False
            if sym.name in assumed:
                want = assumed[sym.name]
                if want in hits:
                    hits = [want]  # several identical candidates (e.g. thunks): take the one given
                elif any(addr == want for _, addr, _ in rom_funcs) and (
                        not hits or sym.name in PINS or all(h in OWN_EMBEDDED and OWN_EMBEDDED[h] != sym.name for h in hits)):
                    # an explicit pin (names file) outranks a byte match elsewhere; so does the address in the
                    # function's own name when every byte match is the address another function of this object is
                    # named after (twin members with the same code would otherwise take each other's address)
                    hits = [want]
                    # The code differs, so its literal pool may be laid out differently even at the same size:
                    # rename the function only and leave the symbols it references alone.
                    only_name = True
                    report.append(f"{sym.name}: assumed at {want:#010x} (not an exact match: relocations not read)")
            weak = weakish(sym["st_info"]["bind"]) and sym.name not in assumed
            if len(hits) > 1 or hits and weak:
                # Identical code (e.g. this-adjusting thunks): keep the candidates whose branches go where the
                # source's call targets are already known to be. A second run resolves thunks of new names.
                def branches_agree(cand: int) -> bool:
                    for r in rels:
                        if r["r_info_type"] not in (1, 2, 10, 28, 29):
                            continue
                        name = symtab.get_symbol(r["r_info_sym"]).name
                        known = tables[a.module].address_of(name)
                        if known is None:
                            known = table("main").address_of(name)
                        if known is None:
                            continue
                        off = r["r_offset"] - value
                        if r["r_info_type"] == 2:   # a pointer in the pool (a vtable: the same code, another class)
                            if struct.unpack_from("<I", blob, cand - base + off)[0] - r["r_addend"] != known:
                                return False
                            continue
                        if r["r_info_type"] == 10:  # Thumb bl/blx pair
                            got = thumb_branch_target(blob, cand - base + off, cand + off)
                        else:
                            off &= ~3
                            got = branch_target(struct.unpack_from("<I", blob, cand - base + off)[0], cand + off)
                        if got != known & ~1:
                            return False
                    return True
                # a weak copy (an inline destructor a header brings) of which no candidate calls the same has no place in this unit
                hits = [h for h in hits if branches_agree(h)] or ([] if weak else hits)
            group = twins.get(sym.name)
            xm = re.match(r"(_ZN\d+\w+?)([CD])([12])Ev$", sym.name)
            mate = xm and xm.group(1) + xm.group(2) + ("2" if xm.group(3) == "1" else "1") + "Ev"
            if group and xm and len(hits) > 1 and {n for _, _, n in group} == {sym.name, mate}:
                # one class's identical complete-object and base-object structors (X1 and X2)
                def resolved(cand: int) -> tuple:
                    out = []
                    for r in rels:
                        off = r["r_offset"] - value
                        if r["r_info_type"] == 2:
                            out.append(struct.unpack_from("<I", blob, cand - base + off)[0])
                        elif r["r_info_type"] in (1, 28, 29):
                            o4 = off & ~3
                            out.append(branch_target(struct.unpack_from("<I", blob, cand - base + o4)[0], cand + o4))
                        elif r["r_info_type"] == 10:
                            out.append(thumb_branch_target(blob, cand - base + off, cand + off))
                    return tuple(out)
                # another class's structors have the same code with other pointers: split the candidates by them
                parts: dict[tuple, list] = {}
                for h in sorted(hits):
                    parts.setdefault(resolved(h), []).append(h)
                cls = xm.group(1)
                named = {addr for n_, addr, _ in rom_funcs if n_.startswith(cls)}

                def slots(p_):   # the vtable the candidates store: its first two slots are D1 and D0
                    return [struct.unpack_from("<I", blob, v - base + k)[0] for v in
                            [struct.unpack_from("<I", blob, p_[0] - base + r["r_offset"] - value)[0]
                             for r in rels if r["r_info_type"] == 2] if base <= v < base + len(blob) - 8 for k in (0, 4)]

                pick = list(parts.values())
                if len(pick) > 1:   # the class's other names tell the copies apart (at a candidate or in its vtable)
                    pick = [p_ for p_ in pick if named & (set(p_) | set(slots(p_)))]
                if len(pick) == 1 and len(pick[0]) == 2:
                    p_ = pick[0]
                    d1 = [x for x in slots(p_)[::2] if x in p_][:1]   # the copy in a vtable's D1 slot
                    if xm.group(2) == "D" and d1:
                        hits = [d1[0] if xm.group(3) == "1" else next(x for x in p_ if x != d1[0])]
                    elif all(sym_bind(n) == "STB_GLOBAL" for _, _, n in group):
                        # out-of-line structors sit in the object's order (inline ones do not)
                        hits = [p_[[n for _, _, n in group].index(sym.name)]]
                    if len(hits) == 1:   # settled: a mate's name on the wrong copy goes back to its placeholder
                        other = next(x for x in p_ if x != hits[0])
                        for ad, nm in ((hits[0], mate), (other, sym.name)):
                            if tables[a.module].unname(ad, nm):
                                report.append(f"{nm} @ {ad:#010x}: the other copy of the pair; placeholder back")
                elif len(pick) == 1 and len(pick[0]) == 1:
                    if xm.group(3) == "2":
                        continue   # the link dropped this copy: the complete-object name has the one there is
                    hits = pick[0]
            elif group and re.search(r"[CD]2E", sym.name) and re.sub(r"([CD])2E", r"\g<1>1E", sym.name) in names \
                    and sym.name not in assumed:
                continue
            if sym.name in assumed and assumed[sym.name] in hits:
                # the names file pins it (identical structor copies with parameters, C1 and C2): its address
                hits = [assumed[sym.name]]
            if len(hits) > 1 and (emb := re.search(r"func_(?:[a-z]+_)?(?:ov\d{3}_)?([0-9a-f]{8})", sym.name)):
                # identical twins: a placeholder name (plain or inside a mangled name) carries its own address
                hits = [h for h in hits if h == int(emb.group(1), 16)] or hits
            if not hits and weakish(sym["st_info"]["bind"]) and sym.name not in assumed:
                # a weak copy the compiler emits for an inline function (a class's inline virtual destructor): the
                # real one lives in its own unit, lifted or not
                report.append(f"{sym.name}: a weak compiler-emitted copy, left alone (its own unit names it)")
                continue
            if len(hits) != 1 and sym.name.startswith("__sinit_") and sym.name not in assumed:
                report.append(f"{sym.name}: a static initializer, left as dsd names it (tied to its unit when linking)")
                continue
            if not hits and sym.name not in assumed and (q := qualified(sym.name)) and \
                    sum(1 for s_ in symtab.iter_symbols() if s_["st_info"]["type"] == "STT_FUNC" and isinstance(s_["st_shndx"], int)
                        and qualified(s_.name) == q) == 1 and rng:
                # a retyped function that does not match by bytes and carries no address in its name (a noted near
                # miss whose parameter types changed): the unit's range holds exactly one row of the same qualified
                # name that this object no longer defines; it is that row, renamed by its address
                tb = tables[a.module]
                rows_q = {fa for _, fa, _ in rom_funcs if rng[0] <= fa < rng[1]
                          for i in tb.by_addr.get(fa, []) if (m_ := LINE.match(tb.lines[i]))
                          and m_.group(1) not in names and qualified(m_.group(1)) == q}
                if len(rows_q) == 1:
                    hits, only_name = sorted(rows_q), True
                    report.append(f"{sym.name}: no byte match; {q} with other parameter types is the unit's row at "
                                  f"{hits[0]:#010x}: renamed by its address")
            if len(hits) != 1:
                report.append(f"{sym.name}: {'no' if not hits else 'ambiguous'} match in {a.module}, skipped")
                continue
            addr = hits[0]
            report.append(f"{sym.name} @ {addr:#010x}: {tables[a.module].rename(addr, sym.name, True)}")
            for r in ([] if only_name or a.defined_only else rels):
                target_sym = symtab.get_symbol(r["r_info_sym"])
                name = target_sym.name
                if not name or target_sym["st_info"]["type"] == "STT_SECTION" or name.startswith(("@", "$")):
                    continue  # file-local data, handled by the translation unit itself
                off = r["r_offset"] - value
                rtype = r["r_info_type"]
                if rtype == 2:  # R_ARM_ABS32
                    target = struct.unpack_from("<I", blob, addr - base + off)[0] - r["r_addend"]
                    is_func = None
                    if target & 1:  # a Thumb function pointer carries the Thumb bit; its symbol is at the even address
                        mod = module_of(target & ~1, a.module)
                        if any(fa == target & ~1 for _, fa, _ in table(mod).functions()):
                            target, is_func = target & ~1, True
                elif rtype in (1, 28, 29):  # PC24 / CALL / JUMP24
                    off &= ~3
                    target = branch_target(struct.unpack_from("<I", blob, addr - base + off)[0], addr + off)
                    is_func = True
                elif rtype == 10:  # R_ARM_THM_CALL: Thumb bl/blx pair
                    target = thumb_branch_target(blob, addr - base + off, addr + off)
                    is_func = True
                else:
                    continue
                mod = module_of(target, a.module)
                if name.startswith("_ZTV") and r["r_addend"] == 8 and target_sym["st_shndx"] == "SHN_UNDEF":
                    report.append(f"  -> {name} @ {target:#010x} [{mod}]: "
                                  f"{table(mod).insert_vtable(target, name, target + 8)}")
                    continue
                multidef = target_sym["st_info"]["bind"] not in ("STB_LOCAL", "STB_GLOBAL", "STB_WEAK")
                if target_sym["st_shndx"] != "SHN_UNDEF" and mod == a.module and not multidef:
                    continue  # defined in this object; covered by its own entry
                report.append(f"  -> {name} @ {target:#010x} [{mod}]: {table(mod).rename(target, name, is_func)}")
                if multidef:  # inline-function statics: keep the original copy (see tools/delink_multidef.py)
                    table(mod).mark_weak(target, name)

    print("\n".join(report))
    if a.write:
        for t in tables.values():
            t.save()
            for interior, start in t.retarget:
                print(f"relocations retargeted for {interior:#010x}: {retarget_relocs(interior, start, t.module)}")
        print("symbols.txt updated" if any(t.changed for t in tables.values()) else "no changes")
    else:
        print("(dry run; pass --write to apply)")


if __name__ == "__main__":
    main()
