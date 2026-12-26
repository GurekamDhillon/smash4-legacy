"""Synthetic diagnostic checks. No local game, executable or controller required."""
import argparse
import contextlib
import copy
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import probe_controls as probe


def lines(tap=False, rewind=False):
    rows = ["diagnostic incomplete base title", "s4 frame log 1", "revision " + "a" * 40,
            "build test", "platform synthetic", "start_memory " + "A" * 16,
            "script " + ("B" if tap else "C") * 16, "start_time 0", "from 0", "frames 16",
            "system_functions_missing 0", " ".join(probe.FIELDS)]
    for i in range(16):
        draw = "F" if tap and i == 8 else "0"
        rows.append(f"{i} {i // 2} " + " ".join(v * 16 for v in ("1", "2", draw, "0")))
    if rewind:
        rows.append("restores 2 different 0")
    return rows + ["complete"]


class Probe(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.trace = self.root / "trace"
        self.root.joinpath("game").mkdir()
        self.folder = self.root / "controls-synthetic"
        self.folder.mkdir()
        self.args = argparse.Namespace(game=self.root / "game", probe_base_files=None,
                                       build=self.root, frames=16, tap=7, every=8, pad="gamepad", timeout=3, quick=False)

    def parse(self, rows, restores=0):
        self.trace.write_text("\n".join(rows) + "\n", "ascii")
        return (*probe.trace(self.trace, 16, restores), {})

    def test_headers_rows_and_rewind(self):
        good = self.parse(lines())
        self.assertEqual(self.parse(lines(rewind=True), 2), good)
        for row, text in ((0, "s4 frame log 1"), (2, "revision unknown"), (9, "frames 15"),
                          (12, "bad"), (14, lines()[13]), (-1, "truncated")):
            bad = lines()
            bad[row] = text
            with self.assertRaises(probe.Failed):
                self.parse(bad)
        with self.assertRaises(probe.Failed):
            self.parse(lines(), 2)
        with self.assertRaises(probe.Failed):
            self.parse(lines()[:-2] + ["complete"])

    def test_pre_tap_identity_and_repeats(self):
        idle, tap = self.parse(lines()), self.parse(lines(True))
        result = probe.compare(idle, idle, idle, tap, 7)
        self.assertEqual(result["changed"]["drawn"], {"frames": 1, "first": 8})
        for trial in ((idle, tap, idle, tap), (idle, idle, tap, tap), (idle, idle, idle, idle)):
            with self.assertRaises(probe.Failed):
                probe.compare(*trial, 7)
        with self.assertRaises(probe.Failed):
            probe.compare(idle, idle, idle, tap, 9)
        tap[0]["revision"] = "d" * 40
        with self.assertRaises(probe.Failed):
            probe.compare(idle, idle, idle, tap, 7)

    def test_only_memory_changed(self):
        idle = self.parse(lines())
        tap = copy.deepcopy(idle)
        tap[0]["script"] = "D" * 16
        tap[1][8][2] = "A" * 16
        self.assertFalse(probe.compare(idle, idle, idle, tap, 7)["command_or_audio_change"])

    def test_inconsistent_or_incomplete_counters(self):
        for bad in ("", "swaps 1", " ".join(f"{key} {int(key == 'varied')}" for key in probe.STATS)):
            self.trace.write_text("GX2 after 16 frames: " + bad, "ascii")
            with self.assertRaises(probe.Failed):
                probe.graphics(self.trace, 16)

    def test_paths_are_private_and_never_replace_sources(self):
        private = self.root / "private"
        private.mkdir()
        with patch.object(probe, "PRIVATE", private):
            with self.assertRaisesRegex(probe.Failed, "inside"):
                probe.paths(self.args)
            self.args.build = private / "full"
            for filename in ("build/game/headless" + (".exe" if probe.os.name == "nt" else ""), "generated/image.bin"):
                out = self.args.build / filename
                out.parent.mkdir(parents=True)
                out.write_bytes(b"x")
            self.args.game = self.root
            with self.assertRaisesRegex(probe.Failed, "separate"):
                probe.paths(self.args)
            self.args.game = self.root / "game"
            with patch.object(subprocess, "run", return_value=subprocess.CompletedProcess([], 1)):
                with self.assertRaisesRegex(probe.Failed, "ignored"):
                    probe.paths(self.args)
            with self.assertRaises(probe.Failed):
                probe.plain(private / ".." / "game", True)

    def simulate(self, quick=False):
        self.args.quick = quick
        def launch(argv, *, cwd, stdin, stdout, **other):
            self.assertEqual(stdin, subprocess.DEVNULL)
            self.assertIn("--probe-update-only", argv)
            self.assertNotIn("--saves", argv)
            tap = argv[argv.index("--script") + 1] == "tap.txt"
            self.assertEqual("plus" in (cwd / ("tap.txt" if tap else "idle.txt")).read_text(), tap)
            name = argv[argv.index("--log") + 1]
            text = lines(tap, "--check-restore" in argv)
            if quick:
                self.assertNotIn("--check-restore", argv)
                start = int(argv[argv.index("--from") + 1])
                self.assertEqual(start, self.args.tap - 1)
                text[8] = f"from {start}"
                del text[12:12 + start]
            else:
                self.assertNotIn("--from", argv)
            (cwd / name).write_text("\n".join(text), "ascii")
            stats = " ".join(f"{key} 0" for key in probe.STATS)
            stdout.write(("private payload\nGX2 after 16 frames: " + stats + "\n").encode())
            return subprocess.CompletedProcess(argv, 0)
        output = io.StringIO()
        paths = (self.root / "exe", self.root / "image", self.args.game, [], self.folder)
        with patch.object(probe, "paths", return_value=paths), patch.object(subprocess, "run", side_effect=launch) as run:
            with contextlib.redirect_stdout(output), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(probe.run(self.args), 0)
            self.assertEqual(run.call_count, 2 if quick else 4)
        result = json.loads(output.getvalue())
        self.assertFalse(result["gameplay_accepted"] or result["replay_accepted"])
        self.assertNotIn("private payload", output.getvalue())
        self.assertNotIn(str(self.root), output.getvalue())
        return result

    def test_four_serial_children_and_redaction(self):
        result = self.simulate()
        self.assertTrue(result["idle_pair_equal"] and result["rewind_equal"])
        self.assertEqual((result["rows_per_run"], result["seven_frame_restores"]), (16, 2))

    def test_quick_has_one_baseline_and_preserves_absolute_indices(self):
        result = self.simulate(quick=True)
        self.assertEqual((result["rows_per_run"], result["first_hashed_frame"]), (10, 6))
        self.assertEqual(result["changed"]["drawn"], {"first": 8, "frames": 1})
        self.assertIsNone(result["idle_pair_equal"])
        self.assertIsNone(result["rewind_equal"])
        self.assertEqual(result["seven_frame_restores"], 0)
        self.assertEqual(set(result["process_seconds"]), {"idle-1", "tapped"})

    def test_quick_rejects_truncated_or_different_baseline(self):
        self.simulate(quick=True)
        log = self.folder / "tapped.trace"
        with self.assertRaises(probe.Failed):
            probe.trace(log, 16, 0)
        text = log.read_text("ascii").splitlines()
        text[12] = text[12].replace("1" * 16, "A" * 16)
        log.write_text("\n".join(text), "ascii")
        with patch.object(probe, "PRIVATE", self.root), self.assertRaisesRegex(probe.Failed, "before"):
            probe.review(self.folder)

    def test_archive_review_recomputes_legacy_runs_and_never_starts_processes(self):
        result = self.simulate()
        for key in ("mode", "first_hashed_frame", "rows_per_run", "process_seconds"):
            del result[key]
        (self.folder / "result.json").write_text(json.dumps(result), "ascii")
        before = {p: p.read_bytes() for p in self.folder.iterdir()}
        with patch.object(probe, "PRIVATE", self.root), patch.object(subprocess, "run") as run:
            reviewed = probe.review(self.folder)
            run.assert_not_called()
            self.assertTrue(reviewed["historical_only"])
            self.assertFalse(reviewed["current_build_checked"])
            self.assertEqual(reviewed["changed"], result["changed"])
            self.assertEqual(before, {p: p.read_bytes() for p in self.folder.iterdir()})
            (self.folder / "idle-2.trace").write_text("truncated", "ascii")
            with self.assertRaises(probe.Failed):
                probe.review(self.folder)

    def test_archive_review_refuses_invalid_paths_or_claims(self):
        result = self.simulate(quick=True)
        with self.assertRaises(probe.Failed):
            probe.review(self.folder)
        with patch.object(probe, "PRIVATE", self.root):
            self.assertEqual(probe.review(self.folder)["mode"], "quick")
            result["gameplay_accepted"] = True
            (self.folder / "result.json").write_text(json.dumps(result), "ascii")
            with self.assertRaisesRegex(probe.Failed, "disagree"):
                probe.review(self.folder)


if __name__ == "__main__":
    unittest.main()
