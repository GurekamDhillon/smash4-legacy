"""Builds small RPX files for the tests, so no game file is needed.
SPDX-License-Identifier: GPL-3.0-or-later"""
import struct, zlib


class Builder:
    def __init__(self):
        self.sections = [("", 0, 0, 0, b"", 0, 0, 0, 0)]
        self.symbols = [(0, 0, 0, 0, 0)]
        self.strings = bytearray(b"\0")

    def name(self, text):
        at = len(self.strings)
        self.strings += text.encode() + b"\0"
        return at

    def section(self, name, kind, flags, addr, data, link=0, info=0, entsize=0, size=None):
        self.sections.append((name, kind, flags, addr, data, link, info, entsize, len(data) if size is None else size))
        return len(self.sections) - 1

    def symbol(self, name, value, size, info, section):
        self.symbols.append((self.name(name) if name else 0, value, size, info, section))
        return len(self.symbols) - 1

    def write(self, path, entry, symtab_index=None):
        """Relocation sections must link to the section number this writes the symbols at: `next_index`."""
        strtab = len(self.sections) + 1
        self.section(".symtab", 2, 0, 0, b"".join(struct.pack(">IIIBBH", n, v, s, i, 0, x) for n, v, s, i, x in self.symbols), strtab, 0, 16)
        self.section(".strtab", 3, 0, 0, bytes(self.strings))
        names, offsets = bytearray(b"\0"), []
        for s in self.sections + [(".shstrtab",)]:
            offsets.append(len(names) if s[0] else 0)
            if s[0]:
                names += s[0].encode() + b"\0"
        self.section(".shstrtab", 3, 0, 0, bytes(names))
        out = bytearray(b"\x7fELF\x01\x02\x01\xca\xfe" + b"\0" * 7)
        out += struct.pack(">HHIIIIIHHHHHH", 0xFE01, 20, 1, entry, 0, 52, 0, 52, 0, 0, 40, len(self.sections), len(self.sections) - 1)
        body, table = bytearray(), bytearray()
        base = 52 + 40 * len(self.sections)
        for (name, kind, flags, addr, data, link, info, entsize, size), off in zip(self.sections, offsets):
            if kind not in (0, 8) and data and kind != 3:       # compressed, as in the game
                data, flags = struct.pack(">I", len(data)) + zlib.compress(bytes(data)), flags | 0x08000000
                size = len(data)
            table += struct.pack(">10I", off, kind, flags, addr, base + len(body) if kind else 0, size, link, info, 32, entsize)
            if kind != 8:
                body += data
        with open(path, "wb") as f:
            f.write(out + table + body)
