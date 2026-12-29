"""Synthetic negative controls for the existing motion comparator.

No attack data is inferred here. The harness can detect a difference in a
reported field, but cannot establish a hitbox or validate the reference.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from copy import deepcopy
from pathlib import Path
import unittest

import motion
from scripts import press
from test_motion import plan


class MoveRoutes(unittest.TestCase):
    def route(self, name, setup, changes, phases, events, airborne=False):
        config = plan()
        code = min(config["fighters"])
        config["fighters"][code]["moves"] = {name: dict(setup=setup, changes=changes)}
        _, case, _, pads, header, ref = next(
            r for r in motion.schedule(config, Path()) if r[1].name == "move-" + name)
        rows = []
        for t, held in enumerate(pads):
            phase = phases[t-5] if 5 <= t < 5+len(phases) else "ready"
            rows.append(dict(frame=t, pads=held, damage=0, x=0, y=10 if airborne else 0,
                             vx=0, vy=0, grounded=not airborne, facing=1, phase=phase,
                             action=name if phase != "ready" else "idle",
                             actionable=phase == "ready", events=events.get(t, [])))
        return (case, header, ref, config["candidate"], pads), rows

    def reject_drift(self, route, changes):
        args, rows = route
        _, header, ref, build, _ = args
        traces = [dict(header=dict(header, role=role, build=revision), rows=deepcopy(rows))
                  for role, revision in (("reference", ref), ("candidate", build))]
        motion.check_case(*args, traces)
        for t, key, replacement in changes:
            with self.subTest(frame=t, field=key, case=args[0].name):
                row = traces[1]["rows"][t]
                saved = row[key]
                self.assertNotEqual(saved, replacement)
                row[key] = replacement
                with self.assertRaisesRegex(ValueError, f"frame {t} field {key} "):
                    motion.check_case(*args, traces)
                row[key] = saved

    def test_multihit_intervals_and_first_actionable(self):
        for air in (False, True):
            route = self.route("double-hit", "air" if air else "standing", [press(5, "a"), press(6)],
                               ["startup", "startup", "active", "recovery", "active", "recovery"],
                               {5: ["double-hit"], 7: ["first"], 9: ["second"]}, air)
            self.reject_drift(route, [(6, "phase", "active"), (7, "phase", "startup"),
                                      (8, "phase", "active"), (9, "phase", "recovery"),
                                      (10, "actionable", True), (11, "actionable", False)])

    def test_fixed_hit_damage_and_trajectory(self):
        config = plan()
        for percent in (0, 50, 100):
            _, case, _, pads, header, ref = next(
                r for r in motion.schedule(config, Path()) if r[1].name == f"launch-{percent}")
            for dx, dy in ((3, 4), (-3, 4), (4, -3)):
                rows = []
                for t, held in enumerate(pads):
                    elapsed = max(0, t-7)
                    rows.append(dict(frame=t, pads=held, damage=percent + (8 if t >= 6 else 0),
                                     x=dx*elapsed, y=dy*elapsed, vx=dx if elapsed else 0,
                                     vy=dy if elapsed else 0, grounded=False, facing=1, phase="ready",
                                     action="hit" if t >= 6 else "idle", actionable=t < 6,
                                     events={6: ["hit"], 8: ["launch"]}.get(t, [])))
                route = (case, header, ref, config["candidate"], pads), rows
                self.reject_drift(route, [(6, "damage", percent+7), (8, "vx", -dx),
                                          (8, "vy", -dy), (9, "x", dx), (9, "y", dy)])

    def test_grab_pummel_and_four_releases(self):
        for direction, x, y in (("forward", 100, 0), ("back", -100, 0),
                                ("up", 0, 100), ("down", 0, -100)):
            name = "grab-" + direction
            route = self.route(name, "standing", [press(5, "zr"), press(6), press(7, "a"),
                               press(8), press(9, x=x, y=y), press(10)],
                               ["startup", "active", "active", "active", "active", "recovery"],
                               {5: [name], 6: ["grab"], 7: ["pummel"], 9: ["throw-" + direction]})
            self.reject_drift(route, [(6, "events", []), (7, "events", []),
                                      (9, "events", ["escape"]), (10, "events", ["throw-" + direction])])

    def test_ground_and_air_charge_release_and_interrupt(self):
        for air in (False, True):
            route = self.route("charge", "air" if air else "standing", [press(5, "b"), press(9)],
                               ["startup"]*4 + ["active", "recovery"],
                               {5: ["charge"], 9: ["release", "spawn"], 12: ["despawn"]}, air)
            self.reject_drift(route, [(5, "grounded", air), (8, "events", ["release"]),
                                      (9, "events", ["interrupt"]), (10, "phase", "active"),
                                      (12, "events", [])])


if __name__ == "__main__":
    unittest.main()
