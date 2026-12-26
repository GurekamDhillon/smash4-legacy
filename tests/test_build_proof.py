"""False completion and folder ownership checks, using only temporary files.

All cleanup calls under test have mocked deletion primitives.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import build_game as build


class Proof(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.game = self.root / "synthetic.wua"
        self.game.write_bytes(b"fixture")

    def call(self, *options):
        with patch.object(sys, "argv", ["test", "--folder", str(self.root),
                                       "--game", str(self.game), "--other-file", *options]), \
                patch.object(build.shutil, "which", return_value="tool"):
            return build.main()

    def test_unexpected_failure_does_not_certify_build(self):
        with patch.object(build, "run", side_effect=OSError("test interruption")):
            with self.assertRaises((OSError, build.Failed)):
                self.call()
        report = (self.root / "evidence/report.txt").read_text(encoding="utf-8")
        self.assertIn("Result: NOT DONE", report)

    def test_unowned_folder_is_untouched(self):
        (self.root / "build").mkdir()
        with patch.object(build.shutil, "rmtree") as remove, patch.object(Path, "unlink") as unlink:
            with self.assertRaises(build.Failed):
                self.call("--clean")
            remove.assert_not_called()
            unlink.assert_not_called()

    def test_clean_recognizes_a_new_workspace(self):
        with patch.object(build, "run", side_effect=build.Failed("synthetic stop")):
            with self.assertRaises(build.Failed):
                self.call()
        (self.root / "build").mkdir(exist_ok=True)
        with patch.object(build.shutil, "rmtree") as remove, patch.object(Path, "unlink", autospec=True) as unlink:
            self.assertEqual(0, self.call("--clean"))
            remove.assert_called_once_with(self.root / "build")
            unlink.assert_called_once_with(self.root / ".s4-build-owner")

    def test_equal_truncated_logs_with_footer(self):
        log = self.root / "trace"
        first = ("s4 frame log 1\nrevision abc\nbuild clang\nplatform synthetic\n"
                 "start_memory 0000000000000000\nscript 0000000000000000\nstart_time 0\n"
                 "from 8\nframes 10\nsystem_functions_missing 0\nframe pictures memory threads drawn heard\n")
        hashes = " 0000000000000000" * 4
        for rows in ("", f"8 1{hashes}\n", f"8 1{hashes}\n8 2{hashes}\n"):
            log.write_text(first + rows + "complete\n", encoding="ascii")
            self.assertIsNotNone(build.compare(log, log))
        log.write_text(first + f"8 1{hashes}\n9 2{hashes}\ncomplete\n", encoding="ascii")
        self.assertIsNone(build.compare(log, log))
        self.assertIsNotNone(build.compare(log, log, (8, 11)))


if __name__ == "__main__":
    unittest.main()
