"""Reads little-endian ELF32 objects (what the compiler, assembler and linker here write) with struct, each table once.

The calls and the field names are pyelftools' (ELFFile, iter_sections, get_section_by_name, iter_symbols, iter_relocations,
sec["sh_info"], sym["st_info"]["type"], r["r_offset"]), so a tool only changes its import; that library decodes a record
field by field, again at every request, and was most of the time of each check that reads many objects."""
import struct

SH_TYPE = {0: "SHT_NULL", 1: "SHT_PROGBITS", 2: "SHT_SYMTAB", 3: "SHT_STRTAB", 4: "SHT_RELA", 7: "SHT_NOTE", 8: "SHT_NOBITS", 9: "SHT_REL",
           11: "SHT_DYNSYM", 14: "SHT_INIT_ARRAY", 15: "SHT_FINI_ARRAY", 0x70000001: "SHT_ARM_EXIDX", 0x70000003: "SHT_ARM_ATTRIBUTES"}
BIND = {0: "STB_LOCAL", 1: "STB_GLOBAL", 2: "STB_WEAK", 3: "STB_NUM", 10: "STB_LOOS", 12: "STB_HIOS", 13: "STB_LOPROC", 15: "STB_HIPROC"}
TYPE = {0: "STT_NOTYPE", 1: "STT_OBJECT", 2: "STT_FUNC", 3: "STT_SECTION", 4: "STT_FILE", 5: "STT_COMMON", 6: "STT_TLS", 13: "STT_LOPROC", 15: "STT_HIPROC"}
SHNDX = {0: "SHN_UNDEF", 0xFFF1: "SHN_ABS", 0xFFF2: "SHN_COMMON"}
INFO = [{"bind": BIND.get(i >> 4, i >> 4), "type": TYPE.get(i & 15, i & 15)} for i in range(256)]
HEADER = ("sh_name", "sh_type", "sh_flags", "sh_addr", "sh_offset", "sh_size", "sh_link", "sh_info", "sh_addralign", "sh_entsize")


class Symbol(dict):
    """st_name, st_value, st_size, st_info {bind, type}, st_shndx (a section index, or SHN_UNDEF / SHN_ABS / SHN_COMMON)."""
    __slots__ = ("name",)


class Rel(dict):
    """r_offset, r_info, r_info_sym, r_info_type and, in a RELA section, r_addend."""
    __slots__ = ()

    def is_RELA(self):
        return "r_addend" in self


class Section:
    def __init__(self, elf, header, name):
        self.elf, self.header, self.name = elf, header, name

    def __getitem__(self, field):
        return self.header[field]

    def data(self):
        at, n = self["sh_offset"], self["sh_size"]
        return bytes(n) if self["sh_type"] == "SHT_NOBITS" else self.elf.bytes[at:at + n]


class SymbolTableSection(Section):
    _all = None

    def symbols(self):
        if self._all is None:
            strings, self._all = self.elf.get_section(self["sh_link"]).data(), []
            for name, value, size, info, other, shndx in struct.iter_unpack("<IIIBBH", self.data()):
                s = Symbol(st_name=name, st_value=value, st_size=size, st_info=INFO[info], st_other=other, st_shndx=SHNDX.get(shndx, shndx))
                s.name = strings[name:strings.index(b"\0", name)].decode("utf-8", "replace") if name else ""
                self._all.append(s)
        return self._all

    def num_symbols(self):
        return len(self.symbols())

    def get_symbol(self, i):
        return self.symbols()[i]

    def iter_symbols(self):
        return iter(self.symbols())


class RelocationSection(Section):
    _all = None

    def relocations(self):
        if self._all is None:
            if self["sh_type"] == "SHT_RELA":
                self._all = [Rel(r_offset=o, r_info=i, r_info_sym=i >> 8, r_info_type=i & 255, r_addend=a)
                             for o, i, a in struct.iter_unpack("<IIi", self.data())]
            else:
                self._all = [Rel(r_offset=o, r_info=i, r_info_sym=i >> 8, r_info_type=i & 255) for o, i in struct.iter_unpack("<II", self.data())]
        return self._all

    def is_RELA(self):
        return self["sh_type"] == "SHT_RELA"

    def num_relocations(self):
        return len(self.relocations())

    def get_relocation(self, i):
        return self.relocations()[i]

    def iter_relocations(self):
        return iter(self.relocations())


KIND = {"SHT_SYMTAB": SymbolTableSection, "SHT_DYNSYM": SymbolTableSection, "SHT_REL": RelocationSection, "SHT_RELA": RelocationSection}


class ELFFile:
    def __init__(self, file):
        """file: an object open for reading in binary; read whole, so it can be closed afterwards."""
        self.bytes = b = file.read()
        if b[:6] != b"\x7fELF\1\1":
            raise ValueError(f"{getattr(file, 'name', 'object')}: not a little-endian ELF32 file")
        at, = struct.unpack_from("<I", b, 32)
        size, count, names = struct.unpack_from("<HHH", b, 46)
        heads = [dict(zip(HEADER, struct.unpack_from("<10I", b, at + i * size))) for i in range(count)]
        strings = heads[names]["sh_offset"] if heads else 0
        self.sections = []
        for h in heads:
            h["sh_type"] = SH_TYPE.get(h["sh_type"], h["sh_type"])
            o = strings + h["sh_name"]
            self.sections.append(KIND.get(h["sh_type"], Section)(self, h, b[o:b.index(b"\0", o)].decode("utf-8", "replace")))
        self.named = {s.name: s for s in self.sections}   # the last one, where several have the name

    def num_sections(self):
        return len(self.sections)

    def get_section(self, i):
        return self.sections[i]

    def get_section_by_name(self, name):
        return self.named.get(name)

    def iter_sections(self):
        return iter(self.sections)
