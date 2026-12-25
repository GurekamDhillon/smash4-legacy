"""Reads a Wii U .rpx: sections, symbols, imports and relocations.

Relocations are applied with every section at its own address, the way the console's loader leaves
them. SPDX-License-Identifier: GPL-3.0-or-later
"""
import hashlib, struct, zlib
from array import array
import sys

PROGBITS, SYMTAB, RELA, NOBITS = 1, 2, 4, 8
RPL_EXPORTS, RPL_IMPORTS, RPL_FILEINFO = 0x80000001, 0x80000002, 0x80000004
F_ALLOC, F_EXEC, F_ZLIB = 2, 4, 0x08000000
R_NONE, R_ADDR32, R_LO, R_HI, R_HA, R_REL24, R_REL14 = 0, 1, 4, 5, 6, 10, 11
STT_FUNC = 2

DATA_IMPORT_BASE = 0x01000000   # our own slots for imported variables, below the game's code
DATA_IMPORT_SLOT = 0x1000


class RpxError(Exception):
    pass


class Section:
    __slots__ = ("index", "name", "type", "flags", "addr", "size", "link", "info", "entsize", "data")

    def contains(self, a):
        return self.addr <= a < self.addr + self.size

    @property
    def is_code(self):
        return bool(self.flags & F_EXEC) and self.type == PROGBITS and self.size > 0


class Import:
    __slots__ = ("module", "name", "stub", "is_data", "addr")

    def __init__(self, module, name, stub, is_data):
        self.module, self.name, self.stub, self.is_data, self.addr = module, name, stub, is_data, stub


class Rpx:
    def __init__(self, raw):
        if raw[:6] != b"\x7fELF\x01\x02" or struct.unpack(">H", raw[18:20])[0] != 20:
            raise RpxError("not a big-endian PowerPC RPX")
        self.sha1 = hashlib.sha1(raw).hexdigest()
        self.entry = struct.unpack(">I", raw[24:28])[0]
        table = struct.unpack(">I", raw[32:36])[0]
        entsize, count, names = struct.unpack(">HHH", raw[46:52])
        if entsize != 40 or table + count * 40 > len(raw):
            raise RpxError("bad section table")
        self.sections = []
        name_offsets = []
        for i in range(count):
            h = struct.unpack(">10I", raw[table + i * 40:table + i * 40 + 40])
            s = Section()
            s.index, s.type, s.flags, s.addr, s.size = i, h[1], h[2], h[3], h[5]
            s.link, s.info, s.entsize = h[6], h[7], h[9]
            s.data = b""
            if s.type not in (0, NOBITS):
                body = raw[h[4]:h[4] + h[5]]
                if len(body) != h[5]:
                    raise RpxError("section %d is cut short" % i)
                if s.flags & F_ZLIB:
                    want = struct.unpack(">I", body[:4])[0]
                    body = zlib.decompress(body[4:])
                    if len(body) != want:
                        raise RpxError("section %d has the wrong size after unpacking" % i)
                s.data = bytearray(body)
                s.size = len(body)
            self.sections.append(s)
            name_offsets.append(h[0])
        for s, off in zip(self.sections, name_offsets):
            s.name = self._str(self.sections[names], off)
        self.code = sorted((s for s in self.sections if s.is_code), key=lambda s: s.addr)
        self.functions = {}      # address -> size, from sized function symbols
        self.imports = []
        self.import_at = {}      # address (stub, or our data slot) -> index in imports
        self.rel24 = {}          # call site -> absolute target
        self.code_refs = []      # (site, target): addresses inside code that something stores or builds
        self._symbols()
        self._relocations()
        self.exports = {}
        for s in self.sections:
            if s.type == RPL_EXPORTS and len(s.data) >= 8:
                for i in range(struct.unpack(">I", s.data[:4])[0]):
                    addr, name = struct.unpack(">II", s.data[8 + i * 8:16 + i * 8])
                    self.exports[self._str(s, name & 0x7FFFFFFF)] = addr
        info = [s for s in self.sections if s.type == RPL_FILEINFO and len(s.data) >= 0x30]
        # small-data pointers (r13, r2) and the main thread's stack size
        self.sda, self.sda2, self.stack = struct.unpack(">3I", info[0].data[0x24:0x30]) if info else (0, 0, 0x10000)
        self.words = {s.addr: self._words(s) for s in self.code}

    @staticmethod
    def _str(table, off):
        return bytes(table.data[off:table.data.index(b"\0", off)]).decode("latin-1")

    @staticmethod
    def _words(s):
        w = array("I")
        if w.itemsize != 4:
            raise RpxError("this Python has no 32-bit array type")
        w.frombytes(bytes(s.data[:len(s.data) & ~3]))
        if sys.byteorder == "little":
            w.byteswap()
        return w

    def code_section(self, a):
        for s in self.code:
            if s.contains(a):
                return s
        return None

    def _symbols(self):
        tabs = [s for s in self.sections if s.type == SYMTAB]
        if len(tabs) > 1:
            raise RpxError("more than one symbol table")
        self.values = array("Q")
        self.symtab = tabs[0].index if tabs else None
        if not tabs:
            return
        tab, strings = tabs[0], self.sections[tabs[0].link]
        slots = {}
        rows = list(struct.iter_unpack(">IIIBBH", tab.data))
        for name, value, size, info, _, sec in rows:
            if not 0 < sec < len(self.sections):
                continue
            s = self.sections[sec]
            if s.type == RPL_IMPORTS:
                if name and info & 15 != 3 and value not in slots:
                    module = s.name.split("_", 1)[-1]
                    if module.endswith(".rpl"):
                        module = module[:-4]
                    imp = Import(module, self._str(strings, name), value, s.name.startswith(".dimport_"))
                    if imp.is_data:
                        imp.addr = DATA_IMPORT_BASE + sum(i.is_data for i in self.imports) * DATA_IMPORT_SLOT
                    slots[value] = imp.addr
                    self.import_at[imp.addr] = len(self.imports)
                    self.imports.append(imp)
            elif info & 15 == STT_FUNC and s.is_code and s.contains(value) and size:
                self.functions[value] = max(size, self.functions.get(value, 0))
        for _, value, _, _, _, sec in rows:
            if 0 < sec < len(self.sections) and self.sections[sec].type == RPL_IMPORTS:
                value = slots.get(value, value)     # unnamed copies of an import share its slot
            self.values.append(value)

    def _relocations(self):
        for rel in self.sections:
            if rel.type != RELA:
                continue
            if rel.link != self.symtab or rel.info >= len(self.sections) or len(rel.data) % 12:
                raise RpxError("bad relocation section " + rel.name)
            target = self.sections[rel.info]
            if not target.flags & F_ALLOC:
                continue
            data, base, values = target.data, target.addr, self.values
            for site, info, addend in struct.iter_unpack(">IIi", rel.data):
                kind = info & 255
                if kind == R_NONE:
                    continue
                v = (values[info >> 8] + addend) & 0xFFFFFFFF
                o = site - base
                if not 0 <= o < len(data):
                    raise RpxError("relocation at %08X is outside its section" % site)
                if kind == R_ADDR32:
                    struct.pack_into(">I", data, o, v)
                elif kind == R_LO:
                    struct.pack_into(">H", data, o, v & 0xFFFF)
                elif kind == R_HI:
                    struct.pack_into(">H", data, o, v >> 16)
                elif kind == R_HA:
                    struct.pack_into(">H", data, o, ((v + 0x8000) >> 16) & 0xFFFF)
                elif kind in (R_REL24, R_REL14):
                    # An imported function is too far for the instruction, so the target is kept aside.
                    self.rel24[site] = v
                    limit, mask = (0x2000000, 0x03FFFFFC) if kind == R_REL24 else (0x8000, 0xFFFC)
                    d = v - site
                    if -limit <= d < limit:
                        w = struct.unpack_from(">I", data, o)[0]
                        struct.pack_into(">I", data, o, (w & ~mask) | (d & mask))
                    continue
                else:
                    raise RpxError("relocation type %d at %08X is not supported" % (kind, site))
                # LO counts on its own: one lis can serve several addi, each with a different target.
                if self.code_section(v):
                    self.code_refs.append((site & ~3, v))
