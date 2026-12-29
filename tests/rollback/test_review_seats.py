"""Synthetic text logs only. Picture reads are mocked. No title or device access."""
# SPDX-License-Identifier: GPL-3.0-or-later
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import review_seats as seats
import capture_seats as capture


class TestSeats(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.record = seats.verify.preview_records(seats.ROOT/"tools/native-preview/GamePad-Pro.txt")
        self.assertIsNotNone(self.record)
        start = "s4 frame log 1\nrevision " + "a"*40 + "\nbuild test\nplatform fixture\nstart_memory 0123456789ABCDEF\n"
        self.header = start + "script {}\nstart_time 0\nfrom {}\nframes {}\nsystem_functions_missing 0\n"
        self.header += " ".join(seats.verify.FIELDS)+"\n"
        self.rows = [f"{i} {max(0,i-259)} " + " ".join([f"{i:016X}"]*4)+"\n" for i in range(3126)]
        for source in ("repeat1/title.txt", "replay/straight-0.txt", "replay/straight-1.txt"):
            start = 0 if source.startswith("repeat") else 3000
            self.write(source, self.header.format("8CF893C2E94F663D", start, 3126)
                       + "".join(self.rows[start:]) + "complete\n")
        for i, (name, token) in enumerate((("neutral", "7ADB2C48513B1CB5"),
                                           ("p1", "E32ED9FB93CB10A1"), ("p2", "567369B160DD6A8E"))):
            folder = Path("stick-"+name)
            self.write(folder/"input.txt", "\n".join(seats.inputs(self.record, name))+"\n")
            rows = self.rows[2998:3007]
            if i:
                fields = rows[-1].split()
                fields[4] = f"{i:016X}"
                rows[-1] = " ".join(fields)+"\n"
            self.write(folder/"trace.txt", self.header.format(token, 2998, 3007)
                       + "".join(rows)+"restores 1 different 0\ncomplete\n")
            self.write(folder/"review.json", json.dumps(dict(frame=3006, restores=1, differences=0,
                                                             seat=name, accepted=False)))
            self.write(folder/"screens.txt", seats.run_evidence.SCREENS+"\n"
                       + "".join(f"{n} 1 new 100 1 new 200 1\n" for n in range(3004, 3007)))
        pictures = patch.object(seats, "picture", side_effect=lambda p: dict(size=[1, 1], rgb_digest=str(p)))
        self.pictures = pictures.start()
        self.addCleanup(pictures.stop)

    def write(self, source, text):
        target = self.home/source
        target.parent.mkdir(exist_ok=True)
        target.write_text(text, encoding="ascii")

    def test_resume_only_launches_missing_seats(self):
        self.write("dummy.exe", "dummy binary")
        self.write("image.bin", "test")
        args = (self.home, self.home/"dummy.exe", self.home/"image.bin", self.home, 45)
        for name in seats.SEATS:
            (self.home/("stick-"+name)).rename(self.home/name)
        calls = []

        def fake(cmd, folder, timeout):
            self.assertEqual(timeout, 45)
            self.assertEqual(cmd[cmd.index("--check-restore")+1], "3007")
            name = folder.name.removeprefix("stick-")
            calls.append(name)
            if calls == ["neutral", "p1"]:
                raise OSError("interrupted")
            for f in ("trace.txt", "screens.txt"):
                (folder/f).write_bytes((self.home/name/f).read_bytes())

        with patch.object(capture, "launch", side_effect=fake):
            with self.assertRaisesRegex(OSError, "interrupted"):
                capture.run(*args)
            self.assertFalse((self.home/"stick-p1").exists())
            self.assertFalse(capture.run(*args)["accepted"])
            self.assertFalse(capture.run(*args)["accepted"])
            self.write("dummy.exe", "different")
            with self.assertRaisesRegex(ValueError, "different inputs"):
                capture.run(*args)
        self.assertEqual(calls, ["neutral", "p1", "p1", "p2"])

    def test_capture_rejects_stale_baseline_before_boot(self):
        self.write("repeat1/title.txt", "incomplete")
        with patch.object(capture, "launch") as start:
            with self.assertRaises(seats.verify.Failed):
                capture.run(self.home, Path(__file__), Path(__file__), self.home, 45)
            start.assert_not_called()

    def test_review_never_confirms_control(self):
        result = seats.review(self.home, self.record)
        self.assertIs(result["accepted"], False)
        self.assertIs(result["player_identity_verified"], False)
        self.assertEqual(result["observations"]["p2"]["changed"]["drawn"], [3006])
        self.assertEqual(result["observations"]["neutral"]["changed"]["drawn"], [])
        self.assertEqual(result["observations"]["p1"]["left_x"], (100, 0))
        self.assertEqual(result["observations"]["p2"]["left_x"], (0, -100))

    def test_missing_seat_is_only_a_diagnostic(self):
        (self.home/"stick-p2/input.txt").unlink()
        with self.assertRaises(OSError):
            seats.review(self.home, self.record)
        single = seats.review(self.home, self.record, "p1")
        self.assertEqual(single["scope"], "single-seat diagnostic")
        self.assertFalse(single["accepted"])

    def test_altered_scripts_hashes_or_cadence(self):
        for source, old, new in (
            ("input.txt", "3000 1 gamepad none 100", "3000 1 gamepad none 99"),
            ("input.txt", "3000 2 pro none 0", "3000 2 pro none -100"),
            ("input.txt", "2926 2", "2927 2"),
            ("trace.txt", "script E32ED9FB93CB10A1", "script 567369B160DD6A8E"),
            ("trace.txt", "build test", "build stale"),
            ("trace.txt", "3004 2745", "3005 2745"),
            ("trace.txt", "3004 2745", "3004 2744"),
            ("trace.txt", "2999 2740 0", "2999 2740 1"),
            ("trace.txt", "3006 2747 0", "3006 2747 Z"),
            ("trace.txt", "restores 1 different 0", "restores 1 different 1"),
            ("trace.txt", "complete", "complete\nextra"),
            ("review.json", '"accepted": false', '"accepted": true'),
            ("screens.txt", "3005 1 new", "3005 1 old"),
            ("screens.txt", "3006 1 new", "3006 0 new")):
            with self.subTest(source=source, change=new):
                path = self.home/"stick-p1"/source
                before = path.read_text()
                self.assertIn(old, before)
                self.write(path, before.replace(old, new))
                with self.assertRaises(ValueError):
                    seats.review(self.home, self.record)
                self.write(path, before)

    def test_same_visible_picture_or_same_endpoint_does_not_suffice(self):
        self.pictures.side_effect = lambda p: dict(size=[1, 1], rgb_digest="same", sha256=str(p))
        with self.assertRaisesRegex(ValueError, "visible picture"):
            seats.review(self.home, self.record)
        path = self.home/"stick-p2/trace.txt"
        rows = path.read_text().splitlines()
        rows[-3] = (self.home/"stick-p1/trace.txt").read_text().splitlines()[-3]
        self.write(path, "\n".join(rows)+"\n")
        with self.assertRaisesRegex(ValueError, "duplicate draw"):
            seats.review(self.home, self.record)

    def test_old_or_divergent_baseline(self):
        path = self.home/"replay/straight-1.txt"
        self.write(path, path.read_text().replace("3001 2742 0", "3001 2742 1"))
        with self.assertRaises(seats.verify.Failed):
            seats.review(self.home, self.record)


if __name__ == "__main__":
    unittest.main()
