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
        self.assertEqual(report["counts"], {"fixture": 82, "script": 3, "harness": 8, "gap": 2})
        self.assertEqual(report["gaps"], ["defense-ab", "pivot-feel"])
        for item in ("air-drift", "launch-decay", "rage-off", "fresh-bonus-off", "shffl", "extended-dash-dance",
                     "training-colors", "double-jump", "shield-health", "power-shield", "platform-drop",
                     "shield-drop", "tech-in-place", "tech-roll", "missed-tech", "wall-tech",
                     "ground-dodges", "ledge-hog", "ledge-options", "ledge-dash", "ledgedash-timing",
                     "asdi-floor", "amsah-tech", "slideoff", "floor-contact", "multihit-defense", "throw-launch"):
            self.assertNotIn(item, report["gaps"])
        self.assertEqual(report["route_templates"], 14)
        self.assertIn("pivot-feel", report["gaps"])
        self.assertIn("defense-ab", report["gaps"])
        self.assertFalse(report["gameplay_accepted"])

    def test_contract_drift(self):
        with patch.object(coverage, "SCOPE", "wrong"):
            with self.assertRaisesRegex(ValueError, "design changed"):
                coverage.audit()
        source = (coverage.ROOT / "tests/game/scripts.py").read_text(encoding="utf8")
        with self.assertRaisesRegex(ValueError, "route dacus"):
            coverage.routes(source.replace('Case("dacus"', 'Case("other"'))

    def test_disabled_or_unchecked_fixture(self):
        for case, anchor, mutation in (
                ("host/peer_controls.defense", "CHECK(result[5][slot].impact->knockback == 120 && result[5][slot].impact->hitlag == 12)",
                 "result[5][slot].impact->hitlag == 12"),
                ("throw_launch.verify", "CHECK(std::abs(o.launch->y + speed * std::sin(angle)) < 1.e-5)",
                 "std::abs(o.launch->y + speed * std::sin(angle)) < 1.e-5"),
                ("training_feedback.transitions", "sample(corrected, early, -1, extra) == oracle",
                 "sample(corrected, early, -1, extra) == oracle"),
                ("dash_dance.scenario", "Turn::ReverseDash", "CHECK(f.turn == want)"),
                ("gesture_fixture.switches", "Cancel::JumpGrab",
                 "CHECK(bool(f.press.buttons) == bool(mask & (1u<<j)))"),
                ("rollback/training_contract.slots", "check(driver::hashes() == branch && sequence == tr.state.sequence,",
                 "driver::hashes() == branch && sequence == tr.state.sequence")):
            folder = "tests" if "/" in case else "tests/game"
            source = (coverage.ROOT/folder/(case.split(".")[0]+".cpp")).read_text(encoding="utf8")
            self.assertIn(mutation, source)
            for disabled in ("/*\n"+source+"\n*/", source.replace(mutation,"true")):
                with self.subTest(case=case), patch.object(Path,"read_text",return_value=disabled):
                    with self.assertRaises(ValueError):
                        coverage.check_case(coverage.ROOT,"fixture",case,anchor)
        text = 'void main(){\n CHECK(true); puts("Modifier::FreshBonus");\n}'
        with patch.object(Path,"read_text",return_value=text), self.assertRaises(ValueError):
            coverage.check_case(coverage.ROOT,"fixture","test.main","Modifier::FreshBonus")

    def test_bad_links(self):
        text = coverage.MAPPING.read_text(encoding="utf8")
        with self.assertRaisesRegex(ValueError, "wrong hitbox harness"):
            self.audit_text(text.replace("test_geometry_windows_and_contacts", "test_incomplete_sweeps"))
        with self.assertRaisesRegex(ValueError, "wrong move harness"):
            self.audit_text(text.replace("test_fixed_hit_damage_and_trajectory",
                                         "test_grab_pummel_and_four_releases"))
        for before, after in (("rage-off", "typo"), ("rage-off", "rage-off rage-off"),
                              ("air-drift", ""), ("Cancel::Taunt", "Cancel::Teeter"),
                              ("techniques.turns", "techniques.slides"),
                              ("Turn::Foxtrot", "Turn::MadeUp"),
                              ("gap\t-\t-", "gap\tdacus\t-"),
                              ("techniques.slides", "../techniques.slides")):
            with self.subTest(before=before), self.assertRaises(ValueError):
                self.audit_text(text.replace(before, after, 1))

    def test_move_harness_needs_a_real_method_and_comparison(self):
        name = "test_multihit_intervals_and_first_actionable"
        for src in ('"""def '+name+'(self): pass"""',
                    "class MoveRoutes:\n    def "+name+"(self):\n        pass"):
            with patch.object(Path, "read_text", return_value=src), self.assertRaises(ValueError):
                coverage.check_case(coverage.ROOT, "harness", "test_move_routes."+name, "def "+name+"(")


if __name__ == "__main__":
    unittest.main()
