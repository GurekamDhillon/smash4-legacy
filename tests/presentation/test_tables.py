"""The costume table and the names, on made-up files. No game file is needed. Needs NumPy.

    python tests/presentation/test_tables.py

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

try:
    import numpy  # noqa: F401
except ImportError:
    raise unittest.SkipTest("needs NumPy") from None

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/presentation"))
import dump  # noqa: E402
import recolor  # noqa: E402
import tables  # noqa: E402

RECIPES = recolor.recipes()


def row(number, count):
    """One fighter: voice and name of each slot are 1, but the second costume has a name of its own."""
    cells = [0] * tables.WIDTH
    cells[tables.ID], cells[tables.COUNT] = number, count
    for slot in range(min(count, tables.SLOTS)):
        cells[tables.VOICES + slot], cells[tables.NAMES + slot] = 3 if slot == 1 else 1, 2 if slot == 1 else 1
    # A form for each column, so that a wrong width would show.
    return b"".join(bytes([k]) + struct.pack(">" + tables.FORMS[k], v) for k, v in zip([5, 1, 2, 4, 6, 1, 6, 1] + [1] * 45, cells))


def table(counts=None, rows=None):
    counts = {name: 8 for name in tables.FIGHTERS} | {"littlemac": 16} | {name: 1 for name in recolor.MIIS} | (counts or {})
    body = rows or [row(0, 1), *(row(i + 1, counts[n]) for i, n in enumerate(tables.FIGHTERS)), row(200, 1)]
    return b"\xff\xff" + bytes(6) + b"\x20" + struct.pack(">I", len(body)) + b"".join(body)


def texts(rows, end=">"):
    """A message file with its labels in two groups."""
    form = "utf-16-be" if end == ">" else "utf-16-le"
    labels, groups = list(rows), [[], []]
    for n, label in enumerate(labels):
        groups[n % 2].append((label, n))
    head, body = struct.pack(end + "I", 2), b""
    for group in groups:
        head += struct.pack(end + "II", len(group), 4 + 16 + len(body))
        body += b"".join(bytes([len(k)]) + k.encode() + struct.pack(end + "I", n) for k, n in group)
    words = [(rows[k] + "\0").encode(form) for k in labels]
    places, at = [], 4 + 4 * len(words)
    for word in words:
        places.append(at)
        at += len(word)
    parts = [(b"LBL1", head + body), (b"ATR1", b"\1\2\3"), (b"TXT2", struct.pack(f"{end}{len(words) + 1}I", len(words), *places) + b"".join(words))]
    data = b"MsgStdBn" + (b"\xfe\xff" if end == ">" else b"\xff\xfe") + bytes(4) + struct.pack(end + "H", len(parts)) + bytes(16)
    for name, part in parts:
        data += struct.pack(end + "4sI", name, len(part)) + bytes(8) + part.ljust((len(part) + 15) // 16 * 16, b"\xab")
    return data


class Tables(unittest.TestCase):
    def test_everyone_is_in_the_order(self):
        self.assertEqual(sorted(tables.FIGHTERS), sorted(tables.outfits.NAMES))
        self.assertEqual((tables.WIDTH, tables.ID, tables.COUNT, tables.VOICES, tables.NAMES), (53, 0, 7, 21, 37))      # as in the game

    def test_new_slots(self):
        old = table()
        new = tables.with_new_slots(old, RECIPES)
        self.assertEqual(len(new), len(old))
        before, after = tables.characters(old), tables.characters(new)
        for name in tables.FIGHTERS:
            changed = {i: (a[2], b[2]) for i, (a, b) in enumerate(zip(before[name], after[name])) if a != b}
            if name not in RECIPES:
                self.assertEqual(changed, {})
                continue
            expected = {tables.COUNT: (8, 10)}
            for slot, recipe in enumerate(RECIPES[name], 8):
                own = recipe["from"] == 1
                expected |= {tables.VOICES + slot: (0, 3 if own else 1), tables.NAMES + slot: (0, 2 if own else 1)}
            self.assertEqual(changed, expected, name)
        # And nothing outside the 54 rows.
        self.assertEqual(sum(a != b for a, b in zip(old, new)), 54 * 5)

    def test_only_a_table_as_known(self):
        good = table()
        with self.assertRaisesRegex(dump.Invalid, "eight costumes"):
            tables.with_new_slots(tables.with_new_slots(good, RECIPES), RECIPES)     # it already has them
        for bad in (b"", good[2:], good[:-1], good[:-3], good + b"\1\1", good + b"\x09", table({"fox": 17}), table({"fox": 0}),
                    table(rows=[row(n, 8) for n in range(1, 58)]), table(rows=[row(n, 8) for n in range(1, 59)] + [row(5, 8)])):
            with self.assertRaises(dump.Invalid):
                tables.characters(bad)
        with self.assertRaisesRegex(dump.Invalid, "unknown kind"):
            tables.characters(good + b"\x09" + bytes(8))
        with self.assertRaisesRegex(dump.Invalid, "another layout"):       # one row fewer than it says
            tables.characters(good[:9] + struct.pack(">I", struct.unpack_from(">I", good, 9)[0] + 1) + good[13:])
        cells = tables.characters(good)["fox"]
        for column in (tables.VOICES + 7, tables.NAMES + 7):
            broken = bytearray(good)
            broken[cells[column][0]] = 0
            with self.assertRaisesRegex(dump.Invalid, "fox: a slot without a name"):
                tables.characters(bytes(broken))

    def test_texts(self):
        rows = {"MmelStageN_Field": "The Field", "MmelStageN_Two": "Two\nLines \x0e\x01", "Other": "", "MmelCharaN_01_KoopaJr": "Junior",
                "MmelCharaN_02_KoopaJr": "Île é", "MmelCharaN_01_Drmario": "Doctor", "MmelCharaN_01_Drmario_snd": "Sound", "MmelStageN_Temple": "Old One", "MmelStageN_Omega": "Not this"}
        for end in "<>":
            data = texts(rows, end)
            self.assertEqual(tables.messages(data, "x"), rows)
            for bad in (b"MsgStdBx" + data[8:], data[:60], data[:-40]):
                with self.assertRaises(dump.Invalid):
                    tables.messages(bad, "x")
        found = tables.characters(table())
        self.assertEqual(tables.costume_names(found["koopajr"], "koopajr", rows), ["Junior", "Île é"] + ["Junior"] * 6)
        self.assertEqual(tables.costume_names(found["mariod"], "mariod", rows), ["Doctor", ""] + ["Doctor"] * 6)
        with mock.patch.object(tables.stages, "stages", return_value=["melee/Field", "melee/Two", "melee/Three", "melee/DxShrine", "end/Omega"]):
            self.assertEqual(tables.stage_names(None, rows), {"Field": "The Field", "Two": "Two Lines", "DxShrine": "Old One"})

    def test_program(self):
        names = {f"MmelCharaN_{n:02}_{tables.OTHER_NAME.get(f, f)}": f for f in tables.FIGHTERS for n in (1, 2)} | {"MmelStageN_Field": "The Field"}
        whole = {f: (16 if f == "littlemac" else 8, 0) for f in tables.FIGHTERS if f not in recolor.MIIS}

        def run(out=None, count=whole, words=names):
            files = {tables.CHARACTERS: table(), tables.MESSAGES: texts(words)}
            with mock.patch.object(tables, "Dump") as made, mock.patch.object(tables.outfits, "outfits", return_value=count), \
                    mock.patch.object(tables.stages, "stages", return_value=["melee/Field"]), \
                    contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as error:
                made.return_value.read.side_effect = files.__getitem__
                return tables.main(["--game", "x", "--update", "y", *(["--out", str(out)] if out else [])]), error.getvalue()

        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder).resolve() / "tables"
            missing = {f: counts for f, counts in whole.items() if f != "fox"}
            for case, inventory in (("empty", {}), ("missing", missing), ("extra", whole | {"unknown": (8, 8)}),
                                    ("substitute", missing | {"unknown": (8, 8)})):
                with self.subTest(inventory=case):
                    rejected = out.parent / case
                    status, error = run(rejected, count=inventory)
                    self.assertEqual(status, 2)
                    self.assertIn("outfit inventory", error)
                    self.assertFalse((rejected / tables.CHARACTERS).exists())
                    self.assertFalse((rejected / "stages.txt").exists())
            self.assertEqual(run()[0], 0)
            self.assertEqual(run(out)[0], 0)
            self.assertEqual((out / "stages.txt").read_bytes(), b"s4-names-1\nField\tThe Field\n")
            self.assertEqual((out / tables.CHARACTERS).read_bytes(), tables.with_new_slots(table(), RECIPES))
        self.assertIn("another number of costumes", run(count=whole | {"fox": (7, 7)})[1])
        self.assertIn("without a name", run(words={k: v for k, v in names.items() if "02_fox" not in k})[1])
        self.assertEqual(run(recolor.ROOT / "docs/x")[0], 2)
        self.assertFalse((recolor.ROOT / "docs/x").exists())


if __name__ == "__main__":
    unittest.main()
