"""Small synthetic timing boxes only. No music or video data."""
# SPDX-License-Identifier: GPL-3.0-or-later
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import opening_timeline as movie


def words(*values):
    return struct.pack(f">{len(values)}I", *values)


def box(name, *data):
    body = b"".join(data)
    return words(len(body)+8) + name.encode("ascii") + body


def track(video, *, start=1, length=1000, samples=30):
    n = 30 if video else 50
    sizes = words(0, 0, samples if video else n, *([21]*n))
    tables = [box("stts", words(0, 1, n, 1)), box("stsz", sizes)]
    if video:
        tables += [box("ctts", words(0, 4, 1, 1, 1, 2, 1, 0, 27, 1)),
                   box("stss", words(0, 2, 1, 16))]
    media = box("mdia", box("mdhd", words(0, 0, 0, n, n)),
                box("hdlr", words(0, 0), b"vide" if video else b"soun"),
                box("minf", box("stbl", *tables)))
    return box("trak", box("edts", box("elst", words(0, 1, length, start if video else 0, 65536))), media)


class Opening(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "test.mp4"

    def load(self, **options):
        self.path.write_bytes(box("mdat", bytes(32)) +
                              box("moov", box("mvhd", words(0, 0, 0, 1000, 1000)),
                                  track(False), track(True, **options)))
        return movie.inspect(self.path)

    def test_play_and_skip(self):
        result = movie.exercise(self.load(), 15)
        self.assertEqual(result["decode_order_reversals"], 1)
        self.assertEqual(result["reordered_indices"], 2)
        self.assertEqual(result["max_sync_samples"], 15)
        self.assertEqual(result["max_sync_bytes"], 315)
        for mode, tick, pictures, audio in (("play", 60, 30, 50), ("skip", 15, 8, 13)):
            row = result[mode]
            self.assertEqual((row["menu_tick"], row["video_samples"], row["audio_packets"]),
                             (tick, pictures, audio))
            self.assertEqual((row["confirm_edges"], row["replay_ticks"]), (1, 35))
        self.assertFalse(result["gameplay_accepted"])

    def test_negative_controls(self):
        for args in (dict(samples=29), dict(start=0), dict(length=999)):
            with self.subTest(args=args), self.assertRaises(ValueError):
                self.load(**args)
        self.path.write_bytes(words(256)+b"moov")
        with self.assertRaises(ValueError):
            movie.inspect(self.path)

    def test_held_skip_is_not_a_second_confirmation(self):
        source = self.load()
        step = movie.step
        def leak(s, pressed, *args):
            if s.menu and pressed:
                s = movie.State(s.tick, s.video, s.audio, True, False, s.confirms)
            return step(s, pressed, *args)
        with patch.object(movie, "step", leak), self.assertRaisesRegex(ValueError, "skip leaked"):
            movie.exercise(source, 15)

    def test_transition_boundary(self):
        source = self.load()
        for tick in (0, 7, 52, 60):
            with self.assertRaises(ValueError):
                movie.exercise(source, tick)
        for tick in (8, 51):
            self.assertEqual(movie.exercise(source, tick)["skip"]["menu_tick"], tick)


if __name__ == "__main__":
    unittest.main()
