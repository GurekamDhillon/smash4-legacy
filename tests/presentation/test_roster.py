"""The roster check on made-up files for all 58 planned fighters. No game file is needed.

    python tests/presentation/test_roster.py

SPDX-License-Identifier: GPL-3.0-or-later
"""
import contextlib
import copy
import hashlib
import io
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/presentation"))
import roster  # noqa: E402
from roster import audit  # noqa: E402

SLOTS = [f"c{n}" for n in range(10)]
NAMES = {audit.FILES.get(name, f"new{n}"): name for n, name in enumerate(roster.planned())}
NEW = next(code for code in NAMES if code.startswith("new"))


def pictures(names, says):
    """A portrait.zip with the same bytes each time."""
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as archive:
        for name in names:
            archive.writestr(zipfile.ZipInfo(name), says(name))
    return out.getvalue()


def body(code, slot, part):
    if part == "portrait":
        return pictures([f"{view}.bin" for view in roster.VIEWS], lambda name: f"made up {code} {slot} {name}")
    return f"made up {code} {slot} {part}".encode()


def record(code, slot, part):
    row = {"sha256": hashlib.sha256(body(code, slot, part)).hexdigest(), "for": f"{code}/{slot}", "source": "ours"}
    return {**row, "art": "recolored"} if part == "portrait" else row


def documents():
    manifest = {"schema": "s4-roster-1",
                "sources": {"ours": {"kind": "original", "by": "Tester", "record": "note 1"},
                            "pack": {"kind": "unclear", "by": "Someone", "record": "note 2"}},
                "fighters": {code: {"name": name, "outfits": {s: {p: record(code, s, p) for p in audit.PARTS} for s in SLOTS}}
                             for code, name in NAMES.items()}}
    catalog = {"schema": "s4-catalog-1", "targets": ["linux-x64"], "regressions": ["test"], "stages": {"arena": ["alt1"]},
               "fighters": {code: {"moves": ["first"], "costumes": SLOTS.copy()} for code in NAMES}}
    return manifest, catalog


class Roster(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name) / "review"
        for code in NAMES:
            for slot in SLOTS:
                (cls.root / "fighters" / code / slot).mkdir(parents=True)
                for part in audit.PARTS:
                    (cls.root / "fighters" / code / slot / f"{part}.bin").write_bytes(body(code, slot, part))

    def setUp(self):
        self.manifest, self.catalog = documents()

    def path(self, code, slot="", part=""):
        p = self.root / "fighters" / code / slot
        return p / f"{part}.bin" if part else p

    def replace(self, path, data):
        self.addCleanup(path.write_bytes, path.read_bytes())
        path.write_bytes(data)

    def found(self):
        findings, self.counts = roster.check(self.manifest, self.catalog, self.root)
        return findings

    def expect(self, *findings, fighter="Fx", left=9):
        """Exactly these findings, and one fighter short of ten because of them."""
        self.assertCountEqual(self.found(), [*findings, ("short", fighter, f"{left} of 10 outfits complete")])
        self.assertEqual(self.counts["fighters_with_ten"], 57)

    def cli(self, *extra, manifest=None):
        with tempfile.TemporaryDirectory() as folder:
            files = [Path(folder) / n for n in ("roster.json", "catalog.json")]
            files[0].write_bytes(manifest if manifest is not None else json.dumps(self.manifest).encode())
            files[1].write_text(json.dumps(self.catalog), "utf-8")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                code = roster.main(["--manifest", str(files[0]), "--catalog", str(files[1]), "--content", str(self.root), *extra])
        return code, out.getvalue()

    def test_complete_roster_also_passes_the_release_audit(self):
        self.assertEqual(self.found(), [])
        self.assertEqual(self.counts, {"planned_fighters": 58, "fighters_with_ten": 58, "complete_outfits": 580,
                                       "cleared_files_by_source": {"original": 1740}})
        doc = audit.catalog(json.dumps(self.catalog).encode())
        shapes = self.root / "stages/arena"
        self.addCleanup(shutil.rmtree, self.root / "stages")
        for look in ("legal", "alt1"):
            (shapes / look).mkdir(parents=True)
            for part in audit.GEOMETRY:
                (shapes / look / f"{part}.bin").write_bytes(part.encode())
        self.assertEqual(audit.content(self.root, doc)[1], {"costumes": 580, "alternates": 1})

    def test_fighter_forgotten_in_both_inputs(self):
        name = self.manifest["fighters"].pop(NEW)["name"]
        del self.catalog["fighters"][NEW]
        audit.catalog(json.dumps(self.catalog).encode())    # which the release audit cannot see
        self.assertCountEqual(self.found(), [("missing", name, "no fighter"), ("unlisted", NEW, "not in the manifest")])

    def test_wrong_fighter_names_and_codes(self):
        rows = self.manifest["fighters"]
        rows["Fx"]["name"], rows["Fc"]["name"] = "Falco", "Fox"
        self.assertCountEqual(self.found(), [("mismatch", c, "code of another fighter") for c in ("Fx", "Fc")])
        # A newcomer under a veteran's code.
        rows["Fx"]["name"], rows["Fc"]["name"] = NAMES[NEW], "Falco"
        self.assertCountEqual(self.found(), [("mismatch", "Fx", "code of another fighter"), ("missing", "Fox", "no fighter"),
                                             ("duplicate", NAMES[NEW], "more than one code")])
        self.manifest, _ = documents()
        self.manifest["fighters"][NEW]["name"] = "Fox"
        self.assertCountEqual(self.found(), [("mismatch", NEW, "code of another fighter"), ("duplicate", "Fox", "more than one code"),
                                             ("missing", NAMES[NEW], "no fighter")])
        self.manifest["fighters"][NEW]["name"] = "Waluigi"
        self.assertCountEqual(self.found(), [("mismatch", NEW, "not a planned fighter"), ("missing", NAMES[NEW], "no fighter")])

    def test_catalog_differences_both_ways(self):
        self.catalog["fighters"]["Fx"]["costumes"][3] = "c33"
        self.assertCountEqual(self.found(), [("catalog", "Fx/c3", "not in the catalog"), ("catalog", "Fx/c33", "only in the catalog")])
        self.catalog["fighters"]["extra"] = self.catalog["fighters"].pop(NEW)
        found = self.found()
        self.assertIn(("catalog", "extra", "only in the catalog"), found)
        self.assertIn(("catalog", NEW, "not in the catalog"), found)

    def test_each_missing_or_empty_part(self):
        for part in audit.PARTS:
            with self.subTest(part=part):
                path = self.path("Fx", "c3", part)
                data = path.read_bytes()
                try:
                    path.write_bytes(b"")
                    self.expect(("missing", f"Fx/c3/{part}", "empty, unreadable or a link"))
                    path.unlink()
                    self.expect(("missing", f"Fx/c3/{part}", "no file"))
                finally:
                    path.write_bytes(data)

    def test_link_instead_of_a_file(self):
        path = self.path("Fx", "c3", "stock")
        data = path.read_bytes()
        path.unlink()
        try:
            try:
                path.symlink_to(self.path("Fx", "c4", "stock"))
            except OSError:
                self.skipTest("links need more rights here")
            self.expect(("missing", "Fx/c3/stock", "empty, unreadable or a link"))
        finally:
            path.unlink(missing_ok=True)
            path.write_bytes(data)

    def test_unlisted_and_repeated_files(self):
        for name in ("notes.txt", "stock.png"):
            path = self.path("Fx", "c3") / name
            path.write_bytes(b"more")
            try:
                self.expect(("unlisted", f"Fx/c3/{path.stem}", "unexpected or repeated file"))
            finally:
                path.unlink()
        folder = self.path("Fx", "c10")
        folder.mkdir()
        self.addCleanup(folder.rmdir)
        self.assertEqual(self.found(), [("unlisted", "Fx/c10", "not in the manifest")])

    def test_duplicate_in_the_same_or_another_fighter(self):
        for code, slot, part in (("Fc", "c0", "portrait"), ("Fx", "c1", "portrait"), ("Fx", "c1", "stock")):
            with self.subTest(code=code, part=part):
                data = body(code, slot, part)
                path = self.path("Fx", "c3", "portrait")
                before = path.read_bytes()
                path.write_bytes(data)
                self.manifest["fighters"]["Fx"]["outfits"]["c3"]["portrait"]["sha256"] = hashlib.sha256(data).hexdigest()
                try:
                    self.expect(("duplicate", "Fx/c3/portrait", f"same file as {code}/{slot}/{part}"))
                finally:
                    path.write_bytes(before)

    def test_every_portrait_is_there_and_distinct(self):
        path, before = self.path("Fx", "c3", "portrait"), body("Fx", "c3", "portrait")
        views = [f"{view}.bin" for view in roster.VIEWS]

        def says(name):
            return f"made up Fx c3 {name}"

        def put(data, *findings):
            path.write_bytes(data)
            self.manifest["fighters"]["Fx"]["outfits"]["c3"]["portrait"]["sha256"] = hashlib.sha256(data).hexdigest()
            self.expect(*findings) if findings else self.assertEqual(self.found(), [])

        at = "Fx/c3/portrait"
        try:
            for i, view in enumerate(roster.VIEWS):
                put(pictures(views[:i] + views[i + 1:], says), ("portrait", at, "no " + view))
                put(pictures(views, lambda name: "" if name == views[i] else says(name)), ("portrait", at, "empty picture"))
                # One of the four from another outfit, or one of them used for two.
                put(pictures(views, lambda name: f"made up Fc c0 {name}" if name == views[i] else says(name)),
                    ("duplicate", f"{at}/{view}", f"same picture as Fc/c0/portrait/{view}"))
            put(pictures(views, lambda name: says(views[0]) if name == views[2] else says(name)),
                ("duplicate", f"{at}/chr_12", f"same picture as {at}/chr_00"))
            for extra in ("notes.txt", "../chr_13.bin", "chr_13.png", "chr_130.bin"):
                put(pictures([*views, extra], says), ("portrait", at, "unexpected or repeated picture"))
            for broken in (b"one picture", before[:-9], before.replace(b"made up Fx c3 chr_12", b"MADE UP FX C3 CHR_12")):
                put(broken, ("portrait", at, "not a zip of pictures"))
            # The Koopalings and Villagers have more, and a name that is the same for every outfit.
            put(pictures([*views, "chr_90.bin", "chrn_11.bin"], says))
            other = self.path("Fx", "c4", "portrait")
            self.replace(other, pictures([*views, "chrn_11.bin"], lambda n: says(n) if n.startswith("chrn") else "4" + says(n)))
            self.manifest["fighters"]["Fx"]["outfits"]["c4"]["portrait"]["sha256"] = hashlib.sha256(other.read_bytes()).hexdigest()
            self.assertEqual(self.found(), [])
        finally:
            path.write_bytes(before)

    def test_swapped_and_changed_files(self):
        a, b = self.path("Fx", "c3", "stock"), self.path("Fx", "c4", "stock")
        first, second = a.read_bytes(), b.read_bytes()
        self.replace(a, second)
        self.replace(b, first)
        self.expect(*[("changed", f"Fx/{s}/stock", "not the file that was recorded") for s in ("c3", "c4")], left=8)
        # Recorded again after the swap, the files still say which slot they were made for.
        parts = self.manifest["fighters"]["Fx"]["outfits"]
        parts["c3"]["stock"], parts["c4"]["stock"] = parts["c4"]["stock"], parts["c3"]["stock"]
        self.expect(("mismatch", "Fx/c3/stock", "made for Fx/c4"), ("mismatch", "Fx/c4/stock", "made for Fx/c3"), left=8)

    def test_provenance(self):
        asset = self.manifest["fighters"]["Fx"]["outfits"]["c3"]["portrait"]
        for key, value, problem in (("source", "pack", "source is not cleared"), ("source", "nobody", "unknown source"),
                                    ("art", "rendered", "portrait is not based on the original art")):
            with self.subTest(problem=problem):
                before = asset[key]
                asset[key] = value
                self.expect(("provenance", "Fx/c3/portrait", problem))
                asset[key] = before
        del self.manifest["fighters"]["Fx"]["outfits"]["c3"]["portrait"]
        self.expect(("provenance", "Fx/c3/portrait", "no record"))

    def test_all_problems_at_once_and_an_empty_start(self):
        self.manifest["fighters"]["Fx"]["outfits"]["c3"]["costume"]["source"] = "pack"
        self.manifest["fighters"]["Fc"]["outfits"]["c7"]["stock"]["for"] = "Fc/c8"
        self.assertEqual(len(self.found()), 4)
        self.assertEqual(self.counts["complete_outfits"], 578)
        self.manifest["fighters"] = {}
        kinds = [kind for kind, _, _ in self.found()]
        self.assertEqual((kinds.count("missing"), self.counts["fighters_with_ten"]), (58, 0))

    def test_unusable_manifest(self):
        def edits():
            yield lambda d: d.update(schema="s4-roster-2")
            yield lambda d: d.update(note=1)
            yield lambda d: d["sources"]["ours"].update(kind="found online")
            yield lambda d: d["sources"]["ours"].update(record=" ")
            yield lambda d: d["fighters"].update(fx=d["fighters"]["Fx"])
            yield lambda d: d["fighters"]["Fx"]["outfits"].update({"../c": {}})
            yield lambda d: d["fighters"]["Fx"]["outfits"]["c0"].update(model=record("Fx", "c0", "stock"))
            yield lambda d: d["fighters"]["Fx"]["outfits"]["c0"]["stock"].update(sha256="A" * 64)
            yield lambda d: d["fighters"]["Fx"]["outfits"]["c0"]["stock"].update(source=["ours"])
            yield lambda d: d["fighters"]["Fx"]["outfits"]["c0"]["portrait"].pop("art")
        for edit in edits():
            doc = copy.deepcopy(self.manifest)
            edit(doc)
            with self.assertRaises(audit.Invalid):
                roster.manifest(json.dumps(doc).encode())
        for data in (b"", b"[]", b'{"schema":1,"schema":2}', b"\xff"):
            self.assertEqual(self.cli(manifest=data)[0], 2)

    def test_output_is_private_unless_asked(self):
        code, out = self.cli()
        self.assertEqual((code, json.loads(out)["status"]), (0, "complete"))
        self.manifest["fighters"]["Fx"]["outfits"]["c3"]["costume"]["source"] = "pack"
        code, out = self.cli()
        self.assertEqual((code, json.loads(out)["findings"]), (1, {"provenance": 1, "short": 1}))
        for word in ("Fx", "c3", "Someone", str(self.root), "sha256"):
            self.assertNotIn(word, out)
        code, out = self.cli("--details")
        self.assertIn("provenance: Fx/c3/costume: source is not cleared", json.loads(out)["details"])
        self.assertNotIn(str(self.root), out)
        self.manifest["fighters"]["Fx"]["name"] = ""
        code, out = self.cli()
        self.assertEqual(code, 2)
        self.assertNotIn("Fx", out)

    def test_nothing_is_written(self):
        def state():
            return {p: p.stat().st_mtime_ns for p in self.root.rglob("*")}
        before = state()
        self.cli("--details")
        self.assertEqual(state(), before)


if __name__ == "__main__":
    unittest.main()
