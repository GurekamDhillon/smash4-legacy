# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from attack_control import review
from title_reference import review_seats


class AttackControl(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.trace, self.repeat, self.base, self.attack, self.neutral = [
            Path(tmp.name)/s for s in ("trace", "repeat", "base", "attack", "neutral")]
        self.rev = "a"*40
        self.write()

    def write(self, change=12, button="a", second="none", x=0, at=12, tail=""):
        for tested, script, dest in ((True, self.attack, self.trace), (False, self.neutral, self.base)):
            lines = ["s4 input script 1", "0 1 gamepad none 0 0 0 0 0 0", "0 2 pro none 0 0 0 0 0 0",
                     f"{at} 1 gamepad {button if tested else second} {x if tested else 0} 0 0 0 0 0"]
            if tested and tail:
                lines.append(tail)
            script.write_text("\n".join(lines))
            head = ["s4 frame log 1", "revision "+self.rev, "build fixture", "platform test",
                    "start_memory "+"0"*16, "script "+review_seats.script_id(lines),
                    "start_time 0", "from 0", "frames 60", "system_functions_missing 0",
                    "frame pictures memory threads drawn heard"]
            rows = [f"{n} {n}" + f" {n+int(tested and n>=change):016X}"*4 for n in range(60)]
            dest.write_text("\n".join(head + rows + ["complete", ""]))
        self.repeat.write_bytes(self.trace.read_bytes())

    def result(self):
        return review(self.trace, self.repeat, self.base, self.attack, self.neutral, self.rev, 60, 5, 23)

    def test_held_buttons(self):
        got = self.result()
        self.assertEqual(got["pressed_ticks_by_seat"], [12, 0])
        self.assertEqual(got["changed_draw_ticks"], 12)
        self.assertFalse(got["damage_verified"])
        self.assertFalse(got["gameplay_accepted"])

    def test_reject_uncontrolled_input(self):
        for kwargs in (dict(button="x"), dict(x=10), dict(second="b"), dict(at=2), dict(at=24),
                       dict(tail="12 1 gamepad none 0 0 0 0 0 0"),
                       dict(tail="30 2 pro none 0 1 0 0 0 0")):
            with self.subTest(kwargs=kwargs):
                self.write(**kwargs)
                with self.assertRaises(RuntimeError):
                    self.result()

    def test_timing(self):
        for change in (11, 24):
            self.write(change=change)
            with self.assertRaises(RuntimeError):
                self.result()

    def test_recording_or_repeat_drift(self):
        self.repeat.write_bytes(self.base.read_bytes())
        with self.assertRaisesRegex(RuntimeError, "unrepeatable"):
            self.result()
        self.write()
        self.attack.write_text(self.attack.read_text().replace("gamepad a ", "gamepad b "))
        with self.assertRaisesRegex(RuntimeError, "recording"):
            self.result()
        self.write()
        self.repeat = self.trace
        with self.assertRaisesRegex(RuntimeError, "separate"):
            self.result()


if __name__ == "__main__":
    unittest.main()
