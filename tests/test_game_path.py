"""Synthetic title paths and native command construction. No game or build."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from contextlib import redirect_stderr
import hashlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tests")]
import card_check
import play
from test_base_readiness import PROGRAM, preflight, title


class GamePath(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.temp = Path(tmp.name).resolve()
        self.root = self.temp / "Game parent"
        self.work = self.temp / "private/complete"
        self.wua = self.temp / "one file.WUA"
        self.wua.touch()
        self.pointer = self.temp / "game.TXT"
        known = patch.object(preflight.check_smash4_dump, "KNOWN", hashlib.sha1(PROGRAM).hexdigest())
        known.start()
        self.addCleanup(known.stop)
        self.parser = argparse.ArgumentParser(prog="test")

    def test_archive_and_text_formats(self):
        self.assertEqual(card_check.game_path(self.parser, self.wua), self.wua)
        for charset in ("utf-8", "utf-8-sig", "utf-16"):
            self.pointer.write_text(str(self.wua) + "\nignored", encoding=charset)
            self.assertEqual(card_check.game_path(self.parser, self.pointer), self.wua)
        if self.wua.drive == Path.cwd().drive:
            self.pointer.write_text(os.path.relpath(self.wua), encoding="utf8")
            self.assertEqual(card_check.game_path(self.parser, self.pointer), self.wua)

    def test_bad_pointer_and_wrong_extension(self):
        for first in ("", "   \n" + str(self.wua), str(self.pointer), "unknown.wua"):
            self.pointer.write_text(first, encoding="utf8")
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
                card_check.game_path(self.parser, self.pointer)
            self.assertEqual(error.exception.code, 2)

    def test_reject_partial_inputs_before_build(self):
        title(self.root / "only-update", "update", 304)
        for tool in (play, card_check):
            err = io.StringIO()
            with patch.object(sys, "argv", ["test", str(self.work), str(self.root)]), \
                    patch.object(Path, "cwd", return_value=self.temp), \
                    patch.object(card_check, "build") as build, \
                    patch.object(subprocess, "run") as run, \
                    redirect_stderr(err), self.assertRaises(SystemExit) as error:
                tool.main()
            self.assertEqual(error.exception.code, 2)
            build.assert_not_called()
            run.assert_not_called()
            self.assertIn("0005000010144F00", err.getvalue())
            self.assertNotIn(str(self.root), err.getvalue())

    def test_source_archive_without_preview_controls(self):
        folder = self.work / "build/game"
        folder.mkdir(parents=True)
        (folder / "build.ninja").touch()
        image = self.work / "generated/image.bin"
        image.parent.mkdir()
        image.touch()
        base = ["test", str(self.work), str(self.wua)]
        local = self.temp / "custom inputs.txt"
        with patch.object(card_check, "ROOT", self.temp), patch.object(Path, "cwd", return_value=self.temp), \
                patch.object(card_check, "build", side_effect=InterruptedError) as build:
            for options, message in (([], "no bundled replay"), (["--timed-match"], "GamePad-Pro.txt"),
                                     (["--script", str(local)], "was not found")):
                error = io.StringIO()
                with patch.object(sys, "argv", base + options), redirect_stderr(error), self.assertRaises(SystemExit):
                    card_check.main()
                self.assertIn(message, error.getvalue())
                build.assert_not_called()
            local.write_text("s4 input script 1\n0 1 gamecube none 0 0 0 0 0 0\n")
            options = base + ["--script", str(local)]
            self.assertFalse(card_check.arguments(options[1:])[1].script_is_known)
            with patch.object(sys, "argv", options), self.assertRaises(InterruptedError):
                card_check.main()
            build.assert_called_once()

    def test_both_commands_receive_absolute_game_path(self):
        title(self.root / "base", "base", 16)
        title(self.root / "update", "update", 304)
        self.pointer.write_text(str(self.root), encoding="utf-8-sig")
        script = self.temp / "tools/native-preview/GamePad-Pro.txt"
        for item in (self.work / "build/game/build.ninja", self.work / "generated/image.bin", script):
            item.parent.mkdir(parents=True, exist_ok=True)
            item.touch()
        fake = self.temp / "program"
        fake.write_bytes(b"test")
        for source, expected in ((self.root, self.root), (self.pointer, self.root), (self.wua, self.wua)):
            for tool in (play, card_check):
                with self.subTest(source=source, tool=tool.__name__), \
                        patch.object(sys, "argv", ["test", str(self.work), str(source)]), \
                        patch.object(Path, "cwd", return_value=self.temp), \
                        patch.object(card_check, "ROOT", self.temp), patch("builtins.print"), \
                        patch.object(card_check, "build", return_value=fake), \
                        patch.object(subprocess, "run", side_effect=InterruptedError) as run, \
                        self.assertRaises(InterruptedError):
                    tool.main()
                args = run.call_args.args[0]
                self.assertEqual(args.count("--game"), 1)
                self.assertEqual(args[args.index("--game")+1], str(expected))
                self.assertNotIn("--probe-update-only", args)


if __name__ == "__main__":
    unittest.main()
