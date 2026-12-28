"""Offline source reconciliation checks, no game files required."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import mechanic_coverage as coverage


class MechanicCoverage(unittest.TestCase):
    def audit_text(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "mapping.tsv"
            path.write_text(text, encoding="utf8")
            return coverage.audit(mapping=path)

    def test_scope(self):
        report = coverage.audit()
        self.assertEqual(report["mapped"], 95)
        self.assertEqual(report["counts"], {"fixture": 62, "script": 4, "harness": 3, "gap": 26})
        for item in ("air-drift", "launch-decay", "rage-off", "fresh-bonus-off", "shffl", "extended-dash-dance"):
            self.assertNotIn(item, report["gaps"])
        self.assertEqual(report["route_templates"], 14)
        self.assertIn("pivot-feel", report["gaps"])
        self.assertFalse(report["gameplay_accepted"])

    def test_contract_drift(self):
        with patch.object(coverage, "SCOPE", "wrong"):
            with self.assertRaisesRegex(ValueError, "design changed"):
                coverage.audit()
        source = (coverage.ROOT / "tests/game/scripts.py").read_text(encoding="utf8")
        with self.assertRaisesRegex(ValueError, "route dacus"):
            coverage.routes(source.replace('Case("dacus"', 'Case("other"'))

    def test_bad_links(self):
        text = coverage.MAPPING.read_text(encoding="utf8")
        for before, after in (("rage-off", "typo"), ("rage-off", "rage-off rage-off"),
                              ("air-drift", ""), ("Cancel::Taunt", "Cancel::Teeter"),
                              ("techniques.turns", "techniques.slides"),
                              ("Turn::Foxtrot", "Turn::MadeUp"),
                              ("gap\t-\t-", "gap\tdacus\t-"),
                              ("techniques.slides", "../techniques.slides")):
            with self.subTest(before=before), self.assertRaises(ValueError):
                self.audit_text(text.replace(before, after, 1))


if __name__ == "__main__":
    unittest.main()
