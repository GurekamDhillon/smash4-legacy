"""Offline contract tests. No movie, decoder, or external tools required."""
# SPDX-License-Identifier: GPL-3.0-or-later
import io
import json
import struct
import sys
import unittest
from contextlib import redirect_stdout
from types import SimpleNamespace
from unittest.mock import patch

if __package__:
    from . import video_group as group
else:
    import video_group as group


# A repeated frame is legal. Its timestamp still matters.
REFERENCE = (b"#tb 0: 1/1000\n"
             b"0, 10, 10, 10, 6, 0x000000aa\n"
             b"0, 20, 20, 10, 6, 0x000000aa\n"
             b"0, 30, 30, 10, 6, 0x000000bb\n")
RECEIPT = b"PASS 3 frames twice, cancel after 2 and restart, invalid order rejected\r\n"


class GroupCheck(unittest.TestCase):
    def simulate(self, receipt=RECEIPT, units=(b"a", b"b", b"c")):
        stream = dict(width=2, height=2, codec_name="h264", time_base="1/1000")
        packets = [dict(pts=p, flags="K" if p == 10 else "") for p in (10, 30, 20)]
        info = json.dumps(dict(streams=[stream], packets=packets)).encode()
        with patch.object(group, "generated", return_value=b"source"), \
                patch.object(group, "ffmpeg", return_value=REFERENCE), \
                patch.object(group, "access_units", return_value=(u for u in units)), \
                patch.object(group, "run", side_effect=[info, receipt]) as run, \
                redirect_stdout(io.StringIO()):
            group.check("decoder")
            return run.call_args.args[1]

    def test_display_checksums_and_decode_indices(self):
        wire = self.simulate()
        self.assertEqual(struct.unpack_from("<IIII", wire), (2, 2, 3, 2))
        self.assertEqual([struct.unpack_from("<IIIc", wire, pos) for pos in (16, 29, 42)],
                         [(0, 0xaa, 1, b"a"), (2, 0xaa, 1, b"b"), (1, 0xbb, 1, b"c")])

    def test_receipt_must_match_count_and_stop(self):
        for receipt in (b"", b"PASS unavailable decoder", b"SKIP unavailable decoder",
                        RECEIPT.replace(b"3 frames", b"4 frames"),
                        RECEIPT.replace(b"after 2", b"after 1"), RECEIPT * 2):
            with self.subTest(receipt=receipt), self.assertRaisesRegex(ValueError, "receipt"):
                self.simulate(receipt)

    def test_reject_incomplete_or_extra_remux(self):
        for units in ((b"a", b"b"), (b"a", b"", b"c"), (b"a", b"b", b"c", b"d")):
            with self.subTest(units=units), self.assertRaisesRegex(ValueError, "access unit|extra packets"):
                self.simulate(units=units)

    def test_reference_requires_exact_timing_and_layout(self):
        for original, bad in [(b"1/1000", b"1/30"), (b"20, 20", b"20, 10"),
                              (b"30, 30", b"30, 31"), (b", 6,", b", 4,"),
                              (b"0x000000aa", b"0xAA"), (b"0, 10", b"1, 10")]:
            with self.subTest(original=original), self.assertRaisesRegex(ValueError, "reference"):
                group.reference_crcs(REFERENCE.replace(original, bad), [10, 30, 20], 2, 2, "1/1000")

    def test_no_full_claim_without_movie(self):
        with self.assertRaisesRegex(ValueError, "requires --movie"):
            group.check("decoder", full=True)

    def test_exact_packet_layout_even_when_totals_match(self):
        def compare(times, sizes, keys):
            group.compare_packets([{"size": n} for n in sizes], keys, times, "1/500",
                                  1000, (0, 4, 2, 6, 8, 10), (2, 3, 4, 3, 3, 3), (0, 3, 5, 6))

        times, sizes, keys = [0, 2, 1, 3, 4, 5], [2, 3, 4, 3, 3, 3], [0, 3, 5, 6]
        compare(times, sizes, keys)
        with self.assertRaisesRegex(ValueError, "packet order"):
            compare([0, 1, 2, 3, 5, 4], sizes, keys)
        with self.assertRaisesRegex(ValueError, "sample sizes"):
            compare(times, [4, 3, 2, 3, 3, 3], keys)
        with self.assertRaisesRegex(ValueError, "sync boundaries"):
            compare(times, sizes, [0, 3, 4, 6])

    def test_opening_uses_decode_order_and_skip_position(self):
        def inspect(movie, *, check_video):
            self.assertEqual(movie, "opening")
            check_video(1000, (0, 4, 2, 6), (7, 3, 4, 8), (0, 3, 4))
            return ((4, 2, 1000),)

        def exercise(info, tick):
            self.assertEqual((info[0], tick), ((4, 2, 1000), 370))
            return dict(skip={"video_samples": 2}, play={"video_samples": 4},
                        reordered_indices=2, max_sync_samples=3, max_sync_bytes=14,
                        decode_order_reversals=1)

        def skip(times):
            packets = [{"size": size} for size in (7, 3, 4, 8)]
            return group.opening_skip("opening", packets, [0, 3, 4], times, 2, "1/500")

        timeline = SimpleNamespace(inspect=inspect, exercise=exercise)
        with patch.dict(sys.modules, {"opening_timeline": timeline}), patch.object(sys, "path", sys.path.copy()):
            self.assertEqual(skip([0, 2, 1, 3]), 2)
            with self.assertRaisesRegex(ValueError, "packet order"):
                skip([0, 1, 3, 2])


if __name__ == "__main__":
    unittest.main()
