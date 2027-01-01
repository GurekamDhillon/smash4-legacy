"""Synthetic landing_window_match log fixtures. No game installation needed."""
# SPDX-License-Identifier: GPL-3.0-or-later
import struct
import unittest

from landing_window_compare import LENGTH, SIDES, compare


def word(n):
    return struct.unpack(">I", struct.pack(">f", n))[0]


def fixture(auto, sides=("n",)):
    """Two different startup, floor, animation, input and lag values."""
    modes = ("plain", *sides)
    start, hit, floor, contact = (2, 3), (4, 6), (2, 5), (10, 12)
    kind, lag = (3, 6), (8, 7)
    audit = {"fighters": [
        {"attribute_row": kind[s], "moves": [
            {"side": side, "attack": 300 + s*10 + j, "landing": 500 + s*10 + j,
             "native_landing_lag": lag[s]} for j, side in enumerate(modes) if j]}
        for s in range(2)]}
    mode = "auto" if auto else "stock"
    lines = [f"landing-window 1 {mode} 1234567890ABCDEF 3 6 2 3 {len(modes)}"]

    def state(s, j, t, elapsed):
        action, motion, y, rise, rate = 0, 1, floor[s], 0, 1
        if elapsed is not None or 0 <= t < contact[s]:
            k = t if elapsed is None else elapsed
            if k < start[s]:
                action, motion = 10, 24
            else:
                action, motion, rise, y = 11, 26, 1, floor[s]+1
                if j and elapsed is None and t >= hit[s]:
                    action, motion = 52, 300 + s*10 + j
        elif t >= contact[s]:
            if j:
                action, motion = 24, 500 + s*10 + j
                rate = 2 if auto else 1
            else:
                action, motion = 23, 58
        return [s, 71+s, kind[s], action, motion, 0, 0, 0, word(rate), 0, word(y), 0, 0, 1,
                0, word(rise)] + [0]*14

    def emit(phase, j, t, pressed=None, elapsed=None):
        actors = [n for s in range(2) for n in state(s, j, t, elapsed if pressed == s else None)]
        header = f"obs {phase} {j} {t} {100+t} " + " ".join(f"{n:016X}" for n in (101, 102, 103, 104))
        lines.append(header + " " + " ".join(f"{v:08X}" for v in actors))

    for j, side in enumerate(modes):
        lines.append(f"trial {j} {side} " + ("4 6" if j else f"{LENGTH} {LENGTH}"))
        for t in range(-1, LENGTH):
            emit(0, j, t)
    for j in reversed(range(1, len(modes))):
        for s in range(2):
            first = contact[s] + (lag[s]//2 if auto else lag[s])
            for t in range(contact[s], first):
                emit(1+s, j, t)
            for phase in (1+s, 3+s):
                for n in range(7):
                    emit(phase, j, first+n, s, n)
            lines.append(f"window {j} {s} {contact[s]} {first}")
    lines.extend(["plain 0 10", "plain 1 12", f"done {len(modes)} {2*len(sides)} {14*len(sides)}"])
    return ("\n".join(lines)+"\n").encode(), audit


class LandingWindows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stock, cls.audit = fixture(False)
        cls.auto, _ = fixture(True)

    def test_all_sides(self):
        control, audit = fixture(False, SIDES)
        auto, _ = fixture(True, SIDES)
        rows = compare(control, auto, audit)
        self.assertEqual(len(rows), 10)
        self.assertIn("f P1 contact 10 immediate X 18->14 lag 8->4", rows)
        self.assertIn("lw P2 contact 12 immediate X 19->15 lag 7->3", rows)

    def test_interruption_before_missing_floor(self):
        for side, seat, hit in (("hi", 0, 4), ("lw", 1, 6)):
            stock, audit = fixture(False, (side,))
            auto, _ = fixture(True, (side,))
            rows = stock.decode().splitlines()
            for i, row in enumerate(rows):
                if row.startswith("obs 0 1 ") and int(row.split()[3]) >= hit:
                    words = row.split()
                    offset = 30*seat
                    words[12+offset:14+offset] = ["00000104", "000001B9"]
                    words[19+offset] = f"{word(20):08X}"
                    rows[i] = " ".join(words)
            reason = f"stock {side} P{seat+1} wrong aerial at tick {hit}, status 260, motion 441"
            with self.assertRaisesRegex(ValueError, reason):
                compare("\n".join(rows).encode(), auto, audit)

    def test_reject_altered_samples(self):
        def changed(key, field, value):
            lines = self.auto.decode().splitlines()
            index, = (i for i, line in enumerate(lines) if line.startswith("obs "+key+" "))
            fields = lines[index].split()
            self.assertNotEqual(fields[field], value)
            fields[field] = value
            lines[index] = " ".join(fields)
            return "\n".join(lines).encode()

        for case in [
                ("0 1 2", 5, "0000000000000001"),  # pre-strike memory differs
                ("1 1 13", 17, "3F800000"),    # a press silently changed the landing rate
                ("0 1 2", 10, "000000FF"),      # owner changed
                ("0 1 2", 24, "00000000"),      # no takeoff impulse
                ("0 1 4", 13, "00000001"),      # wrong aerial
                ("0 1 10", 19, "40004000"),    # motion without floor contact
                ("0 1 10", 13, "00000001"),    # wrong landing
                ("0 1 10", 14, "3F800000"),    # clock already running
                ("1 1 13", 12, "0000000A"),    # early X worked
                ("1 1 14", 12, "00000018"),    # scheduled X missed
                ("1 1 16", 19, "40000000"),    # no second takeoff
                ("3 1 17", 7, "0000000000000001"),  # corrected draw differs
                ("4 1 16", 8, "0000000000000002"),  # corrected audio differs
        ]:
            with self.subTest(row=case), self.assertRaises(ValueError):
                compare(self.stock, changed(*case), self.audit)

    def test_incompatible_inputs(self):
        for bad in (self.stock, self.auto[:-8], self.auto + b"unexpected\n",
                    self.auto.replace(b"1234567890ABCDEF", b"1234567890ABCDE0"),
                    self.auto.replace(b"trial 1 n 4 6", b"trial 1 n 4 5")):
            with self.assertRaises(ValueError):
                compare(self.stock, bad, self.audit)
        with self.assertRaises(ValueError):
            compare(self.stock, self.auto, {"fighters": []})

    def test_first_divergence_identifies_step_seat_and_channel(self):
        for column, channel in [(4, "pictures"), (5, "memory"), (6, "threads"),
                                (7, "draw"), (8, "audio"), (12, "P1 status"),
                                (49, "P2 y"), (68, "P2 kinetic component 15")]:
            lines = self.auto.decode().splitlines()
            index, = (i for i, line in enumerate(lines) if line.startswith("obs 3 1 17 "))
            fields = lines[index].split()
            fields[column] = "999" if column == 4 else "1".zfill(16 if column < 9 else 8)
            lines[index] = " ".join(fields)
            with self.subTest(channel=channel), self.assertRaisesRegex(
                    ValueError, f"auto n P1 correction 4/7 at tick 17 differs in {channel}$"):
                compare(self.stock, "\n".join(lines).encode(), self.audit)


if __name__ == "__main__":
    unittest.main()
