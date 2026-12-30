#!/usr/bin/env python3
"""Turns mwcc "multidef" definitions (binding 13) in a compiled object into mwld weak definitions (binding 14).

Function-local statics of inline functions (singleton instances and their guards, `_ZZ...`/`_ZGVZ...`) are
emitted by every file that uses them. The original link kept the copy in main. dsd writes that copy as weak
(14), and mwld prefers a multidef copy over a weak one, so without this a decompiled overlay file would take
over the singleton and every reference to it would move. As weak definitions, the first one in link order
(main's) wins. The same goes for functions every user emits (virtual thunks, inline methods): against the
original's copy, still delinked as a global, a multidef copy is a duplicate-definition error, while a weak one
is dropped.

A symbol listed in config/<version>/arm9/keep_multidef.txt (`<object path suffix> <symbol>`) stays multidef in
that object. Overlays that share a class each emit their own copy of its inline functions; the single link keeps one
definition. A multidef copy wins over the weak copies of the other modules, so the overlay whose copy sits in the ROM
keeps it.

`<object path suffix> <symbol> weak` makes a symbol of any binding weak in that object, so a definition of the same name in a
later unit (written by hand, or from a unit that holds the other copy) wins over it and this copy is dropped.

`<object path suffix> <symbol> global` makes a weak or multidef symbol a plain global one (the original defines it once, outside
any inline copy).

`<object path suffix> <symbol> local` makes the symbol local to that object instead. One link keeps one copy of a
weak name, so a unit whose inline function (a constructor, a destructor, a vtable) also exists in another module
cannot have its own copy by either binding: weak loses to the other module's copy, multidef beats it and takes the
name from the other module. Local, the references inside the object bind to its own copy, which the link keeps
where the object places it, and the global name stays with the other module. Only references from inside the object
see the copy: a relocation from another unit to that address cannot name it.

`<object path suffix> <symbol> as <name of the same length>` gives the symbol another name in that object, definition
and references alike. Overlays that share a base class each hold their own copy of its inline destructor and of its
vtable, used by several of their units; one link keeps one copy of a name, so the units of one overlay cannot share a
copy of their own under the class's real name while another overlay holds one too. With the same private name in every
unit of the overlay that uses the class, those units share one weak copy and the real name stays with the other
module. The name has the same length so that the string table is changed in place.

Usage: demote_multidef.py <object.o>...
"""
import sys
from pathlib import Path

from objfile import ELFFile

STB_LOCAL, STB_GLOBAL, STB_MW_MULTIDEF, STB_MW_WEAK = 0, 1, 13, 14
ROOT = Path(__file__).resolve().parent.parent


def listed(path):
    """({symbol: its new binding, None to leave it}, {symbol: its other name}) of the keep_multidef.txt rows for the object at path."""
    binds, renames, obj = {}, {}, path.resolve().as_posix()
    for listing in ROOT.glob("config/*/arm9/keep_multidef.txt"):
        for line in listing.read_text().splitlines():
            words = line.split("#", 1)[0].split()
            if len(words) < 2 or not obj.endswith(words[0]):
                continue
            unit, name, *how = words
            if len(how) == 2 and how[0] == "as":
                if len(how[1]) != len(name):
                    sys.exit(f"keep_multidef: {how[1]} is not as long as {name}")
                renames[name] = how[1]
            elif how in ([], ["local"], ["weak"], ["global"]):
                binds[name] = {"local": STB_LOCAL, "weak": STB_MW_WEAK, "global": STB_GLOBAL}[how[0]] if how else None
            else:
                sys.exit(f"keep_multidef: not a row: {line}")
    return binds, renames


def demote(path):
    binds, renames = listed(path)
    with open(path, "rb") as f:
        elf = ELFFile(f)
    data = bytearray(elf.bytes)
    symtab = elf.get_section_by_name(".symtab")
    if symtab is None:
        return
    for i, sym in enumerate(symtab.iter_symbols()):
        if sym.name in renames:
            at = elf.get_section(symtab["sh_link"])["sh_offset"] + sym["st_name"]
            data[at:at + len(sym.name)] = renames[sym.name].encode()
        if sym["st_shndx"] == "SHN_UNDEF":
            continue
        p = symtab["sh_offset"] + i * symtab["sh_entsize"] + 12  # st_info
        bind = binds.get(sym.name, STB_MW_WEAK if data[p] >> 4 == STB_MW_MULTIDEF else None)
        if bind is not None:
            data[p] = (bind << 4) | (data[p] & 0xF)
    path.write_bytes(data)


if __name__ == "__main__":
    for path in map(Path, sys.argv[1:]):
        demote(path)
