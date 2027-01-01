"""The partial picture run must preserve the trace and its provenance."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import probe_match as probe
from probe_controls import STATS
from test_probe_controls import lines


class MatchProbe(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.frames = Path(temp.name) / "frames.txt"
        self.console = Path(temp.name) / "console.txt"
        self.write(lines())
        self.counters()

    def write(self, rows):
        self.frames.write_text("\n".join(rows) + "\n", encoding="ascii")

    def counters(self, swaps=7):
        self.console.write_text("GX2 after 16 frames: " + " ".join(
            f"{k} {swaps if k == 'swaps' else 0}" for k in STATS) + "\n", encoding="ascii")

    def read(self):
        return probe.read_run(self.frames, self.console, 16, 0)

    def test_revisions_are_disclosed(self):
        base = self.read()
        actual = copy.deepcopy(base)
        actual[0]["revision"] = "c" * 40
        result = probe.compare(base, actual)
        self.assertNotEqual(result["baseline"], result["revision"])
        self.assertEqual(16, result["compared"])
        self.assertIs(result["gameplay_accepted"], False)

    def test_state_changes_rejected(self):
        base = self.read()
        for field in range(1, 6):
            other = copy.deepcopy(base)
            other[1][6][field] = "changed"
            with self.assertRaisesRegex(probe.Failed, "frame 6"):
                probe.compare(base, other)
        for i, key in ((2, "draws"), (0, "script"), (0, "platform"), (0, "start_memory"), (0, "build")):
            other = copy.deepcopy(base)
            other[i][key] = "changed"
            with self.assertRaises(probe.Failed):
                probe.compare(base, other)

    def test_rejects_bad_markers_and_counters(self):
        for sequence in (lines()[1:], lines()[:-1], lines(rewind=True)):
            self.write(sequence)
            with self.assertRaises(probe.Failed):
                self.read()
        self.write(lines())
        self.counters(6)
        with self.assertRaises(probe.Failed):
            self.read()

    def test_render_coverage(self):
        rows = {1: {"tv": ("new", 10, 1), "gamepad": ("old", 0, 0)}}
        logs = ["DRAWN 1 of 2 draws, ...", "DRAWN 3 of 5 draws, ...",
                "APPROXIMATE 1 draws with an anisotropic filter or four texels of exchanged channels"]
        result = probe.coverage(logs, rows, [1])
        movie = logs[:-1] + ["APPROXIMATE 1 draws including 1 NV12 movie conversions"]
        self.assertEqual(probe.coverage(movie, rows, [1]), result)
        for n in (0, 2):
            with self.assertRaises(probe.Failed):
                probe.coverage(logs[:-1] + [f"APPROXIMATE 1 draws including {n} NV12 movie conversions"], rows, [1])
        self.assertEqual(result, dict(sample_draws=5, sample_draws_omitted=2,
                                      sample_draws_approximate=1, stale_screens=1,
                                      assumption_occurrences=0, omission_occurrences=0))
        for bad in ([], ["DRAWN 0 of 0 draws, ..."], ["DRAWN 6 of 5 draws, ..."],
                    logs + ["DRAWN invalid"], logs + ["APPROXIMATE malformed"]):
            with self.assertRaises(probe.Failed):
                probe.coverage(bad, rows, [1])
        with self.assertRaises(probe.Failed):
            probe.coverage(logs, rows, [1, 2])

    def test_assumptions_are_cumulative_by_reason(self):
        rows = {1: {"tv": ("new", 10, 1), "gamepad": ("new", 10, 1)}}
        logs = ["DRAWN 1 of 1 draws, ...", "TAKEN AS 1 draws: zero",
                "DRAWN 3 of 3 draws, ...", "TAKEN AS 2 draws: zero", "TAKEN AS 2 draws: strip"]
        counts = probe.coverage(logs, rows, [1])
        self.assertEqual(counts["assumption_occurrences"], 4)
        self.assertEqual(counts["sample_draws_omitted"], 0)
        for line in (logs[-1], "TAKEN AS invalid", "TAKEN AS 4 draws: other"):
            with self.assertRaises(probe.Failed):
                probe.coverage(logs + [line], rows, [1])

    def test_omissions_are_cumulative_and_separate_from_draws(self):
        rows = {1: {"tv": ("new", 10, 1), "gamepad": ("new", 10, 1)}}
        logs = ["DRAWN 1 of 1 draws, ...", "LEFT OUT 2 graphics command 1",
                "DRAWN 1 of 2 draws, ...", "LEFT OUT 4 graphics command 1",
                "LEFT OUT 1 unsupported draw. The first: 3 corners"]
        counts = probe.coverage(logs, rows, [1])
        self.assertEqual(counts["omission_occurrences"], 5)
        self.assertEqual(counts["sample_draws_omitted"], 1)
        for line in ("LEFT OUT", "LEFT OUT invalid", "LEFT OUT 0 reason", "LEFT OUT -1 reason",
                     "LEFT OUT 18446744073709551616 reason", "LEFT OUT 1", "LEFT OUT 1   ",
                     "LEFT OUT 1 reason. The first: ", "LEFT OUT 1 unsupported draw",
                     "LEFT OUT 2 graphics command 1"):
            with self.subTest(line=line), self.assertRaises(probe.Failed):
                probe.coverage(logs + [line], rows, [1])

    def test_skipped_binding_blocks_review_even_if_all_draws_rendered(self):
        out = self.console.parent
        (out / "screens.txt").write_text(probe.card_check.evidence.SCREENS + "\n" + "".join(
            f"{frame} {frame} new 10 1 new 10 1\n" for frame in probe.SAMPLES), encoding="utf8")
        console = out / "pictures-run-console.txt"
        clean = "DRAWN 2 of 2 draws, ...\n"
        omitted = "LEFT OUT 1 unsupported packet size, stage or binding slot: command 50, 1 words, first 0\n"
        with patch.object(probe.card_check, "look_at_samples", return_value=[]), patch("builtins.print"):
            console.write_text(clean, encoding="ascii")
            probe.review(out, {}, "cpu")
            console.write_text(clean + omitted, encoding="ascii")
            with self.assertRaisesRegex(probe.Failed, "incomplete renderer coverage"):
                probe.review(out, {}, "cpu")
        report = json.loads((out / "diagnostic.json").read_text(encoding="utf8"))
        self.assertEqual(report["sample_draws_omitted"], 0)
        self.assertEqual(report["omission_occurrences"], 1)
        self.assertNotIn("unsupported packet", str(report))

    def test_sample_timeline(self):
        self.assertEqual(sorted(set(probe.SAMPLES)), list(probe.SAMPLES))
        self.assertEqual((probe.START, probe.END - 1), (probe.SAMPLES[0], probe.SAMPLES[-1]))
        self.assertIn(3649, probe.SAMPLES)
        self.assertIn(3700, probe.SAMPLES)
        self.assertIn("3650 1 gamepad plus", probe.card_check.timed_inputs())


if __name__ == "__main__":
    unittest.main()
