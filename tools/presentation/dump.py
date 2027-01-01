"""Read single files out of an extracted Smash 4 (Wii U) game with its update. Read-only, nothing is unpacked to disk.

The update's index names every file. A file is taken from the update if it is there, loose or in a package, and from
the base archives dt00 and dt01 otherwise. See docs/presentation/DUMP.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path
import struct
import zlib

PACKED = 0x400          # entry flag: this folder is one package
OWN = 0x800             # and this: a region may have its own, and the main one counts if it has not
EMPTY = 0xBBBBBBBB      # what lies after the last row of the index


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
    files, parents = {}, []             # the first row is the root, which has no name
    for offset, name, stored, full, _, flags in struct.iter_unpack("<6I", data[entries + 24:entries + 24 * count]):
        need(offset != EMPTY, "resource", "fewer rows than it says")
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
    """The two title folders, or their content folders. An overlay lies over the update. A region such as us_fr has an
    index of its own, and some packages of its own."""

    def __init__(self, game, update, overlay=None, region=""):
        def content(folder, inside):
            for path in (Path(folder) / "content" / inside, Path(folder) / inside, Path(folder)):
                if path.is_dir():
                    return path
            raise Invalid(f"{folder}: no such folder")
        self.base, self.patch = content(game, ""), content(update, "patch")
        self.layers = [content(overlay, "patch"), self.patch] if overlay else [self.patch]
        self.region = f"({region})" if region else ""
        self._load_indexes()

    def _load_indexes(self):
        try:
            table = (self.base / "ls").read_bytes()
            self.files = index(self.patched("resource" + self.region).read_bytes())
        except OSError as error:
            raise Invalid(f"{error.filename}: cannot be read") from None
        except (struct.error, IndexError, ValueError) as error:
            raise error if isinstance(error, Invalid) else Invalid("resource: damaged index") from None
        need(len(table) >= 8 and table[:4] == b"of\x02\0" and len(table) == 8 + 16 * struct.unpack_from("<I", table, 4)[0], "ls", "not an index")
        self.base_files = {row[0]: row[1:4] for row in struct.iter_unpack("<IIIHxx", table[8:])}

    def patched(self, name):
        """The file of this name in the overlay or the update."""
        return next((layer / name for layer in self.layers if (layer / name).is_file()), self.patch / name)

    def folders(self, path):
        """The data folders to look in, first the region's."""
        row = self.files.get(path)
        return ["data" + self.region, "data"] if self.region and row and row[3] & OWN else ["data"]

    def find(self, name):
        """One file by its full name, as package gives it, or None."""
        path = self.patched(name)
        if path.is_file():
            return path, None, path.stat().st_size
        if row := self.base_files.get(key(name)):
            return self.base / f"dt{row[2]:02}", row[0], row[0] + row[1]
        return None

    def package(self, path):
        """The file, where the data starts in it and where it ends, for a path in the index."""
        for data in self.folders(path):
            loose = self.patched(f"{data}/{path}")
            if loose.is_file():
                return loose, None, loose.stat().st_size    # its offset in the index is the one it had in a package
        folder = path
        while "/" in folder:
            folder = folder.rsplit("/", 1)[0]
            for data in self.folders(folder + "/"):
                if found := self.find(f"{data}/{folder}/packed"):
                    return found[0], found[1] or 0, found[2]
        for data in self.folders(path):
            if found := self.find(f"{data}/{path}"):
                return found
        raise Invalid(f"{path}: not in the game or the update")

    def read(self, path):
        need(path in self.files, path, "not in the index")
        offset, stored, full, _ = self.files[path]
        archive, start, end = self.package(path)
        start = 0 if start is None else start + offset
        need(start + stored <= end, path, "outside its package")
        data = self._read_range(archive, start, stored)
        need(len(data) == stored, path, "cut short")
        return data if stored == full else inflate(data, full, path)

    @staticmethod
    def _read_range(archive, start, size):
        try:
            with archive.open("rb") as stream:
                stream.seek(start)
                return stream.read(size)
        except OSError:
            raise Invalid(f"{archive.name}: cannot be read") from None
