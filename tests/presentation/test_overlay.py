"""The overlay on a made-up game with one region that has packages of its own. No game file is needed. Needs NumPy.

    python tests/presentation/test_overlay.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock
import zlib

try:
    import numpy  # noqa: F401
except ImportError:
    raise unittest.SkipTest("needs NumPy") from None

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[1] / "tools/presentation"), str(HERE)]
import dump  # noqa: E402
import overlay  # noqa: E402
import recolor  # noqa: E402
import tables  # noqa: E402
import test_recolor  # noqa: E402
import test_tables  # noqa: E402

DIR, PACK, FILE, REGION = 0x1A00, 0x1E00, 0x800, "us_xx"
RECIPES = {"hero": [{"from": 1, "turn": 120, "learn": [0, 1, 2]}, {"from": 3, "turn": 60, "learn": [0, 1, 2, 3]}]}
LEFT_OVER = "fighter/hero/model/body/c08/"      # as Roy has one
NAMES = [f"chrn_11/chrn_11_Hero_{n:02}.nut" for n in range(1, 9)]


class Shared(test_recolor.Fake):
    """The made-up fighter, with a gun for each costume, eight pictures of its name, and the costume table."""

    def __init__(self):
        super().__init__()
        for slot in range(8):
            start = f"fighter/hero/model/gun/c{slot:02}/"
            name = 0x40631000 + slot * 128
            gun = test_recolor.nut((name + 3, 0, 64, 64, 0x40000, 0))
            test_recolor.fill(gun, test_recolor.textures.parse(gun, "gun")[0], lambda y, x, c=self.shirts[slot]: c)
            self.files |= {start + "model.nut": bytes(gun), start + "model.nud": bytes(test_recolor.nud(name + 3)), start + "sub/more.bin": b"m"}
            self.files["ui/replace/chr/" + NAMES[slot]] = b"name %d" % slot
        self.files[tables.CHARACTERS] = test_tables.table()
        self.files["param/ui/zz.bin"] = b"after it"
        self.files["readme.txt"] = b"alone"
        self.files |= {LEFT_OVER + "model.nut": b"nobody wears it", LEFT_OVER + "old.bin": b"not in the others"}


def packages(files):
    """{folder: its files}, packed as the game does: each costume, the gun, each kind of picture and param."""
    out = {}
    for path in files:
        parts = path.split("/")
        if len(parts) == 1:
            continue
        depth = 5 if parts[0] == "fighter" and parts[3] == "body" else 4 if parts[0] == "fighter" else 4 if parts[0] == "ui" else 1
        out.setdefault("/".join(parts[:depth]) + "/", []).append(path)
    return out


def index(files, inside, own=(), region=False):
    """A resource file by hand: rows in order, names in segments, one of them given as a reference to another."""
    folders = {"/".join(p.split("/")[:n]) + "/" for p in files for n in range(1, p.count("/") + 1)}
    names, places, rows = bytearray(b"\0.nut\0"), {}, []
    first = None
    for path in sorted(folders | set(files)):
        name = path.rstrip("/").split("/")[-1] + ("/" if path.endswith("/") else "")
        ending = 1 if name.endswith(".nut") else 0
        plain = name.removesuffix(".nut") if ending else name
        if name not in places:
            if plain == "chr_13_Hero_05":           # as long a start as it shares with an earlier one
                back = len(names) - first
                places[name] = ending << 24 | 0x800000 | len(names)
                names += bytes([11 - 4 | back >> 8 << 6, back & 255]) + b"_05\0"
            else:
                if plain == "chr_13_Hero_01":
                    first = len(names)
                places[name] = ending << 24 | len(names)
                names += plain.encode() + b"\0"
        depth = path.rstrip("/").count("/") + 1
        offset, stored, full = inside.get(path, (0, 0, 0))
        flags = FILE | (0x400 if path == "readme.txt" else 0)
        if path.endswith("/"):
            package = next((p for p in inside if p.endswith("/") and inside[p][0] == 0 and p == path and path in PACKS), None)
            flags = PACK if package else DIR if path in inside else 0xA00
            # The gun may have one of the region's own, but has not, as many packages of the game.
            if region and package and path not in own and "/gun/" not in path:
                flags &= ~0x800
        rows.append((offset, places[name], stored, full, 0, flags | depth))
    names = names.ljust(0x2000, b"\0")
    body = struct.pack("<6I", 0, 0, 0, 0, 0, 0x200) + b"".join(struct.pack("<6I", *r) for r in rows)
    strings = struct.pack("<I", 1) + names + struct.pack("<3I", 2, 0, 1)
    data = body + b"\xbb" * (-len(body) % 128)
    at = 128 + len(data)
    data += strings + b"\xbb" * (-len(strings) % 128)
    packed = zlib.compress(data)
    head = b"RF\6\0" + struct.pack("<10I", 128, 0, 128, len(body), 0, len(packed), len(data), at, len(strings), len(rows) + 1)
    return head.ljust(128, b"\xaa") + packed


def package(folder, files):
    """The bytes and places of one package, by hand and not with overlay.lay."""
    paths = sorted({p for f in files for p in [f, *("/".join(f.split("/")[:n]) + "/" for n in range(folder.count("/"), f.count("/") + 1))]})
    out, at, end = b"", {}, 0
    for path in paths:
        at[path] = [len(out), 0, 0]
        if path.endswith("/"):
            out += b"\xcc" * 128
            continue
        data = files[path]
        small = zlib.compress(data) if len(data) >= 1024 else data
        small = min(small, data, key=len)
        at[path][1:] = len(small), len(data)
        out += small
        end = len(out)
        gap = (128 - end % 128) % 128
        out += b"\xcc" * (gap if gap >= 64 else gap + 128)
    for path in paths:
        if path.endswith("/"):
            own = [p for p in paths if p.startswith(path) and not p.endswith("/")]
            at[path][1] = max(at[p][0] + at[p][1] for p in own) - at[path][0]
            at[path][2] = at[path][1] + sum(at[p][2] - at[p][1] for p in own)
    return out[:end], {p: tuple(v) for p, v in at.items()}


PACKS = set(packages(Shared().files))


class Game:
    def __init__(self, folder):
        self.files = Shared().files
        self.foreign = self.files | {"ui/replace/chr/" + n: b"nom %d" % i for i, n in enumerate(NAMES)}
        self.game, self.update = folder / "game", folder / "update"
        base, patch = self.game / "content", self.update / "content/patch"
        base.mkdir(parents=True)
        table, archive, listed = [], bytearray(), []

        def put(name, data, in_patch):
            if in_patch:
                (patch / name).parent.mkdir(parents=True, exist_ok=True)
                (patch / name).write_bytes(data)
                listed.append(name)
            else:
                table.append((dump.key(name), len(archive), len(data), 0))
                archive.extend(data)

        inside, there = {}, {}
        for folder_name, own in packages(self.files).items():
            data, places = package(folder_name, {p: self.files[p] for p in own})
            inside |= places
            put(f"data/{folder_name}packed", data, folder_name == "param/")
        there |= inside
        for folder_name in ("param/", "ui/replace/chr/chrn_11/"):       # what the region has for itself
            data, places = package(folder_name, {p: self.foreign[p] for p in packages(self.files)[folder_name]})
            there |= places
            put(f"data({REGION})/{folder_name}packed", data, folder_name == "param/")
        put("data/readme.txt", b"alone", False)
        inside["readme.txt"] = there["readme.txt"] = 0, 5, 5
        (base / "dt00").write_bytes(archive)
        (base / "ls").write_bytes(b"of\2\0" + struct.pack("<I", len(table)) + b"".join(struct.pack("<IIIHH", *r, 0) for r in sorted(table)))
        put("resource", index(self.files, inside), True)
        put(f"resource({REGION})", index(self.files, there, ("param/", "ui/replace/chr/chrn_11/"), True), True)
        names = sorted(n for n in listed if "/" in n) + sorted(n for n in listed if "/" not in n)
        (patch / "patchlist").write_bytes((b"\1\0PL" + struct.pack("<I", len(names))).ljust(128, b"\7") + b"".join(n.encode().ljust(128, b"\0") for n in names))
        self.patch = patch


class Overlay(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.folder = Path(folder.name).resolve()
        cls.made = Game(cls.folder)
        for patch in (mock.patch.object(overlay, "REGIONS", ("", REGION)), mock.patch.object(recolor, "recipes", lambda: RECIPES),
                      mock.patch.object(tables, "with_new_slots", lambda data, recipes: cls.table(data)),
                      mock.patch.object(overlay, "ProcessPoolExecutor", Inline)):
            patch.start()
            cls.addClassCleanup(patch.stop)
        cls.before = cls.state()
        cls.out = cls.folder / "overlay"
        cls.said = cls.program(cls.out)

    @staticmethod
    def table(data):
        return bytes(data).replace(b"\1\x08", b"\1\x0a", 3)      # three of them have ten slots

    @classmethod
    def state(cls):
        return {p: p.read_bytes() for t in (cls.made.game, cls.made.update) for p in t.rglob("*") if p.is_file()}

    @classmethod
    def program(cls, out, *extra):
        text = io.StringIO()
        with contextlib.redirect_stdout(text), contextlib.redirect_stderr(text):
            code = overlay.main(["--game", str(cls.made.game), "--update", str(cls.made.update), "--out", str(out), *extra])
        return code, text.getvalue()

    def dump(self, region="", layer=True):
        return dump.Dump(self.made.game, self.made.update, self.out if layer else None, region)

    def test_the_original_is_untouched(self):
        self.assertEqual(self.said[0], 0, self.said[1])
        self.assertEqual(self.state(), self.before)

    def test_index_is_written_back_as_it_was(self):
        for name in ("resource", f"resource({REGION})"):
            raw = (self.made.patch / name).read_bytes()
            made = overlay.Index(raw, name)
            self.assertEqual(made.write(), raw)
            self.assertIn("ui/replace/chr/chr_13/chr_13_Hero_05.nut", made.rows)
            with self.assertRaises(dump.Invalid):
                overlay.Index(raw[:-20], name)
            with self.assertRaisesRegex(dump.Invalid, "written back"):      # says the same, but not as the game does
                overlay.Index(raw[:128] + zlib.compress(zlib.decompress(raw[128:]), 1), name)

    def test_everything_old_reads_as_before(self):
        for region, files in (("", self.made.files), (REGION, self.made.foreign)):
            old, new = self.dump(region, False), self.dump(region)
            kept = [p for p in new.files if p in old.files and not p.startswith(LEFT_OVER)]
            self.assertEqual(kept, [p for p in old.files if not p.startswith(LEFT_OVER)])
            self.assertEqual([new.files[p][3] for p in kept], [old.files[p][3] for p in kept])
            for path, data in files.items():
                self.assertEqual(old.read(path), data, path)
                if path.startswith(LEFT_OVER):
                    continue
                self.assertEqual(new.read(path), self.table(data) if path == tables.CHARACTERS else data, path)
            self.assertTrue(self.table(files[tables.CHARACTERS]) != files[tables.CHARACTERS])

    def test_new_outfits_are_all_there(self):
        fighter = recolor.Fighter(self.dump(layer=False), "hero")
        for region in ("", REGION):
            new, count = self.dump(region), 0
            for slot, recipe in enumerate(RECIPES["hero"], 8):
                expected = {}
                for name, data in fighter.costume(recipe, slot).items():
                    kind, _, rest = name.partition("/")
                    expected[f"fighter/hero/model/gun/c{slot:02}/{rest.partition('/')[2]}" if kind == "parts" else
                             f"fighter/hero/model/body/{kind}{slot:02}/{rest}"] = data
                for kind in recolor.outfits.PICTURES:
                    expected[f"ui/replace/chr/{kind}/{kind}_Hero_{slot + 1:02}.nut"] = fighter.picture(kind, recipe, slot)
                expected[f"ui/replace/chr/chrn_11/chrn_11_Hero_{slot + 1:02}.nut"] = (b"nom %d" if region else b"name %d") % recipe["from"]
                count += len(expected)
                for path, data in expected.items():
                    self.assertEqual(new.read(path), data, path)
            self.assertNotIn(LEFT_OVER + "old.bin", new.files)
            files = [p for p in new.files if (p not in self.dump(layer=False).files or p.startswith(LEFT_OVER)) and not p.endswith("/")]
            self.assertEqual(len(files), count)
            # In the game's own order, and flagged like what they were made from.
            self.assertEqual(list(new.files), sorted(new.files))
            self.assertEqual(new.files["fighter/hero/model/body/c08/"][3], new.files["fighter/hero/model/body/c01/"][3])
            self.assertEqual(new.files["fighter/hero/model/gun/c09/sub/"][3], new.files["fighter/hero/model/gun/c03/sub/"][3])

    def test_packages_are_as_the_game_makes_them(self):
        """Each package and each row, against the ones this test makes by hand."""
        for region in ("", REGION):
            new = self.dump(region)
            for folder, paths in packages([p for p in new.files if not p.endswith("/")]).items():
                expected, places = package(folder, {p: new.read(p) for p in paths})
                archive, start, end = new.package(folder + "x")
                self.assertEqual(archive.read_bytes()[start:end], expected, folder)
                self.assertEqual({p: new.files[p][:3] for p in places}, places)

    def test_lists(self):
        raw = (self.out / "content/patch/patchlist").read_bytes()
        head, names = overlay.listed(raw)
        old = overlay.listed((self.made.patch / "patchlist").read_bytes())
        self.assertEqual(head[8:], old[0][8:])
        self.assertTrue(set(old[1]) < set(names))
        self.assertEqual(sorted(set(names) - set(old[1])), sorted(
            [f"data/fighter/hero/model/body/{k}{s}/packed" for k in "cl" for s in ("08", "09")] + ["data/fighter/hero/model/gun/packed"] +
            [f"data/ui/replace/chr/{k}/packed" for k in (*recolor.outfits.PICTURES, "chrn_11")] + [f"data({REGION})/ui/replace/chr/chrn_11/packed"]))
        patched = {str(p.relative_to(self.out / "content/patch")).replace("\\", "/") for p in (self.out / "content/patch").rglob("*") if p.is_file()}
        self.assertEqual(patched - {"patchlist"} - set(names), set())
        for group in ("data/", f"data({REGION})/"):
            own = [n for n in names if n.startswith(group)]
            self.assertEqual(own, sorted(own, key=str.upper))
        note = json.loads((self.out / "overlay.json").read_text("utf-8"))
        self.assertEqual((note["schema"], note["profile"]), ("s4-overlay-1", "legacy"))
        self.assertEqual({n: f["sha256"] for n, f in note["files"].items()},
                         {n: hashlib.sha256((self.out / "content/patch" / n).read_bytes()).hexdigest() for n in patched})
        self.assertEqual(note["over"], {n: hashlib.sha256((self.made.patch / n).read_bytes()).hexdigest() for n in
                                        ("data/param/packed", f"data({REGION})/param/packed", "patchlist", "resource", f"resource({REGION})")})

    def test_spaces_and_sizes(self):
        noise = bytes(range(256)) * 3 + hashlib.shake_256(b"x").digest(1256)
        for size, stored in ((1023, 1023), (1024, len(zlib.compress(bytes(1024))))):
            self.assertEqual(tuple(map(len, (overlay.squeeze(bytes(size))[0],))) + (overlay.squeeze(bytes(size))[1],), (stored, size))
        hard = hashlib.shake_256(b"y").digest(2000)
        self.assertEqual(overlay.squeeze(hard), (hard, 2000))       # it would only grow
        self.assertLess(len(overlay.squeeze(noise)[0]), len(noise))
        # 64 left in the block is enough, 63 is not. After an empty file two blocks are left free.
        for size, following in ((64, 256), (65, 384), (128, 384), (0, 384), (1, 256)):
            data, places = overlay.lay([("f/", None), ("f/a", (b"a" * size, size)), ("f/b", (b"b", 1))])
            self.assertEqual((places["f/a"][0], places["f/b"][0], len(data)), (128, following, following + 1))
            self.assertEqual(places["f/"], (0, following + 1, following + 1))

    def test_names_never_cross_a_segment(self):
        made = overlay.Index((self.made.patch / "resource").read_bytes(), "resource")
        like = made.rows["ui/replace/chr/chr_13/chr_13_Hero_08.nut"][1]
        for i in range(900):
            name = f"a_long_name_for_a_picture_{i}.nut"
            word = made.word(name, like)
            self.assertEqual(made.text(word), name)
            at = word & 0xFFFFF
            self.assertEqual(at // 0x2000, (at + len(name) - 4) // 0x2000)
        self.assertEqual(len(made.strings) % 0x2000, 0)
        self.assertGreater(len(made.strings), 3 * 0x2000)
        with self.assertRaises(dump.Invalid):
            made.word("x.bin", like)

    def test_refused(self):
        self.assertIn("not empty", self.program(self.out)[1])
        self.assertEqual(self.program(recolor.ROOT / "docs/x")[0], 2)
        for title in (self.made.game, self.made.update):
            self.assertIn("inside the game", self.program(title / "new")[1])
        for region in (REGION,):                    # its table cannot be read
            path = self.made.patch / f"data({region})/param/packed"
            before = path.read_bytes()
            path.write_bytes(before.replace(b"after it", b"AFTER IT"))
            self.assertEqual(self.program(self.folder / "fine")[0], 0)
            path.write_bytes(before[:300] + bytes([before[300] ^ 1]) + before[301:])
            code, said = self.program(self.folder / "broken")
            path.write_bytes(before)
            self.assertEqual(code, 2, said)
            self.assertFalse((self.folder / "broken/overlay.json").exists())


class Inline:
    """The pool, without processes."""
    def __init__(self, **_):
        pass

    def __enter__(self):
        return self

    def __exit__(self, *_):
        pass

    def submit(self, run, *args):
        return mock.Mock(result=lambda: run(*args))


if __name__ == "__main__":
    unittest.main()
