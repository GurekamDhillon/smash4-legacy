"""Read single files out of an extracted Smash 4 (Wii U) game with its update. Read-only, nothing is unpacked to disk.

The update's index names every file. A file is taken from the update if it is there, loose or in a package, and from
the base archives dt00 and dt01 otherwise. See docs/presentation/DUMP.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path
import struct
import zlib

PACKED = 0x400          # entry flag: this folder is one package
EMPTY = 0xBBBBBBBB      # an unused row of the index


class Invalid(ValueError):
    pass


def need(ok, where, problem):
    if not ok:
        raise Invalid(f"{where}: {problem}")


def key(name):
    """The base index has no names, only their CRC-32 started from zero."""
    data = bytearray(name.encode("ascii"))
    data[:4] = bytes(~c & 255 for c in data[:4])
    return zlib.crc32(data)


def inflate(data, size, where):
    try:
        stream = zlib.decompressobj()
        data = stream.decompress(data, size + 1)
    except zlib.error as error:
        raise Invalid(f"{where}: {error}") from None
    need(len(data) == size and stream.eof, where, "wrong size")
    return data


def index(raw):
    """{path: (offset in its package, stored size, size, flags)} of an update's resource file. Folders end in a slash."""
    need(raw[:2] == b"RF" and len(raw) > 0x80, "resource", "not an index")
    header = struct.unpack_from("<10I", raw, 4)
    start, entries, size, strings, count = header[0], header[2], header[6], header[7], header[9]
    data = raw[:start] + inflate(raw[start:], size, "resource")

    def u32(at):
        return struct.unpack_from("<I", data, at)[0]

    def text(at):
        at += strings + 4
        return data[at:data.index(b"\0", at)].decode("ascii")

    table = strings + u32(strings) * 0x2000 + 4
    endings = [text(at) for at in struct.unpack_from(f"<{u32(table)}I", data, table + 4)]
    at = entries + u32(entries) * 8 + 4
    at += u32(at) + 4
    files, parents = {}, []
    for offset, name, stored, full, _, flags in struct.iter_unpack("<6I", data[at:at + 24 * count]):
        if offset == EMPTY:
            continue
        place = name & 0xFFFFF
        if name & 0x800000:         # starts like an earlier name: length and distance, then the rest
            low, high = data[strings + 4 + place:strings + 6 + place]
            same = text(place - ((low >> 6) << 8 | high))[:(low & 0x1F) + 4]
            label = same + text(place + 2)
        else:
            label = text(place)
        depth = flags & 0xFF
        need(1 <= depth <= len(parents) + 1, label, "wrong depth in the index")
        parents[depth - 1:] = [label + endings[name >> 24]]
        path = "".join(parents)
        need("\\" not in path and ":" not in path and
             all(part and part not in (".", "..") and not part.endswith((" ", ".")) for part in path.removesuffix("/").split("/")),
             "resource", "unsafe path in index")
        need(path not in files, path, "twice in the index")
        files[path] = offset, stored, full, flags
    return files


class Dump:
    """The two title folders, or their content folders."""

    def __init__(self, game, update):
        def content(folder, inside):
            for path in (Path(folder) / "content" / inside, Path(folder) / inside, Path(folder)):
                if path.is_dir():
                    return path
            raise Invalid(f"{folder}: no such folder")
        self.base, self.patch = content(game, ""), content(update, "patch")
        try:
            table = (self.base / "ls").read_bytes()
            self.files = index((self.patch / "resource").read_bytes())
        except OSError as error:
            raise Invalid(f"{error.filename}: cannot be read") from None
        except (struct.error, IndexError, ValueError) as error:
            raise error if isinstance(error, Invalid) else Invalid("resource: damaged index") from None
        need(len(table) >= 8 and table[:4] == b"of\x02\0" and len(table) == 8 + 16 * struct.unpack_from("<I", table, 4)[0], "ls", "not an index")
        self.base_files = {row[0]: row[1:4] for row in struct.iter_unpack("<IIIHxx", table[8:])}

    def package(self, path):
        """The file, where the data starts in it and where it ends, for a path in the index."""
        loose = self.patch / "data" / path
        if loose.is_file():
            return loose, None, loose.stat().st_size        # its offset in the index is the one it had in a package
        folder = path
        while "/" in folder:
            folder = folder.rsplit("/", 1)[0]
            packed = self.patch / "data" / folder / "packed"
            if packed.is_file():
                return packed, 0, packed.stat().st_size
            if row := self.base_files.get(key(f"data/{folder}/packed")):
                return self.base / f"dt{row[2]:02}", row[0], row[0] + row[1]
        if row := self.base_files.get(key("data/" + path)):
            return self.base / f"dt{row[2]:02}", row[0], row[0] + row[1]
        raise Invalid(f"{path}: not in the game or the update")

    def read(self, path):
        need(path in self.files, path, "not in the index")
        offset, stored, full, _ = self.files[path]
        archive, start, end = self.package(path)
        start = 0 if start is None else start + offset
        need(start + stored <= end, path, "outside its package")
        try:
            with archive.open("rb") as stream:
                stream.seek(start)
                data = stream.read(stored)
        except OSError:
            raise Invalid(f"{archive.name}: cannot be read") from None
        need(len(data) == stored, path, "cut short")
        return data if stored == full else inflate(data, full, path)
