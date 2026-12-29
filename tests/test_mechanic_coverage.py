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
        self.assertEqual(report["counts"], {"fixture": 84, "script": 1, "harness": 8, "review": 2})
        self.assertEqual(report["gaps"], [])
        self.assertEqual(report["pending_reviews"], ["defense-ab", "pivot-feel"])
        for item in ("air-drift", "launch-decay", "rage-off", "fresh-bonus-off", "shffl", "extended-dash-dance",
                     "training-colors", "double-jump", "shield-health", "power-shield", "platform-drop",
                     "shield-drop", "tech-in-place", "tech-roll", "missed-tech", "wall-tech",
                     "ground-dodges", "ledge-hog", "ledge-options", "ledge-dash", "ledgedash-timing",
                     "asdi-floor", "amsah-tech", "slideoff", "floor-contact", "multihit-defense", "throw-launch"):
            self.assertNotIn(item, report["gaps"])
        self.assertEqual(report["route_templates"], 14)
        self.assertFalse(report["gameplay_accepted"])

    def test_pivot_feel(self):
        rev = "a"*40
        a, b = "dash-dance", "perfect-pivot"
        rows = [dict(revision=rev, trial=n, facing=face, intent=intent, observed=actual, neutral_after=tick)
                for n, (face, intent, actual, tick) in enumerate(
                    [(1, a, a, None), (1, b, a, 2), (-1, a, b, 1), (-1, b, "other", 0)], 1)]
        data = dict(check="pivot-feel", revision=rev, rows=rows)
        result = coverage.review(data)
        self.assertEqual(result["by_intent"], {a: dict(attempts=2, mistakes=1), b: dict(attempts=2, mistakes=2)})
        self.assertEqual(result["player_review"], "pending")
        self.assertFalse(result["gameplay_accepted"])
        for change in [dict(facing=1), dict(intent=a), dict(observed="unknown"), dict(neutral_after=False),
                       dict(trial=2), dict(revision="b"*40)]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                coverage.review(dict(data, rows=rows[:-1]+[dict(rows[-1], **change)]))

    def test_defense_ab(self):
        rev = "b"*40
        rows = []
        for weight in ("light", "heavy"):
            for mode in ("di", "c-stick", "late-down", "pre-crouch", "both"):
                setup = f"{len(rows)+1:064x}"
                for profile in ("vanilla", "legacy"):
                    stock = profile == "vanilla"
                    rows.append(dict(trial=len(rows)+1, revision=rev, weight=weight, victim=weight+"-test",
                                     input=mode, profile=profile, setup=setup, punish_ticks=1 if stock else -2,
                                     true_combo=stock, escaped=not stock, ko_percent=110 if stock else 113))
        data = dict(check="defense-ab", revision=rev, rows=rows)
        result = coverage.review(data)
        self.assertEqual(len(result["legacy_minus_vanilla"]), 10)
        self.assertEqual(result["legacy_minus_vanilla"]["heavy/both"],
                         dict(punish_ticks=-3, true_combo=-1, escaped=1, ko_percent=3))
        self.assertEqual(result["player_review"], "pending")
        self.assertFalse(result["gameplay_accepted"])
        for change in [dict(setup="f"*64), dict(profile="vanilla"), dict(weight="light"), dict(revision="a"*40),
                       dict(ko_percent=True), dict(true_combo=1), dict(input="pre-crouch"), dict(victim="other")]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                coverage.review(dict(data, rows=rows[:-1]+[dict(rows[-1], **change)]))
        for incomplete in (rows[:-1], rows[2:], rows[:10]):
            with self.assertRaises(ValueError):
                coverage.review(dict(data, rows=incomplete))
        with self.assertRaises(ValueError):
            coverage.review(dict(data, rows=[dict(row, setup="a"*64) for row in rows]))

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
                              ("pivot-feel", "defense-ab"),
                              ("test_pivot_feel", "test_defense_ab"),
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
