# SPDX-License-Identifier: GPL-3.0-or-later
"""Synthetic format and pairing tests. No title execution or private inputs."""
import unittest

import landing_jump_compare as reader


def captures(buttons=None):
    result = []
    keys = (buttons or "x,x").split(",")
    for mode in reader.MODES:
        lines = ["window " + mode]
        if buttons:
            lines.append("buttons " + buttons)
        lines.append("control 129")
        short = {"stock": None, "0,10": 0, "10,0": 1}[mode]
        for b in range(-1, 13):
            lead = 10 if b == 12 else b
            for k in range(88):
                states, masks, memory = [], [], 1
                for seat, (contact, squat, rise) in enumerate(((52, 66, 71), (35, 51, 55))):
                    active = lead == 0 or (seat != short and 1 <= lead <= 10)
                    state = (24, 109) if k == contact else (0, 0)
                    if active and k in (squat, rise):
                        state = (10, 24) if k == squat else (11, 26)
                    states.extend(state)
                    blocked = seat == short and lead > 0 and (
                        k == squat-lead or (b == 12 and squat-10 <= k <= squat))
                    masks.append({"x": 4, "y": 8}[keys[seat]] if blocked else 0)
                    if lead >= 0 and k == squat-lead and not blocked:
                        memory += seat+1
                lines.append(" ".join(map(str, ["tick", b, k, *states, *masks, k+1,
                                                 f"{memory:016X}", *(["A"*16]*3)])))
            if b != 12:
                lines.append(f"checked {b}")
        if short is not None:
            count = 0
            for seat in (0, 1):
                for w in range(11):
                    for lead in (0, w, w+1):
                        count += 7
                        ok = [lead == 0 or (side == seat and lead <= w) for side in (0, 1)]
                        if buttons is not None:
                            start = (66, 51)[seat] - lead - 1
                            for k in range(start, start+7):
                                values = []
                                for s, (squat, rise) in enumerate(((66, 71), (51, 55))):
                                    state = (24, 109) if k == (52, 35)[s] else (0, 0)
                                    if ok[s] and k in (squat, rise):
                                        state = (10, 24) if k == squat else (11, 26)
                                    values.extend(state)
                                for s in range(2):
                                    size = w if s == seat else 0
                                    suppressed = size < 10 and lead > size and k == (66, 51)[s]-lead
                                    values.append({"x": 4, "y": 8}[keys[s]] if suppressed else 0)
                                for tag in ("reference", "restored"):
                                    lines.append(" ".join(map(str, [tag, seat, w, "tick", lead, k,
                                                                    *values, k+1, *(["A"*16]*4)])))
                        lines.append(f"boundary {seat} {w} {lead} {10*ok[0]} {10*ok[1]} "
                                     f"{26*ok[0]} {26*ok[1]} {count}")
            lines.append("SWEEP 66 462")
        lines.append(reader.END)
        result.append(("\n".join(lines)+"\n").encode())
    return result


class JumpComparison(unittest.TestCase):
    def test_binding_and_legacy_output(self):
        for binding in (None, "x,x", "x,y", "y,x", "y,y"):
            with self.subTest(binding=binding):
                report = reader.compare(captures(binding), binding)
                self.assertEqual(report["seat_ticks"], 4928)
                self.assertEqual(report["boundaries"], 132)
                self.assertEqual(report["reported_sweep_steps"], 924)
                self.assertEqual(report["compared_sweep_steps"], 924 if binding else 0)

    def test_rewind_samples_are_required_and_compared(self):
        logs = captures("x,y")
        row = next(line for line in logs[1].splitlines() if line.startswith(b"restored 1 9 tick 10 41 "))
        for changed in (b"", row[:-1]+b"B", row.replace(b"tick 10 41", b"tick 10 42")):
            with self.assertRaises(ValueError):
                reader.compare([logs[0], logs[1].replace(row, changed, 1), logs[2]], "x,y")
        with self.assertRaisesRegex(ValueError, "rewind mask"):
            reader.compare([logs[0], logs[1].replace(b"tick 10 41 0 0 0 0 0 8 42 A",
                                                     b"tick 10 41 0 0 0 0 0 4 42 A"), logs[2]], "x,y")

    def test_mixed_routes(self):
        logs = captures("x,y")
        for binding in (None, "y,x", "x,x", "x,Y"):
            with self.assertRaises(ValueError):
                reader.compare(logs, binding)
        with self.assertRaises(ValueError):
            reader.compare([logs[0], logs[2], logs[1]], "x,y")
        with self.assertRaises(ValueError):
            reader.compare([logs[0], logs[1].replace(b"buttons x,y", b"buttons x,x"), logs[2]], "x,y")

    def test_wrong_state_mask_count_or_prefix(self):
        logs = captures("x,y")
        for old, new in (
            (b"tick 12 50 0 0 0 0 0 8", b"tick 12 50 0 0 0 0 0 4"),
            (b"tick 12 51 0 0 0 0 0 8", b"tick 12 51 0 0 0 0 0 0"),
            (b"tick 1 50 0 0 0 0 0 8 51 0000000000000001",
             b"tick 1 50 0 0 0 0 0 8 51 0000000000000003"),
            (b"tick 1 60 0 0 0 0 0 0 61 0000000000000001",
             b"tick 1 60 0 0 0 0 0 0 61 0000000000000002"),
            (b"tick 2 48 0 0 0 0 0 0 49", b"tick 2 48 0 0 0 0 0 0 50"),
            (b"tick 2 75 0 0 0 0", b"tick 2 75 0 0 0 1"),
            (b"boundary 0 0 1 0 0 0 0 21", b"boundary 0 0 1 0 1 0 0 21"),
            (b"boundary 0 0 1 0 0 0 0 21", b"boundary 0 0 1 0 0 0 0 20"),
            (b"SWEEP 66 462", b"SWEEP 66 461"),
            (b"COMPLETE", b"FAIL"),
        ):
            with self.subTest(old=old):
                self.assertIn(old, logs[2])
                with self.assertRaises(ValueError):
                    reader.compare([*logs[:2], logs[2].replace(old, new, 1)], "x,y")


if __name__ == "__main__":
    unittest.main()
