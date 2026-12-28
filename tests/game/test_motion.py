"""Synthetic controls. No simulation results or fighter data are bundled.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from copy import deepcopy
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import motion
from scripts import encode, press


def plan(scope="pilots"):
    roster = motion.PILOTS if scope == "pilots" else motion.VETERANS
    if scope == "extended":
        roster = roster | {"new_1"}
    fighter = dict(timing=dict(jump=4, descent=24, attack=20, run=20, turn=3),
                   moves={"example": dict(setup="standing", changes=[press(5, "a"), press(6)])})
    return dict(scope=scope, candidate="a" * 40, frames=60, stage="test", fixed_hit="test_hit",
                fighters={code: deepcopy(fighter) for code in roster},
                references=dict(movement="test_motion", moves="test_actions",
                                tech="test_tech", newcomer="test_new"))


def captures(case, header, ref, pads):
    rows = []
    for t, held in enumerate(pads):
        active = 5 <= t < 10
        events = list(case.events[t-5:t-4]) if active else []
        dx = -1 if case.name == "wavedash-left" else 1
        phase = {5: "startup", 6: "active", 7: "recovery"}.get(t, "ready")
        hit = int(case.setup == "fixed-hit" and t >= 5)
        rows.append(dict(frame=t, pads=held, x=dx * min(5, max(0, t - 4)), vx=dx if active else 0,
                         y=int(active), vy=int(t == 5) - int(t == 10), damage=case.damage + hit,
                         action="test" if active else "idle", phase=phase, events=events, facing=1,
                         grounded=not active, actionable=phase == "ready"))
    if case.name == "fast-fall":
        down = next(t for t, held in enumerate(pads) if held[2] < 0)
        for t, row in enumerate(rows):
            air = 9 <= t <= down
            row.update(x=0, vx=0, y=(1 if t == down else 3) if air else 0,
                       vy={9: 3, down: -2}.get(t, 0), grounded=not air,
                       events={down: ["fast-fall"], down+1: ["land"]}.get(t, []))
    if case.name.startswith("wavedash-") or case.name == "waveland":
        trigger = next(t for t, held in enumerate(pads) if held[6])
        for t, row in enumerate(rows):
            row.update(grounded=not 9 <= t <= trigger, y=int(9 <= t <= trigger),
                       vy=int(t == 9)-int(t == trigger+1),
                       vx=dx if trigger < t <= trigger+4 else 0,
                       x=dx*min(4,max(0,t-trigger)),
                       events={9:[case.events[0]], trigger+1:[case.events[2]]}.get(t, []))
        rows[trigger]["events"].append("air-dodge")
    return [dict(header=dict(header, role=role, build=build), rows=deepcopy(rows))
            for role, build in (("reference", ref), ("candidate", "a" * 40))]


class Motion(unittest.TestCase):
    def test_fixture_includes_both_dash_inputs_without_a_plan(self):
        with patch.object(motion.subprocess, "run") as run:
            motion.fixture(Path("contract"), Path("image"))
        scripts = {p.stem for p in run.call_args.args[0][3::2]}
        self.assertEqual(len(scripts), 26)
        self.assertTrue({"dash-run-stop","dash-run-stop-left"} <= scripts)

    def sample(self, name="dash-run-stop"):
        for _, case, _, pads, header, ref in motion.schedule(plan(), Path()):
            if case.name == name:
                return case, header, ref, "a" * 40, pads, captures(case, header, ref, pads)
        self.fail(name)

    def test_complete_pilots_and_missing_case(self):
        p = plan()
        with TemporaryDirectory() as tmp:
            folder = Path(tmp) / "test"
            motion.prepare(p, folder)
            with self.assertRaises(FileExistsError):
                motion.prepare(p, folder)
            for base, case, _, pads, meta, ref in motion.schedule(p, folder):
                for trace in captures(case, meta, ref, pads):
                    (base / (trace["header"]["role"] + ".json")).write_text(json.dumps(trace), encoding="utf-8")
            summary = motion.compare(p, folder)
            self.assertFalse(summary["accepted"])
            self.assertEqual(set(summary["fighters"]), motion.PILOTS)
            for row in summary["fighters"].values():
                self.assertEqual(row, dict(movement=24, moves=1, move_ids=["example"], frames=1500, differences=0))
            (base / "candidate.json").unlink()
            with self.assertRaisesRegex(ValueError, "move-example"):
                motion.compare(p, folder)
            (base / "input.txt").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "changed script"):
                motion.compare(p, folder)

    def test_mirrored_dash(self):
        p = plan()
        p["mirror_dash"] = 1
        with self.assertRaisesRegex(ValueError, "mirror_dash"):
            motion.validate(p)
        p["mirror_dash"] = True
        routes = [item for item in motion.schedule(p, Path()) if item[1].name.startswith("dash-run-stop")]
        self.assertEqual(len(routes), 2 * len(motion.PILOTS))
        self.assertNotEqual(routes[0][4]["script"], routes[1][4]["script"])
        for sign, (_, case, _, pads, header, ref) in zip((1, -1) * len(motion.PILOTS), routes, strict=True):
            self.assertEqual(header["setup"], "standing-right" if sign > 0 else "standing-left")
            self.assertEqual([p[1] for p in pads], [0]*5 + [100*sign]*40 + [0]*15)
            pair = captures(case, header, ref, pads)
            for trace in pair:
                for t, row in enumerate(trace["rows"]):
                    row.update(facing=sign, grounded=True, y=0, vy=0, vx=sign if 5 <= t < 45 else 0,
                               x=sign * min(40, max(0, t - 4)),
                               events={5: ["dash"], 25: ["run"], 45: ["stop"]}.get(t, []))
            args = (case, header, ref, p["candidate"], pads)
            motion.check_case(*args, pair)
            # The transition can lag behind the input. It still needs its
            # own physical movement, not displacement borrowed from startup.
            delayed = deepcopy(pair)
            for trace in delayed:
                rows = trace["rows"]
                rows[5].update(events=[], vx=0, x=0)
                rows[6]["events"] = ["dash"]
            motion.check_case(*args, delayed)
            for fault in ("before-dash", "split", "wrong-stick"):
                bad = deepcopy(pair)
                for trace in bad:
                    rows = trace["rows"]
                    if fault == "before-dash":
                        rows[5]["events"] = []
                        rows[24].update(events=["dash"], vx=0, x=rows[23]["x"])
                    elif fault == "split":
                        # Positive speed only while stationary, displacement
                        # only when speed is zero. Net movement still looks right.
                        for row in rows[5:25]:
                            row.update(vx=sign if row["frame"] == 5 else 0,
                                       x=0 if row["frame"] == 5 else sign)
                    else:
                        rows[5]["pads"][1] *= -1
                error = "frame 5 reference applied pads" if fault == "wrong-stick" else "dash/run direction"
                with self.assertRaisesRegex(ValueError, error):
                    motion.check_case(*args, bad)
            # A plausible-looking reference is insufficient if the candidate
            # changes a single tick of startup, run speed, braking or rest.
            for tick, change, field in ((5, dict(vx=0), "vx"), (25, dict(events=[]), "events"),
                                        (30, dict(vx=2*sign), "vx"), (46, dict(vx=sign), "vx"),
                                        (59, dict(x=41*sign), "x")):
                changed = deepcopy(pair)
                changed[1]["rows"][tick].update(change)
                with self.assertRaisesRegex(ValueError, f"frame {tick} field {field}"):
                    motion.check_case(*args, changed)
            for tick, change, error in ((0, dict(facing=-sign), "setup"), (4, dict(facing=-sign), "setup"),
                                        (2, dict(events=["dash"]), "repeated transition"),
                                        (29, dict(events=["run"]), "repeated transition"),
                                        (51, dict(events=["stop"]), "repeated transition"),
                                        (6, dict(grounded=False), "ground"),
                                        (7, dict(events=["stop"]), "timing"), (24, dict(x=-sign), "direction"),
                                        (28, dict(vx=-sign), "direction"), (46, dict(vx=-sign), "reversed"),
                                        (47, dict(x=39*sign), "position reversed"),
                                        (59, dict(vx=sign), "incomplete")):
                both = deepcopy(pair)
                for trace in both:
                    trace["rows"][tick].update(change)
                with self.assertRaisesRegex(ValueError, error):
                    motion.check_case(*args, both)

    def test_fast_fall_requires_down_descent_and_contact(self):
        c = self.sample("fast-fall")
        motion.check_case(*c)
        down = next(t for t, held in enumerate(c[4]) if held[2] < 0)
        for tick, change, reason in ((down-1, dict(events=["fast-fall"]), "before down"),
                                     (down, dict(vy=0), "not descending"),
                                     (down, dict(grounded=True), "landing transition"),
                                     (down+1, dict(grounded=False), "landing transition")):
            bad = deepcopy(c)
            for trace in bad[-1]:
                trace["rows"][tick].update(change)
            with self.assertRaisesRegex(ValueError, reason):
                motion.check_case(*bad)

    def test_slide_requires_diagonal_trigger_and_actual_ground_motion(self):
        for name in ("wavedash-left", "wavedash-right", "waveland"):
            c = self.sample(name)
            motion.check_case(*c)
            trigger = next(t for t, held in enumerate(c[4]) if held[6])
            for bad, reason in (("early", "before diagonal"), ("air", "contact"),
                                ("late", "grounded slide"), ("inert", "grounded slide")):
                broken = deepcopy(c)
                for trace in broken[-1]:
                    rows = trace["rows"]
                    if bad == "early":
                        rows[trigger-1]["events"] = [c[0].events[0], "air-dodge"]
                    elif bad == "air":
                        rows[trigger+1]["grounded"] = False
                    elif bad == "late":
                        for row in rows[trigger+1:trigger+3]:
                            row["vx"] = 0
                    else:
                        rows[trigger]["vx"] = 1
                        for row in rows[trigger+1:]:
                            row["vx"] = 0
                with self.subTest(case=name, reason=reason), self.assertRaisesRegex(ValueError, reason):
                    motion.check_case(*broken)

    def test_rosters(self):
        for mode, expected in (("pilots", 6), ("veterans", 23), ("extended", 24)):
            p = plan(mode)
            self.assertEqual(sum(1 for _ in motion.schedule(p, Path())), 25 * expected)
            p["fighters"].pop(next(iter(motion.PILOTS)))
            with self.assertRaisesRegex(ValueError, "roster"):
                motion.validate(p)
        p = plan()
        for spec in p["fighters"].values():
            spec["moves"].clear()
        with self.assertRaisesRegex(ValueError, "inventory"):
            list(motion.schedule(p, Path()))

    def test_retiming_and_fixed_hit(self):
        p = plan()
        def scripts():
            return {case.name: (header["script"], header["fixed_hit"], header["damage"])
                    for _, case, _, _, header, _ in motion.schedule(p, Path()) if header["fighter"] == "Mr"}
        original = scripts()
        hit = [original[f"launch-{d}"] for d in (0, 50, 100)]
        self.assertEqual([x[2] for x in hit], [0, 50, 100])
        self.assertEqual(len({x[:2] for x in hit}), 1)
        self.assertNotEqual(original["perfect-pivot"], original["dash-dance"])
        p["fighters"]["Mr"]["timing"]["jump"] += 1
        self.assertNotEqual(original["wavedash-left"], scripts()["wavedash-left"])

    def test_invalid_scripts(self):
        for changes in ([press(0, "a")], [press(1, "a"), press(1)], [press(1, "a+plus")],
                        [press(2, "a+a")], [press(4, x=101)], [press(5, rt=-1)], [press(20)], [press(5)]):
            with self.assertRaises(ValueError):
                encode(changes, 20)

    def test_revision_aliases(self):
        p = plan()
        for label in p["references"]:
            bad = deepcopy(p)
            bad["references"][label] = "Aa" * 20
            with self.assertRaisesRegex(ValueError, "reference ids"):
                motion.validate(bad)
        p["references"].update(movement="b" * 40, tech="B" * 40)
        with self.assertRaisesRegex(ValueError, "separate technique"):
            motion.validate(p)
        p["references"].update(tech="C" * 40)
        motion.validate(p)

    def test_header_identity(self):
        values = dict(build="b" * 40, setup="wrong", stage="elsewhere", fixed_hit="wrong",
                      role="reference", script="0" * 16, fighter="other", damage=True, frames=60.0)
        for key, value in values.items():
            case = self.sample()
            case[-1][1]["header"][key] = value
            with self.assertRaisesRegex(ValueError, f"candidate header {key}"):
                motion.check_case(*case)

    def test_first_different_frame(self):
        for key, other in dict(x=1e-14, y=2, vx=3, vy=4, damage=1, action="fall",
                               grounded=True, facing=-1, actionable=True, events=["other"]).items():
            c = self.sample()
            rows = c[-1][1]["rows"]
            rows[5][key] = other
            rows[6]["frame"] = 0
            with self.assertRaisesRegex(ValueError, f"frame 5 field {key}"):
                motion.check_case(*c)

    def test_timing(self):
        c = self.sample("move-example")
        c[-1][1]["rows"][6]["phase"] = "startup"
        with self.assertRaisesRegex(ValueError, "frame 6 field phase"):
            motion.check_case(*c)
        for side in c[-1]:
            side["rows"][6]["phase"] = "ready"
        with self.assertRaisesRegex(ValueError, "timing window"):
            motion.check_case(*c)

    def test_stale_action_and_unfinished_jump(self):
        c = self.sample("move-example")
        for side in c[-1]:
            side["rows"][2]["phase"] = "startup"
        with self.assertRaisesRegex(ValueError, "unrelated action"):
            motion.check_case(*c)
        c = self.sample("double-jump")
        for side in c[-1]:
            for row in side["rows"][5:]:
                row["grounded"] = False
        with self.assertRaisesRegex(ValueError, "no landing"):
            motion.check_case(*c)

    def test_inert_or_untriggered(self):
        for name, message in (("fall", "stationary"), ("short-hop", "missing ordered"),
                              ("launch-50", "did not connect"), ("wavedash-left", "slide direction")):
            c = self.sample(name)
            for trace in c[-1]:
                for row in trace["rows"]:
                    if name == "fall":
                        row.update(x=0, y=0, vx=0, vy=0)
                    elif name == "short-hop":
                        row["events"] = []
                    elif name == "launch-50":
                        row["damage"] = 50
                    else:
                        row["x"] *= -1
            with self.assertRaisesRegex(ValueError, message):
                motion.check_case(*c)

    def test_fixed_hit_evidence(self):
        for bad, reason in (("early", "one hit"), ("second", "one hit"),
                            ("drift", "target moved"), ("early_damage", "at contact"),
                            ("late_damage", "at contact"), ("inert", "motion at launch"),
                            ("velocity_only", "motion at launch"), ("opposite", "motion at launch"),
                            ("late", "motion at launch")):
            with self.subTest(bad=bad):
                c = self.sample("launch-50")
                for trace in c[-1]:
                    rows = trace["rows"]
                    if bad == "early":
                        rows[3]["events"] = ["hit", "launch"]
                    elif bad == "second":
                        rows[12]["events"] = ["hit"]
                    elif bad == "drift":
                        rows[2]["vx"] = 1
                    elif bad == "early_damage":
                        rows[3]["damage"] += 1
                    elif bad == "late_damage":
                        rows[5]["damage"] = 50
                    else:
                        # Contact already moved the target, so a whole-trace
                        # motion check alone would accept these rows.
                        for t, r in enumerate(rows[6:], 6):
                            if bad == "opposite":
                                r.update(vx=-1, x=t, vy=0, y=1)
                            elif bad == "late" and t >= 12:
                                r.update(vx=1, x=t)
                            else:
                                r.update(vx=int(bad == "velocity_only"), x=1, vy=0, y=1)
                with self.assertRaisesRegex(ValueError, reason):
                    motion.check_case(*c)

    def test_fixed_hit_trial_set(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            p = plan()
            code = min(motion.PILOTS)
            launches = [s for s in motion.schedule(p, folder)
                        if s[4]["fighter"] == code and s[1].setup == "fixed-hit"]
            self.assertEqual([s[1].damage for s in launches], [0, 50, 100])
            for base, case, text, pads, header, ref in launches:
                base.mkdir(parents=True)
                (base / "input.txt").write_bytes(text.encode("ascii"))
                for trace in captures(case, header, ref, pads):
                    rows = trace["rows"]
                    if case.damage == 100:
                        rows[5]["events"] = ["hit", "launch"]
                        rows[6]["events"] = []
                        rows[5]["vx"] = 2
                    (base / (trace["header"]["role"] + ".json")).write_text(json.dumps(trace))
            with patch.object(motion, "schedule", return_value=launches):
                motion.compare(p, folder)
                for bad, reason in (("candidate", "frame 7 field vx"), ("setup", "different fixed-hit"),
                                    ("tick", "different fixed-hit")):
                    with self.subTest(bad=bad):
                        base, case, _, pads, header, ref = launches[1]
                        for trace in captures(case, header, ref, pads):
                            rows = trace["rows"]
                            if bad == "candidate" and trace["header"]["role"] == "candidate":
                                rows[7]["vx"] += 1
                            elif bad == "setup":
                                for row in rows:
                                    row["x"] += 1
                            elif bad == "tick":
                                for t in range(len(rows)-1, 4, -1):
                                    rows[t] = dict(rows[t-1], frame=t, pads=pads[t])
                            (base / (trace["header"]["role"] + ".json")).write_text(json.dumps(trace))
                        with self.assertRaisesRegex(ValueError, reason):
                            motion.compare(p, folder)

    def test_dropped_frame_and_bad_input(self):
        c = self.sample()
        c[-1][1]["rows"].pop()
        with self.assertRaisesRegex(ValueError, "candidate length"):
            motion.check_case(*c)
        for key, value in dict(frame=4, pads=[0] * 14, vx=float("inf"), x=True, action="").items():
            c = self.sample()
            c[-1][1]["rows"][5][key] = value
            with self.assertRaisesRegex(ValueError, "frame 5 candidate"):
                motion.check_case(*c)

    def test_json(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "input.json"
            for text in ('{"a":1,"a":2}', '{"a":NaN}', '[Infinity]'):
                path.write_text(text, encoding="utf-8")
                with self.assertRaises(ValueError):
                    motion.read(path)


if __name__ == "__main__":
    unittest.main()
