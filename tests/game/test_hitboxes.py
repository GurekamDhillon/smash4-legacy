"""Invented shapes and contacts for testing the recorder comparison only.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from contextlib import redirect_stderr, redirect_stdout
from copy import deepcopy
from io import StringIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import hitboxes


def example():
    common = dict(schema="s4-hitboxes-1", fighter="actor", target="dummy", stage="flat",
                  move="test-swing", script="0123456789abcdef")
    plan = dict(common, reference="anchor", candidate="a"*40, distances=[2, 9], heights=[0, 3], frames=7)
    trials = []
    for x in plan["distances"]:
        for y in plan["heights"]:
            rows = []
            for t in range(plan["frames"]):
                active = t in (1, 2, 4)
                hit = [dict(id="arm", a=[0, 1, 0], b=[2, 1, 0], radius=0.75),
                       dict(id="tip", a=[2, 1, 0], b=[2, 1, 0], radius=1)] if active else []
                hurt = [dict(id="torso", a=[x, y, 0], b=[x, y+2, 0], radius=0.75),
                        dict(id="head", a=[x, y+3, 0], b=[x, y+3, 0], radius=0.5)]
                # Identical overlapping geometry on ticks 1 and 2. Only the
                # recorder can decide if a second contact actually occurred.
                contacts = [["tip", "torso"]] if x == 2 and y == 0 and t in (1, 4) else []
                rows.append(dict(frame=t, attacker_origin=[0, 0, 0], target_origin=[x, y, 0],
                                 hitboxes=hit, hurtboxes=hurt, contacts=contacts))
            trials.append(rows)
    return (plan, *(dict(common, role=r, build=plan[r], trials=deepcopy(trials))
                    for r in ("reference", "candidate")))


class HitboxRoutes(unittest.TestCase):
    def test_geometry_windows_and_contacts(self):
        plan, ref, candidate = example()
        for rows in candidate["trials"]:
            for row in rows:
                row["hitboxes"].reverse()
                row["hurtboxes"].reverse()
        candidate["trials"].reverse()
        self.assertEqual(hitboxes.compare(plan, ref, candidate),
                         dict(trials=4, frames=28, active_frames=12, contact_pairs=2,
                              contact_trials=1, gameplay_accepted=False))
        for group in ("hitboxes", "hurtboxes"):
            for key in ("a", "b", "radius"):
                for axis in range(3 if key != "radius" else 1):
                    with self.subTest(group=group, key=key, axis=axis):
                        changed = deepcopy(candidate)
                        item = changed["trials"][0][2][group][0]
                        if key == "radius":
                            item[key] += 0.01
                        else:
                            item[key][axis] += 0.01
                        with self.assertRaisesRegex(ValueError, f"frame 2 {group} mismatch"):
                            hitboxes.compare(plan, ref, changed)
        for frame, pairs in ((1, []), (1, [["arm", "torso"]]), (2, [["tip", "torso"]])):
            changed = deepcopy(candidate)
            changed["trials"][-1][frame]["contacts"] = pairs
            with self.assertRaisesRegex(ValueError, f"frame {frame} contacts mismatch"):
                hitboxes.compare(plan, ref, changed)
        for frame in (2, 3, 4):
            changed = deepcopy(candidate)
            rows = changed["trials"][0]
            rows[frame]["hitboxes"] = rows[1]["hitboxes"] if frame == 3 else []
            with self.assertRaisesRegex(ValueError, f"frame {frame} hitboxes mismatch"):
                hitboxes.compare(plan, ref, changed)

    def test_identical_malformed_traces(self):
        def reject(mutate, reason):
            plan, ref, candidate = example()
            for trace in (ref, candidate):
                mutate(trace["trials"][0])
            with self.assertRaisesRegex(ValueError, reason):
                hitboxes.compare(plan, ref, candidate)

        reject(lambda rows: rows.pop(), "frame count")
        reject(lambda rows: rows[2].update(frame=1), "index")
        reject(lambda rows: rows[1].update(contacts=[["missing", "head"]]), "invalid contact")
        reject(lambda rows: rows[1]["contacts"].extend(rows[1]["contacts"]), "invalid contact")
        reject(lambda rows: rows[1]["hitboxes"].append(rows[1]["hitboxes"][0]), "duplicate")
        reject(lambda rows: rows[1].update(hurtboxes=[]), "missing neutral")
        reject(lambda rows: rows[2].update(hitboxes=[{}]*65), "count")
        reject(lambda rows: rows[1].update(contacts=[[]]*257), "contacts")
        for v in (False, -1, 0, float("nan"), float("inf"), 10**100):
            reject(lambda rows: rows[2]["hitboxes"][0].update(radius=v), "radius")
        for v in (True, "0", float("-inf"), float("nan"), 10**100):
            reject(lambda rows: rows[2]["hurtboxes"][0].update(a=[0, 1, v]), "endpoint")

    def test_incomplete_sweeps(self):
        for mode in ("inactive", "all hits", "no hits", "duplicate", "truncated", "no trial"):
            plan, ref, candidate = example()
            for trace in (ref, candidate):
                trials = trace["trials"]
                if mode == "inactive":
                    for row in trials[1]:
                        row["hitboxes"] = []
                elif mode == "all hits":
                    for rows in trials:
                        rows[1]["contacts"] = [["arm", "torso"]]
                elif mode == "no hits":
                    for row in trials[0]:
                        row["contacts"] = []
                elif mode == "duplicate":
                    trials[1] = trials[0]
                elif mode == "truncated":
                    trials[1][-1]["hitboxes"] = trials[1][1]["hitboxes"]
                else:
                    trials.pop()
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                hitboxes.compare(plan, ref, candidate)

    def test_identity_and_limits(self):
        plan, ref, candidate = example()
        for key, value in (("reference", plan["candidate"].upper()), ("frames", 3601),
                           ("heights", [1, 1]), ("distances", [0]), ("distances", [-1, 2])):
            with self.assertRaises(ValueError):
                hitboxes.validate(dict(plan, **{key: value}))
        with self.assertRaisesRegex(ValueError, "sweep size"):
            hitboxes.validate(dict(plan, heights=[0, 1, 2], frames=3600))
        for key in ("role", "build", "schema", "fighter", "target", "stage", "move", "script"):
            with self.assertRaises(ValueError):
                hitboxes.compare(plan, ref, dict(candidate, **{key: "changed"}))

    def test_private_file_entrypoint(self):
        with TemporaryDirectory() as folder:
            paths = [Path(folder)/f"{n}.json" for n in range(3)]
            for path, data in zip(paths, example(), strict=True):
                path.write_text(json.dumps(data), encoding="utf8")
            with patch("sys.argv", ["hitboxes.py", *map(str, paths)]), redirect_stdout(StringIO()) as out:
                hitboxes.main()
                self.assertEqual(json.loads(out.getvalue())["frames"], 28)
            paths[2].write_text('{"x":1,"x":2}', encoding="utf8")
            for last, reason in ((paths[1], "same capture"), (paths[2], "duplicate JSON")):
                with patch("sys.argv", ["hitboxes.py", *map(str, (*paths[:2], last))]), \
                        redirect_stderr(StringIO()) as err, self.assertRaises(SystemExit):
                    hitboxes.main()
                self.assertIn(reason, err.getvalue())


if __name__ == "__main__":
    unittest.main()
