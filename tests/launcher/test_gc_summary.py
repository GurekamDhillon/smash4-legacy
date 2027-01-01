"""Local GameCube totals with synthetic logs, no USB or window."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

from launcher import client, gc_summary

REPORT = (b"GC seat 1 port 4 fresh 34 low 3F high 3F reconnected 1\r\n"
          b"GC seat 2 port 1 fresh 39 low 3C high 1F reconnected 0\r\n"
          b"GC simultaneous button samples 8\r\n")


class ControllerSummary(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.log = self.root / "private.txt"
        self.game = self.root / "sample.wua"
        self.pads = self.root / "ports.txt"
        for f in (self.game, self.pads, self.root / "generated/image.bin",
                  self.root / "build/game" / ("play" + client.EXT)):
            f.parent.mkdir(parents=True, exist_ok=True)
            f.touch()
        self.enterContext(patch("subprocess.Popen", side_effect=AssertionError("unexpected process")))

    def test_parse_only_totals(self):
        self.log.write_bytes(b"x" * 32000 + b"\nprivate data\n" + REPORT + b"other data\n")
        self.assertEqual(gc_summary.summary(self.log),
                         "P1 port 4, 34 fresh samples, full travel observed, reconnect observed. "
                         "P2 port 1, 39 fresh samples, missing LX-, LY-, R+, reconnect unconfirmed. "
                         "Simultaneous button samples 8.")

    def test_reject_inconsistent_or_partial_totals(self):
        for wrong in (REPORT + REPORT, REPORT[10:], REPORT[:-4], REPORT[:-2], REPORT[:-1], b"",
                      REPORT.replace(b"port 4", b"port 1"), REPORT.replace(b"seat 2", b"seat 1"),
                      REPORT.replace(b"low 3F", b"low 40"), REPORT.replace(b"fresh 34", b"fresh 8"),
                      REPORT.replace(b"samples 8", b"samples 35"),
                      REPORT.replace(b"fresh 39", b"fresh 18446744073709551616"),
                      REPORT.replace(b"seat 2", b"seat 2\nunexpected data")):
            self.log.write_bytes(wrong)
            with self.assertRaises(ValueError):
                gc_summary.summary(self.log)

    def test_local_only_no_persistence(self):
        def run(command, **options):
            if "--gc-check" in command:
                self.assertEqual(command[-4:], ["--gc-pads", str(self.pads), "--gc-check", "yes"])
                options["stdout"].write(REPORT)
            return client.subprocess.CompletedProcess(command, 0)
        with patch.object(client.subprocess, "run", side_effect=run) as player:
            for mode in ("vanilla", "legacy"):
                profile = client.Profile(mode, self.root / "profiles")
                with self.assertRaises(client.Unavailable):
                    profile.play_local(self.game, self.root, gc_check=True)
                with self.assertRaises(client.Unavailable):
                    profile.play_local(self.game, self.root, gc_pads=self.pads, gc_check=1)
                report = profile.play_local(self.game, self.root, gc_pads=self.pads, gc_check=True)
                self.assertIn("Simultaneous button samples 8.", report)
                report = profile.play_local(self.game, self.root, gc_pads=self.pads)
                self.assertNotIn("Simultaneous", report)
                self.assertNotIn("--gc-check", player.call_args.args[0])
            self.assertEqual(player.call_count, 4)

    def test_missing_totals(self):
        fake = client.subprocess.CompletedProcess([], 0)
        with patch.object(client.subprocess, "run", return_value=fake), self.assertRaisesRegex(
                client.Unavailable, "observations unavailable"):
            client.Profile("legacy", self.root / "profiles").play_local(
                self.game, self.root, gc_pads=self.pads, gc_check=True)

    def test_cli_scope(self):
        pads = ["--gc-pads", str(self.pads)]
        play = ["--play-local", str(self.game)]
        with patch.object(client.Profile, "play_local") as run, redirect_stdout(io.StringIO()):
            for args in (pads, play, [*play, *pads, "--gc-check"]):
                with patch.object(sys, "argv", ["launcher", *args, "--gc-check"]), \
                        redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as stopped:
                    client.main()
                self.assertEqual(stopped.exception.code, 2)
            run.assert_not_called()
            with patch.object(sys, "argv", ["launcher", *play, *pads, "--gc-check"]):
                client.main()
            self.assertIs(run.call_args.kwargs["gc_check"], True)
            self.assertEqual(run.call_args.kwargs["gc_pads"], self.pads)


if __name__ == "__main__":
    unittest.main()
