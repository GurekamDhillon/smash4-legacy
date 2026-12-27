"""Put the new outfits into a private copy of the game's file index, as a layer to lay over the update in Legacy.

    python tools/presentation/overlay.py --game "<game folder>" --update "<update folder>" --out private/overlay

Reads the game and the update and never writes to them. The layer has the update's own layout: content/patch/ with the
four index files, the list of patched files, and every package that is new or has something new in it. Needs NumPy.
What it writes is made from the game: keep it in private/. See docs/presentation/OVERLAY.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import bisect
from concurrent.futures import ProcessPoolExecutor
import hashlib
import json
from pathlib import Path
import struct
import sys
import zlib

from dump import Dump, EMPTY, Invalid, OWN, PACKED, need
import recolor
import tables

REGIONS = ("", "us_en", "us_fr", "us_sp")
BLOCK, SEGMENT, LEAST = 128, 0x2000, 1024       # least: smaller files are never compressed
FILL, PAD = b"\xcc", b"\xbb"
SPANS = 0x1000                                  # entry flag: a folder whose row has the size of what is in it


class Index:
    """One resource file. rows has [offset, name, stored, full, time, flags] by path, in the file's own order."""

    def __init__(self, raw, where):
        self.where = where
        need(raw[:2] == b"RF" and len(raw) > BLOCK, where, "not an index")
        head = struct.unpack_from("<10I", raw, 4)
        self.lead = raw[:4]
        start, rows_at, strings_at, count = head[0], head[2], head[7], head[9]
        need((start, rows_at) == (BLOCK, BLOCK), where, "another layout")
        try:
            data = raw[:BLOCK] + zlib.decompress(raw[BLOCK:])
            rows = [list(r) for r in struct.iter_unpack("<6I", data[rows_at:rows_at + 24 * count])]
            segments = struct.unpack_from("<I", data, strings_at)[0]
            self.strings = bytearray(data[strings_at + 4:strings_at + 4 + segments * SEGMENT])
            at = strings_at + 4 + segments * SEGMENT
            endings = struct.unpack_from("<I", data, at)[0]
            self.ending_places = list(struct.unpack_from(f"<{endings}I", data, at + 4))
        except (zlib.error, struct.error) as error:
            raise Invalid(f"{where}: {error}") from None
        self.root, self.rows, parents = rows[0], {}, []
        need(self.root[5] == 0x200, where, "no root")
        for row in rows[1:]:
            depth = row[5] & 0xFF
            need(1 <= depth <= len(parents) + 1 and row[0] != EMPTY, where, "a damaged row")
            parents[depth - 1:] = [self.text(row[1])]
            path = "".join(parents)
            need(path not in self.rows, path, "twice in the index")
            self.rows[path] = row
        self.order = list(self.rows)
        self.made = {}
        self.free = len(self.strings)
        need(self.write() == raw, where, "cannot be written back as it was. Use Python 3.12, whose zlib compresses as the game does")

    def text(self, word):
        def plain(at):
            return bytes(self.strings[at:self.strings.index(0, at)]).decode("ascii")
        at = word & 0xFFFFF
        if word & 0x800000:                     # starts like an earlier name: length and distance, then the rest
            low, high = self.strings[at:at + 2]
            name = plain(at - ((low >> 6) << 8 | high))[:(low & 0x1F) + 4] + plain(at + 2)
        else:
            name = plain(at)
        return name + plain(self.ending_places[word >> 24])

    def word(self, name, like):
        """A name's place in the strings. New ones go to new segments, which a name never crosses."""
        if name not in self.made:
            ending = like >> 24
            own = name.removesuffix(self.text(ending << 24)) if ending else name
            need(own + (self.text(ending << 24) if ending else "") == name, name, "another ending than its model")
            data = own.encode("ascii") + b"\0"
            if self.free // SEGMENT != (self.free + len(data) - 1) // SEGMENT or self.free == len(self.strings):
                self.free = len(self.strings)
                self.strings += bytes(SEGMENT)
            need(self.free + len(data) <= 1 << 20, name, "no room for more names")
            self.strings[self.free:self.free + len(data)] = data
            self.made[name] = ending << 24 | self.free
            self.free += len(data)
        return self.made[name]

    def inside(self, folder):
        """The paths of a folder, itself first."""
        at = self.order.index(folder)
        end = next((i for i in range(at, len(self.order)) if not self.order[i].startswith(folder)), len(self.order))
        return self.order[at:end]

    def drop(self, folder):
        """Take out a folder with all in it. Its names stay among the strings, where they do no harm."""
        for path in self.inside(folder):
            del self.rows[path]
        self.order = [p for p in self.order if p in self.rows]

    def add(self, path, like, offset, stored, full):
        """A row like another one, at its place in the order. Its folder is there already."""
        need(path not in self.rows, path, "is there already")
        parent, name = split(path)
        own = self.inside(parent) if parent else self.order
        at = self.order.index(own[0]) if own else 0
        place = at + bisect.bisect_left(own, path)
        flags = self.rows[like][5]
        need(flags & 0xFF == path.rstrip("/").count("/") + 1, path, "another depth than its model")
        self.order.insert(place, path)
        self.rows[path] = [offset, self.word(name, self.rows[like][1]), stored, full, 0, flags]

    def write(self):
        rows = b"".join(struct.pack("<6I", *row) for row in [self.root, *(self.rows[p] for p in self.order)])
        strings = struct.pack("<I", len(self.strings) // SEGMENT) + self.strings
        strings += struct.pack(f"<{len(self.ending_places) + 1}I", len(self.ending_places), *self.ending_places)
        body = fill(rows, PAD) + fill(strings, PAD)
        packed = zlib.compress(body)
        head = struct.pack("<10I", BLOCK, 0, BLOCK, len(rows), 0, len(packed), len(body), BLOCK + len(fill(rows, PAD)), len(strings), len(self.order) + 1)
        return (self.lead + head).ljust(BLOCK, b"\xaa") + packed


def fill(data, byte):
    return bytes(data) + byte * (-len(data) % BLOCK)


def split(path):
    """The folder with its slash, and the name with its own if it has one."""
    parent, _, name = path.rstrip("/").rpartition("/")
    return parent + "/" if parent else "", name + ("/" if path.endswith("/") else "")


def squeeze(data):
    """(stored, size) as the game's own packages have it."""
    small = zlib.compress(data) if len(data) >= LEAST else data
    return (small if len(small) < len(data) else data), len(data)


def lay(entries):
    """A package from [(path, None for a folder or (stored, size))]: its bytes and {path: (offset, stored, size)}."""
    out, end, places, inner = bytearray(), 0, {}, {}
    for path, content in entries:
        if content is None:
            places[path] = len(out), 0, 0
            inner[path] = 0
            out += FILL * BLOCK
            end = len(out)
            continue
        stored, size = content
        places[path] = len(out), len(stored), size
        out += stored
        end = len(out)
        # At least half a block apart, as in the game. An empty file takes two blocks.
        room = -end % BLOCK
        out += FILL * (2 * BLOCK if not stored else room + BLOCK if room < BLOCK // 2 else room)
        for folder in inner:
            if path.startswith(folder):
                inner[folder] += size - len(stored)
                places[folder] = places[folder][0], end - places[folder][0], 0
    for folder, more in inner.items():          # a folder's size counts what lies between its files too
        start, stored, _ = places[folder]
        places[folder] = start, stored, stored + more
    return bytes(out[:end]), places


def listed(raw):
    """The names in a patchlist, and what comes before them."""
    count = struct.unpack_from("<I", raw, 4)[0]
    need(raw[2:4] == b"PL" and len(raw) == BLOCK * (1 + count), "patchlist", "another layout")
    return raw[:BLOCK], [raw[at:at + BLOCK].split(b"\0")[0].decode("ascii") for at in range(BLOCK, len(raw), BLOCK)]


def with_names(raw, new):
    head, names = listed(raw)
    for name in new:
        if name in names:
            continue
        group = name.split("/")[0]
        own = [i for i, other in enumerate(names) if other.split("/")[0] == group and "/" in other]
        need(own, name, "no place in the patchlist")
        at = own[0] + bisect.bisect_left([names[i].upper() for i in own], name.upper())
        names.insert(at, name)
    need(all(len(n) < BLOCK for n in names), "patchlist", "a name is too long")
    return head[:4] + struct.pack("<I", len(names)) + head[8:] + b"".join(n.encode().ljust(BLOCK, b"\0") for n in names)


def outfit(game, update, fighter, two):
    """Everything new of one fighter: whole packages for its two bodies, and files to go into packages that exist."""
    dump = Dump(game, update)
    own = recolor.Fighter(dump, fighter)
    packages, files = {}, {}                    # {folder: (like, bytes, places)}, {path: (like, stored, size)}
    for slot, recipe in enumerate(two, recolor.FIRST):
        old = recipe["from"]
        for start, content in groups(own.costume(recipe, slot)).items():
            kind, part = ("l", "body") if start == "l" else ("c", start.removeprefix("parts/") if start != "c" else "body")
            base = f"fighter/{fighter}/model/{part}/"
            source, target = f"{base}{kind}{old:02}/", f"{base}{kind}{slot:02}/"
            paths = [p for p in dump.files if p.startswith(source)]
            need({p[len(source):] for p in paths if not p.endswith("/")} == content.keys(), target, "other files than its model")
            entries = [(target + p[len(source):], None if p.endswith("/") else squeeze(content[p[len(source):]])) for p in paths]
            if dump.files[source][3] & PACKED:
                data, places = lay(entries)
                packages[target] = source, data, places
            else:
                files |= {path: (source + path[len(target):], body) for path, body in entries}
        pictures = {**{name.removesuffix(".nut"): data for name, data in own.portraits(recipe, slot).items()},
                    "stock_90": own.picture("stock_90", recipe, slot)}
        for kind, data in pictures.items():
            like = own.pictures[kind][old]
            folder, name = split(like)
            path = folder + name.replace(f"_{old + 1:02}.", f"_{slot + 1:02}.")
            # The names of the Koopalings and Villagers are pictures too, and French and Spanish have their own.
            files[path] = like, None if kind.startswith("chrn") else squeeze(data)
    return packages, files


def groups(costume):
    out = {}
    for name, data in costume.items():
        parts = name.split("/")
        start = "/".join(parts[:2]) if parts[0] == "parts" else parts[0]
        out.setdefault(start, {})[name[len(start) + 1:]] = data
    return out


def stored(dump, folder):
    """{path: (stored, size)} of a package as it is, and whether the region has its own."""
    name = folder.rstrip("/") + "/packed"
    region = f"data{dump.region}/{name}"
    own = bool(dump.region) and bool(dump.files[folder][3] & OWN) and dump.find(region) is not None
    found = dump.find(region if own else f"data/{name}")
    need(found, folder, "is no package")
    archive, start, end = found
    with archive.open("rb") as stream:
        stream.seek(start or 0)
        data = stream.read(end - (start or 0))
    return data, own


def package_of(dump, path):
    folder = path
    while folder:
        folder = split(folder)[0]
        if folder in dump.files and dump.files[folder][3] & PACKED:
            return folder
    raise Invalid(f"{path}: is in no package")


def widen(index, folder, data, new):
    """The package with new files in it: its bytes, after the rows of the index have been set."""
    def body(path):
        offset, _, size, full, _, _ = index.rows[path]
        need(offset + size <= len(data), path, "outside its package")
        return data[offset:offset + size], full

    paths = index.inside(folder)
    entries = [(p, None if p.endswith("/") else body(p)) for p in paths]
    again, places = lay(entries)
    need(again == data and all(places[p] == (index.rows[p][0], *index.rows[p][2:4]) for p in paths), folder, "is not laid out as expected")
    contents = dict(entries)
    for path, (like, content) in new.items():
        index.add(path, like, 0, 0, 0)
        contents[path] = None if path.endswith("/") else content or contents[like]
    made, places = lay([(p, contents[p]) for p in index.inside(folder)])
    for path, (offset, size, full) in places.items():
        index.rows[path][0], index.rows[path][2], index.rows[path][3] = offset, size, full
    return made


def swap(index, folder, data, path, content):
    """The package with one file replaced in its place, so nothing else moves."""
    offset, _, old, old_full, _, _ = index.rows[path]
    size, full = len(content[0]), content[1]
    after = min((r[0] for p in index.inside(folder) if (r := index.rows[p])[0] > offset), default=len(data))
    need(offset + size + BLOCK // 2 <= after and full == old_full, path, "does not fit where the old one was")
    index.rows[path][2] = size
    parent = split(path)[0]
    while parent.startswith(folder):
        need(index.rows[parent][5] & SPANS, parent, "a folder without a size")
        index.rows[parent][3] += old - size
        parent = split(parent)[0]
    return data[:offset] + content[0] + FILL * (after - offset - size) + data[after:]


def build(game, update, recipes, workers=8):
    """{path under content/patch: bytes}, one at a time as (path, bytes)."""
    with ProcessPoolExecutor(max_workers=workers) as pool:
        jobs = [pool.submit(outfit, game, update, f, two) for f, two in recipes.items()]
        packages, files = {}, {}
        for job in jobs:
            more = job.result()
            packages |= more[0]
            files |= more[1]
    dumps = {r: Dump(game, update, region=r) for r in REGIONS}
    indexes = {r: Index(d.patched("resource" + d.region).read_bytes(), "resource" + d.region) for r, d in dumps.items()}
    names = []
    for folder, (like, data, places) in packages.items():
        names.append(f"data/{folder}packed")
        yield names[-1], data
        for index in indexes.values():
            if folder in index.rows:            # Roy has a ninth body that no costume uses. The new one takes its place
                need(index.rows[folder][5] & PACKED, folder, "is there, but not as a package")
                index.drop(folder)
            for path, place in places.items():
                index.add(path, like + path[len(folder):], *place)
    into = {}
    for path, row in files.items():
        into.setdefault(package_of(dumps[""], row[0]), {})[path] = row
    table = tables.with_new_slots(dumps[""].read(tables.CHARACTERS), recipes)
    for region, dump in dumps.items():
        need(dump.read(tables.CHARACTERS) == dumps[""].read(tables.CHARACTERS), dump.region, "has another costume table")
        for folder, new in into.items():
            need(package_of(dump, next(iter(new.values()))[0]) == folder, folder, "is another package in " + dump.region)
            data, own = stored(dump, folder)
            made = widen(indexes[region], folder, data, new)
            if own or not region:
                names.append(f"data{dump.region if own else ''}/{folder}packed")
                yield names[-1], made
        folder = package_of(dump, tables.CHARACTERS)
        data, own = stored(dump, folder)
        need(own or not region, folder, "is not the region's own")
        names.append(f"data{dump.region}/{folder}packed")
        yield names[-1], swap(indexes[region], folder, data, tables.CHARACTERS, squeeze(table))
        yield "resource" + dump.region, indexes[region].write()
    yield "patchlist", with_names(dumps[""].patched("patchlist").read_bytes(), names)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--game", type=Path, required=True, help="extracted base game")
    parser.add_argument("--update", type=Path, required=True, help="extracted update")
    parser.add_argument("--out", type=Path, required=True, help="a new folder for the layer")
    args = parser.parse_args(argv)
    try:
        recolor.check_output(args.out, folder=True)
        need(not args.out.exists() or not any(args.out.iterdir()), "--out", "is not empty")
        for title in (args.game, args.update):
            need(not args.out.resolve().is_relative_to(title.resolve()), "--out", "is inside the game")
        patch, files = args.out / "content/patch", {}
        for name, data in build(args.game, args.update, recolor.recipes()):
            recolor.publish(patch / name, data)
            files[name] = {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        # Last, so that a layer without it is not finished. The host can tell the update it was made for.
        dump = Dump(args.game, args.update)
        over = {n: hashlib.sha256((dump.patch / n).read_bytes()).hexdigest() for n in sorted(files) if (dump.patch / n).is_file()}
        text = json.dumps({"schema": "s4-overlay-1", "profile": "legacy", "over": over, "files": dict(sorted(files.items()))}, indent=1)
        recolor.publish(args.out / "overlay.json", text.encode())
    except (Invalid, OSError) as error:
        print(f"Cannot be used. {error}", file=sys.stderr)
        return 2
    print(f"{len(files)} files, {sum(f['size'] for f in files.values()) / 1e6:.0f} MB. {len(over)} of them replace one of the update.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
