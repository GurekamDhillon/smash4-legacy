"""The dump tools on a made-up game with made-up stages. No game file is needed.

    python tests/presentation/test_dump.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/presentation"))
import dump  # noqa: E402
import level  # noqa: E402
import outfits  # noqa: E402
import stages  # noqa: E402

MAIN = "param/Field_00.lvd"
LIFT = "animation/lift/lift.omo"


def f(*values):
    return struct.pack(f">{len(values)}f", *values)


def many(items):
    return b"\1" + struct.pack(">I", len(items)) + b"".join(items)


def text(value, size):
    return b"\1" + value.encode().ljust(size, b"\0")


def base(name, model="", moves=0):
    return (b"\4\1\1" + bytes(8) + text(name, 56) + text(model, 64) + b"\1" + f(0, 0, 0) + bytes([moves]) + b"\1" + bytes(4)
            + b"\1" + f(0, 0, 0) + struct.pack(">i", -1) + text("", 64))


def points(*values):
    return many([b"\1" + f(*v) for v in values])


def piece(name, line, ledges=(), model="", moves=0, surface=2):
    cliffs = [b"\3" + base("CLIFF") + b"\1" + f(x, y) + f(side) + struct.pack(">I", 0) for x, y, side in ledges]
    return (b"\3" + base(name, model, moves) + struct.pack(">I", moves << 16) + points(*line) + points(*[(0, 1)] * (len(line) - 1))
            + many(cliffs) + many([b"\1" + struct.pack(">3I", surface, 0, 0)] * (len(line) - 1)))


def lvd(half=70., blast=220., starts=(-40., 40.), ledges=True, surface=2, item=0, tail=b"", rider=""):
    floor = piece("COL_Floor", [(-half, 0), (half, 0)], [(-half, 0, -1), (half, 0, 1)] if ledges else [], surface=surface)
    lift = piece("COL_Lift", [(-20, 30), (20, 30)], model="lift", moves=1)
    spot = [b"\2" + base("P", rider, 1 if rider else 0) + b"\1" + f(x, 0) for x in starts]
    zone = [many([b"\2" + base("Z") + b"\1" + f(-w, w, 190, -110)]) for w in (160., blast)]
    end = [many([])] * 6 + [many([]), many([]), many([]), many([b"\1" + base("I") + b"\1" + struct.pack(">I", item) + b"\1" + struct.pack(">8I", *[4] + [0] * 7)])]
    return (b"\0\0\0\1\x0a\1LVD1" + many([floor, lift]) + many(spot) + many(spot) + zone[0] + zone[1] + b"".join(end)
            + many([]) * 4 + tail)


def stage(**changes):
    return {MAIN: lvd(**changes), "param/Field_stdat.bin": b"settings", "param/light2.bin": b"light", "model/lift/model.vbn": b"bones",
            "model/lift/model.nut": b"paint", LIFT: b"up and down " * 20}


class Game:
    """An index, two base archives and an update, written the way the real ones are laid out."""

    def __init__(self, folder):
        self.game, self.update = folder / "game", folder / "update"
        self.base, self.patch = self.game / "content", self.update / "content/patch"
        files = {}
        for name, place in (("melee/Field", "dt01"), ("end/Field", "patch"), ("melee/Other", "dt00")):
            files |= {f"stage/{name}/{p}": (d, place) for p, d in stage(half=70. if name != "melee/Other" else 80.).items()}
        for slot in range(9):
            files[f"fighter/hero/model/body/c{slot:02}/model.nud"] = b"body", "dt00"
            for kind in outfits.PICTURES if slot < 8 else outfits.PICTURES[:4]:
                files[f"ui/replace/chr/{kind}/{kind}_Hero_{slot + 1:02}.nut"] = b"picture", "dt00"
        files["fighter/mariod/model/body/c00/model.nud"] = b"body", "dt00"
        files |= {f"ui/replace/append/chr/{k}/{k}_Drmario_01.nut": (b"picture", "dt00") for k in outfits.PICTURES}
        files["fighter/miifighter/model/body/c00/model.nud"] = b"body", "dt00"
        files["ui/replace/chr/stock_90/stock_90_Miifighter_01.nut"] = b"picture", "dt00"
        self.write(files)

    def write(self, files):
        self.base.mkdir(parents=True), self.patch.mkdir(parents=True)
        archives, table = {"dt00": bytearray(b"\xcc" * 64), "dt01": bytearray(b"\xcc" * 32)}, []
        packages, rows, seen = {}, [], set()
        for path in sorted(files):
            data, place = files[path]
            parts = path.split("/")
            for depth in range(1, len(parts)):
                if (folder := "/".join(parts[:depth]) + "/") not in seen:
                    seen.add(folder)
                    rows.append((folder, parts[depth - 1] + "/", depth, 0, 0, 0, 0x200))
            stored = min(data, zlib.compress(data), key=len)
            if path.startswith("stage/"):       # one package for each stage folder
                package = packages.setdefault("/".join(parts[:3]), (place, bytearray(b"\xcc" * 128)))[1]
            else:
                table.append((dump.key("data/" + path), len(archives[place]), len(stored), int(place[2:])))
                package = archives[place]
            rows.append((path, parts[-1], len(parts), len(package) if path.startswith("stage/") else 0, len(stored), len(data), 0))
            package += stored + b"\xcc" * 16
        for folder, (place, package) in packages.items():
            if place == "patch":
                (self.patch / "data" / folder).mkdir(parents=True)
                (self.patch / "data" / folder / "packed").write_bytes(package)
                table.append((dump.key(f"data/{folder}/packed"), 0, 4, 0))      # the base still has an old one
            else:
                table.append((dump.key(f"data/{folder}/packed"), len(archives[place]), len(package), int(place[2:])))
                archives[place] += package
        for name, data in archives.items():
            (self.base / name).write_bytes(data)
        (self.base / "ls").write_bytes(b"of\2\0" + struct.pack("<I", len(table)) + b"".join(struct.pack("<IIIHH", *r, 0) for r in sorted(table)))
        # Names: the first one in full, a second with the same start as a reference to it, as the real index does.
        names, places = bytearray(b"\0"), {}
        for _, name, *_ in rows:
            if name in places:
                continue
            near = next((n for n, at in places.items() if at >> 23 == 0 and len(n) > 5 and n[:5] == name[:5] and len(names) - at < 1024), None)
            if near:
                back = len(names) - places[near]
                places[name] = len(names) | 0x800000
                names += bytes([1 | back >> 8 << 6, back & 255]) + name[5:].encode() + b"\0"
            else:
                places[name] = len(names)
                names += name.encode() + b"\0"
        self.referenced = sum(at >> 23 for at in places.values())
        names = names.ljust(0x2000, b"\0")
        entries = struct.pack("<I", 0) + struct.pack("<I", 0) + struct.pack("<6I", *[dump.EMPTY] * 6)
        entries += b"".join(struct.pack("<6I", offset, places[name], stored, full, 0, depth | flags)
                            for _, name, depth, offset, stored, full, flags in rows)
        data = entries + struct.pack("<I", 1) + names + struct.pack("<II", 1, 0)
        head = b"RF\6\0" + struct.pack("<10I", 128, 0, 128, len(entries), 0, 0, len(data), 128 + len(entries), 0, len(rows) + 1)
        (self.patch / "resource").write_bytes(head.ljust(128, b"\xaa") + zlib.compress(data))


class Tests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.made = Game(self.folder)

    def dump(self):
        return dump.Dump(self.made.game, self.made.update)

    def look(self, files, stage="melee/Field"):
        """What is not identical in an alternate with these files."""
        with tempfile.TemporaryDirectory(dir=self.folder) as name:
            for path, data in files.items():
                (Path(name) / path).parent.mkdir(parents=True, exist_ok=True)
                (Path(name) / path).write_bytes(data)
            d = self.dump()
            return stages.difference(stages.geometry(*stages.legal(d, stage), stage),
                                     stages.geometry(*stages.alternate(d, stage, Path(name)), "alt"))

    def run_stages(self, *args):
        out, error = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(error):
            code = stages.main(["--game", str(self.made.game), "--update", str(self.made.update), *map(str, args)])
        return code, out.getvalue() + error.getvalue()

    def test_reads_every_place(self):
        d = self.dump()
        self.assertGreater(self.made.referenced, 5)
        self.assertEqual(stages.stages(d), ["end/Field", "melee/Field", "melee/Other"])
        for name in stages.stages(d):       # from the update's package, dt01 and dt00, stored and compressed
            for path, data in stage(half=80. if name == "melee/Other" else 70.).items():
                self.assertEqual(d.read(f"stage/{name}/{path}"), data)
        self.assertEqual(d.read("fighter/hero/model/body/c03/model.nud"), b"body")
        # The content folders themselves work too, and a loose file in the update wins over both packages.
        loose = self.made.patch / "data/stage/end/Field/param/Field_stdat.bin"
        loose.parent.mkdir(parents=True)
        loose.write_bytes(b"SETTINGS")
        self.assertEqual(dump.Dump(self.made.base, self.made.patch).read("stage/end/Field/param/Field_stdat.bin"), b"SETTINGS")

    def test_wrong_rows(self):
        """A row that points outside its package or gives another size is refused, not cut or filled up."""
        d = self.dump()
        for path in (f"stage/melee/Field/{LIFT}", f"stage/end/Field/{LIFT}"):
            offset, stored, full, flags = d.files[path]
            self.assertLess(stored, full)
            for row in ((offset, stored, full + 1, flags), (offset, stored, full - 1, flags), (offset, stored - 1, full, flags),
                        (offset + 1, stored, full, flags), (1 << 20, stored, full, flags)):
                d.files[path] = row
                with self.assertRaises(dump.Invalid):
                    d.read(path)
            end = d.package(path)
            size = (end[2] - end[1]) - 8
            d.files[path] = size, 16, 16, flags         # the archive goes on, but the package does not
            with self.assertRaisesRegex(dump.Invalid, "outside its package"):
                d.read(path)

    def test_paint_is_identical(self):
        self.assertEqual(self.look({"model/lift/model.nut": b"other paint", "param/light2.bin": b"dark"}), "")
        self.assertEqual(self.look({"model/new/model.nud": b"scenery", "animation/new/new.omo": b"clouds"}), "")
        self.assertEqual(self.look({MAIN: lvd()}), "")

    def test_everything_else_is_not(self):
        nearly = struct.unpack(">f", struct.pack(">I", struct.unpack(">I", f(70.))[0] + 1))[0]
        for expected, files in (
                ("collision 0 piece 0 vertices 0 0", {MAIN: lvd(half=nearly)}),
                ("collision 0 piece 0 surfaces 0 0", {MAIN: lvd(surface=14)}),
                ("collision 0 rest 0", {MAIN: lvd(item=1)}),
                ("collision 0 piece 1 placed 0", {MAIN: lvd().replace(b"lift\0", b"boat\0")}),
                ("ledges 0 count 0", {MAIN: lvd(ledges=False)}),
                ("spawns 0 starts 1 9", {MAIN: lvd(starts=(-40., 41.))}),
                ("blast 0 0 left", {MAIN: lvd(blast=221.)}),
                ("collision motion animation/lift/lift.omo checksum", {LIFT: b"up"}),
                ("collision motion model/lift/model.vbn checksum", {"model/lift/model.vbn": b"bone"}),
                ("collision motion lift count", {"animation/lift/more.omo": b"sideways"}),
                ("collision settings Field_stdat.bin checksum", {"param/Field_stdat.bin": b"wind"}),
                ("collision settings More.bin checksum", {"param/More.bin": b"wind"}),
                ("collision 1 pieces 0", {"param/Field_01.lvd": lvd()})):
            with self.subTest(expected):
                found = self.look(files)
                if expected.startswith("spawns"):       # the x of the second start
                    self.assertTrue(found.startswith("spawns 0 starts 1 "), found)
                elif "pieces" in expected:              # one more level file shifts what follows
                    self.assertTrue(found, found)
                else:
                    self.assertEqual(found, expected)

    def test_every_byte_counts(self):
        """Change each byte of a level file. It is refused or differs, unless the byte is only a name or the editor's."""
        data = lvd()
        own = stages.geometry(*stages.legal(self.dump(), "melee/Field"), "field")
        names, read = stages.legal(self.dump(), "melee/Field")
        same = []
        for at in range(len(data)):
            changed = data[:at] + bytes([data[at] ^ 1]) + data[at + 1:]
            try:
                other = stages.geometry(names, lambda n: changed if n == MAIN else read(n), "field")
            except dump.Invalid:
                continue
            if not stages.difference(own, other):
                same.append(at)
        # Ten objects before the checksum: pieces, ledges, starts, respawns and zones. Each has the editor's 8 bytes,
        # its own name, a model it does not move with, and what follows the end of an empty bone name. One moves with "lift".
        self.assertEqual(len(same), 10 * (8 + 56 + 64 + 63) - len("lift\0"))
        for size in range(0, len(data), 7):
            with self.assertRaises(dump.Invalid):
                level.read(data[:size], "short")
        with self.assertRaises(dump.Invalid):
            level.read(lvd(tail=b"\0"), "long")

    def test_spawn_on_a_model(self):
        """What a spawn moves along with counts as much as what a platform does."""
        files = {MAIN: lvd(rider="boat"), "animation/boat/boat.omo": b"waves"}
        self.assertTrue(self.look(files).startswith("collision motion"))
        d = self.dump()
        names, read = stages.legal(d, "melee/Field")
        parts = stages.geometry(names | files.keys(), lambda n: files[n] if n in files else read(n), "field")
        self.assertIn("motion animation/boat/boat.omo checksum", [name for name, _ in parts["collision"]])

    def test_no_ledges_is_an_answer(self):
        d = self.dump()
        names, read = stages.legal(d, "melee/Field")
        parts = stages.geometry(names, lambda n: lvd(ledges=False) if n == MAIN else read(n), "field")
        self.assertIn(("0 count 0", 0), parts["ledges"])

    def test_program(self):
        alt = self.folder / "alt1"
        (alt / "param").mkdir(parents=True)
        (alt / "param/light2.bin").write_bytes(b"dark")
        one = ("--stage", "melee/Field", "--alternate", alt)
        self.assertEqual(self.run_stages()[0], 0)
        code, said = self.run_stages(*one, "--out", self.folder / "review")
        self.assertEqual((code, "is identical" in said), (0, True))
        made = self.folder / "review/stages/Field"
        for file in stages.FILES:               # the release audit compares these byte for byte
            self.assertEqual((made / "legal" / f"{file}.txt").read_bytes(), (made / "alt1" / f"{file}.txt").read_bytes())
        (alt / MAIN).write_bytes(lvd(blast=230.))
        code, said = self.run_stages(*one)
        self.assertEqual((code, "NOT identical." in said, "blast" in said), (1, True, False))
        self.assertIn("blast 0 0 left", self.run_stages(*one, "--details")[1])
        self.run_stages("--out", self.folder / "all")
        self.assertEqual(sorted(p.name for p in (self.folder / "all/stages").iterdir()), ["Field", "Field-omega", "Other"])

    def test_unusable_input(self):
        repository = Path(stages.ROOT)
        self.assertEqual(self.run_stages("--out", repository / "docs/x")[0], 2)
        self.assertFalse((repository / "docs/x").exists())
        self.assertEqual(self.run_stages("--stage", "melee/None")[0], 2)
        self.assertEqual(self.run_stages("--alternate", self.folder)[0], 2)
        self.assertEqual(self.run_stages("--stage", "melee/Field", "--alternate", self.folder)[0], 2)
        for file, change in ((self.made.base / "ls", lambda b: b[:-1]), (self.made.patch / "resource", lambda b: b[:300]),
                             (self.made.patch / "resource", lambda b: b"XX" + b[2:]), (self.made.base / "dt01", lambda b: b[:200])):
            before = file.read_bytes()
            file.write_bytes(change(before))
            self.assertEqual(self.run_stages()[0], 2)
            file.write_bytes(before)
        self.assertEqual(self.run_stages()[0], 0)
        (self.made.base / "ls").unlink()
        self.assertEqual(self.run_stages()[0], 2)

    def test_safe_exports(self):
        out = self.folder / "review"
        for number, name in enumerate(("legal", "LeGaL", "invalid.name")):
            alt = self.folder / str(number) / name
            (alt / "param").mkdir(parents=True)
            (alt / MAIN).write_bytes(lvd(blast=230.))
            self.assertEqual(self.run_stages("--stage", "melee/Field", "--alternate", alt, "--out", out)[0], 2)
            self.assertFalse(out.exists())
        for name in ("melee/..", "melee/C:", "other/test", "melee/X/Y", "end/..\\bad", "melee/COM1"):
            with self.assertRaises(dump.Invalid):
                stages.stage_id(name)
        with mock.patch.object(stages, "stages", return_value=["melee/Field-omega", "end/Field"]):
            self.assertIn("duplicate stage ID", self.run_stages("--out", out, "--details")[1])
        legal = out / "stages/Field/legal"
        legal.mkdir(parents=True)
        target = self.folder / "untouched"
        target.write_text("sentinel")
        (legal / "blast.txt").hardlink_to(target)
        self.assertEqual(self.run_stages("--stage", "melee/Field", "--out", out)[0], 2)
        self.assertEqual(target.read_text(), "sentinel")
        self.assertFalse((legal / "collision.txt").exists())

    def test_alternate_must_apply(self):
        for path in ("param/field_00.lvd", "param/Field_00.LVD", "param/sub/Field_00.lvd", "model/missing-folder.nut"):
            with self.subTest(path), self.assertRaises(dump.Invalid):
                self.look({path: lvd()})

    def test_each_form_has_playable_geometry(self):
        d = self.dump()
        names, read = stages.legal(d, "melee/Field")
        second = "param/Field_01.lvd"
        for key in ("starts", "respawns", "blast", "camera"):
            incomplete = level.read(lvd(), second)
            incomplete[key] = incomplete[key][:1] if key in ("starts", "respawns") else []
            with self.subTest(key), mock.patch.object(level, "read", side_effect=[level.read(lvd(), MAIN), incomplete]):
                with self.assertRaisesRegex(dump.Invalid, key):
                    stages.geometry(names | {second}, lambda path: lvd() if path == second else read(path), "Field")

    def test_further_file_without_collision(self):
        """As Final Destination and four other stages have. It is allowed, but an alternate has to have the same."""
        names, read = stages.legal(self.dump(), "melee/Field")
        second = "param/Field_01.lvd"
        parts = ("starts", "respawns", "blast", "camera", "collisions")

        def export(*without, first=()):
            files = [level.read(lvd(), MAIN), level.read(lvd(), second)]
            for file, keys in zip(files, (first, without)):
                file.update({key: [] for key in keys})
            with mock.patch.object(level, "read", side_effect=files):
                return stages.geometry(names | {second}, lambda path: lvd() if path == second else read(path), "Field")

        spawns_only, nothing = export("collisions"), export(*parts)
        self.assertIn(("1 pieces 0", 0), nothing["collision"])
        self.assertEqual(stages.difference(nothing, export(*parts)), "")
        for a, b in ((spawns_only, nothing), (nothing, spawns_only), (export(), spawns_only), (spawns_only, export("collisions", "blast"))):
            self.assertNotEqual(stages.difference(a, b), "")
        for first in (("collisions",), parts):
            with self.assertRaisesRegex(dump.Invalid, "first form"):
                export(first=first)

    def test_outfits(self):
        # Hero has nine bodies and eight stock icons. Dr. Mario's pictures have another name. The Mii is left out.
        self.assertEqual(outfits.outfits(self.dump().files), {"hero": (8, 9), "mariod": (1, 1)})


if __name__ == "__main__":
    unittest.main()
