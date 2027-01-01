"""No title, native engine or game assets are required."""
# SPDX-License-Identifier: GPL-3.0-or-later
from collections import Counter
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import roster_sets as audit


class RosterSets(unittest.TestCase):
    def setUp(self):
        self.recipes = json.loads((audit.roster.ROOT / "tools/presentation/recolors.json").read_text("utf-8"))
        self.rows = {}
        for actor, label in audit.roster.outfits.NAMES.items():
            mii = actor in audit.MIIS
            css = 1 if mii else 16 if actor == "littlemac" else 8
            slots = [] if mii else list(range(css))
            self.rows[actor] = dict(name=label, modular=mii, modular_sources=mii, source_findings={},
                                    dlc=actor in audit.roster.DLC, stock_css_slots=css,
                                    body_indices=list(range(10)) if mii else list(slots),
                                    native_source_sets=slots, additional_sets_needed=max(0, 10 - len(slots)))
        self.source = dict(fighters=list(self.rows.values()), accepted=False)
        self.plan = audit.plan(self.source, self.recipes)

    def test_stock_and_extensions(self):
        self.assertEqual(Counter(kind for _, _, kind, _ in self.plan),
                         {"kit_source": 30, "native": 442, "overlay": 108})
        self.assertEqual(len({(a, s) for a, s, _, _ in self.plan}), 580)
        self.assertIn(("littlemac", 9, "native", 9), self.plan)
        self.assertIn(("miigunner", 9, "kit_source", 9), self.plan)
        self.rows["roy"]["body_indices"].append(8)
        self.assertEqual(self.plan, audit.plan(self.source, self.recipes))
        self.rows["roy"]["native_source_sets"].append(8)
        with self.assertRaises(ValueError):
            audit.plan(self.source, self.recipes)

    def test_mii_is_modular_and_needs_all_suits(self):
        self.rows["miifighter"]["stock_css_slots"] = 10
        with self.assertRaises(ValueError):
            audit.plan(self.source, self.recipes)
        self.rows["miifighter"]["stock_css_slots"] = 1
        self.rows["miifighter"]["body_indices"][-1] = 12
        with self.assertRaises(ValueError):
            audit.plan(self.source, self.recipes)

    def test_ownership_and_donor(self):
        for key, bad in (("native_source_sets", [False, *range(1, 8)]), ("name", self.rows["roy"]["name"])):
            row = self.rows["mario"]
            before, row[key] = row[key], bad
            with self.assertRaises(ValueError):
                audit.plan(self.source, self.recipes)
            row[key] = before
        self.recipes["mario"][0]["from"] = 8
        with self.assertRaises(ValueError):
            audit.plan(self.source, self.recipes)

    def test_swapped_slot_duplicate_and_truncated_package(self):
        paths = {f"data/fighter/{name}/model/body/c{slot:02}/packed"
                 for name in self.recipes for slot in (8, 9)}
        files = {p: dict(size=4, sha256=hashlib.sha256(p.encode()).hexdigest())
                 for p in paths | audit.pack.METADATA}
        doc = dict(schema="s4-overlay-1", profile="legacy", files=files,
                   over={p: "0" * 64 for p in audit.pack.METADATA})
        sizes = dict.fromkeys(files, 4)
        audit.packages(self.plan, doc, sizes)
        a, b = sorted(paths)[:2]
        with self.assertRaises(ValueError):
            audit.packages(self.plan, doc, {**sizes, a: 3})
        files[a] = files[b]
        with self.assertRaises(ValueError):
            audit.packages(self.plan, doc, sizes)
        files[a.replace("/c08/", "/c07/")] = files.pop(a)
        with self.assertRaisesRegex(ValueError, "body slot"):
            audit.packages(self.plan, doc, dict.fromkeys(files, 4))

    def test_reject_misassigned_and_repeated_content(self):
        seen = [set() for _ in range(6)]
        audit.record(seen, ("body", "view"), ("body", "view"), range(6))
        with self.assertRaisesRegex(ValueError, "donor"):
            audit.record(seen, ("body", "wrong"), ("body", "view"), range(7, 13))
        with self.assertRaisesRegex(ValueError, "Repeated"):
            audit.record(seen, "matching", "matching", [7, 8, 9, 10, 11, 5])
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            audit.record(seen, "matching", "matching", range(5))

    def test_partial_source_disabled(self):
        with self.assertRaisesRegex(ValueError, "both source paths"):
            audit.check(self.source, None, Path("game"))
        with self.assertRaisesRegex(ValueError, "both source paths"):
            audit.check(self.source, None, packages_only=True)

    def test_package_content_and_substitution(self):
        with tempfile.TemporaryDirectory() as root:
            a, b = (Path(root) / filename for filename in ("a", "b"))
            a.write_bytes(b"one")
            b.write_bytes(b"two")
            rows = {"a": (a, "patch/a", a.stat())}
            hashes = {"patch/a": hashlib.sha256(b"one").hexdigest()}
            audit.verify_packages(rows, hashes)
            with self.assertRaisesRegex(ValueError, "package list"):
                audit.verify_packages(rows, {})
            with self.assertRaisesRegex(ValueError, "digest"):
                audit.verify_packages({"a": (b, "patch/a", b.stat())}, hashes)
            b.replace(a)
            with self.assertRaisesRegex(ValueError, "digest"):
                audit.verify_packages(rows, {"patch/a": hashlib.sha256(b"two").hexdigest()})

    def test_changed_earlier_package_is_rejected(self):
        import hashlib
        with tempfile.TemporaryDirectory() as tmp:
            a, b = Path(tmp) / "a", Path(tmp) / "b"
            a.write_bytes(b"one")
            b.write_bytes(b"two")
            files = {p.name: (p, p.name, p.stat()) for p in (a, b)}
            hashes = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in (a, b)}
            original = hashlib.file_digest

            def change(stream, algorithm):
                if Path(stream.name) == b:
                    a.write_bytes(b"replacement")
                return original(stream, algorithm)

            with patch.object(hashlib, "file_digest", change), self.assertRaisesRegex(ValueError, "changed"):
                audit.verify_packages(files, hashes)

    def test_stability_includes_update_membership_and_metadata(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            p = root / "file"
            p.write_bytes(b"data")
            before = {"file": p.stat()}
            audit.stable_update(root, ["file"], before)
            with self.assertRaisesRegex(ValueError, "changed"):
                audit.stable_update(root, ["file"], {})
            p.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "changed"):
                audit.stable_update(root, ["file"], before)

    def test_end_of_pass_rechecks_overlay(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "content").mkdir()
            manifest = root / "overlay.json"
            manifest.write_bytes(b"{}")
            receipt = manifest.stat()
            with patch.object(audit.pack, "inventory", return_value=({}, 0)):
                audit.stable_layer(root, {}, receipt)
                with self.assertRaisesRegex(ValueError, "Layer changed"):
                    audit.stable_layer(root, {"missing": None}, receipt)
                manifest.write_bytes(b'{"changed":true}')
                with self.assertRaisesRegex(ValueError, "receipt changed"):
                    audit.stable_layer(root, {}, receipt)

    def test_inventory_does_not_claim_content_or_selection(self):
        with tempfile.TemporaryDirectory() as tmp:
            layer = Path(tmp)
            (layer / "content").mkdir()
            (layer / "overlay.json").write_text("{}", encoding="utf8")
            with patch.object(audit.pack, "inventory", return_value=({}, 0)), \
                    patch.object(audit, "packages") as metadata, patch.object(audit, "compare") as compare:
                first = audit.check(self.source, layer)
                compare.assert_not_called()
                self.assertEqual(first["checked_regions"], 0)
                self.assertIsNone(first["mii_new_css_slots"])
                package = audit.check(self.source, layer, Path("base"), Path("update"), packages_only=True)
                self.assertTrue(compare.call_args.kwargs["packages_only"])
                self.assertEqual(package["checked_regions"], 4)
                self.assertEqual(package["mii_new_css_slots"], 0)
                for report in (first, package):
                    self.assertEqual(report["compared_slots"], 0)
                    self.assertEqual(report["compared_non_mii_sets"], 0)
                    self.assertEqual(report["compared_mii_kit_sources"], 0)
                complete = audit.check(self.source, layer, Path("base"), Path("update"))
                self.assertFalse(compare.call_args.kwargs["packages_only"])
                self.assertEqual(metadata.call_count, 3)
                self.assertEqual(complete["compared_non_mii_sets"], 550)
                self.assertEqual(complete["compared_mii_kit_sources"], 30)
                self.assertEqual(complete["compared_slots"], 580)
                for report in (first, package, complete):
                    self.assertFalse(report["live_accepted"])
                    self.assertFalse(report["accepted"])


if __name__ == "__main__":
    unittest.main()
