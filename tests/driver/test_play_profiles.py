"""Window diagnostic profiles with synthetic paths and no real builds or windows."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import chdir, redirect_stderr, redirect_stdout
import hashlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
with patch.object(sys, "path", [str(ROOT / "tools"), str(ROOT / "tests"), *sys.path]):
    import play
    from test_base_readiness import PROGRAM, preflight, title


class WindowProfiles(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.enterContext(chdir(self.root))
        self.private = self.root / "private"
        self.work = self.private / "full"
        self.game = self.root / "one game.wua"
        self.pack = Path("private/test pack.bin")
        for file in (self.work / "build/game/build.ninja", self.work / "generated/image.bin", self.game):
            file.parent.mkdir(parents=True, exist_ok=True)
            file.touch()
        self.pack.write_bytes(b"S4OUTF1\nsynthetic")
        self.enterContext(patch.object(subprocess, "Popen", side_effect=AssertionError("unexpected launch")))
        self.player = self.enterContext(patch.object(subprocess, "run"))
        self.player.return_value.returncode = 0
        self.build = self.enterContext(patch.object(play.card_check, "build", return_value=self.work / "play"))
        self.fast = self.enterContext(patch.object(play.card_check, "optimized",
                                                   return_value=self.private / "fast/build/game"))

    def invoke(self, *args, game=None):
        argv = ["play.py", str(self.work), str(game or self.game), *map(str, args)]
        with patch.object(sys, "argv", argv), redirect_stdout(io.StringIO()) as console:
            self.assertEqual(play.main(), 0)
        if "legacy" in args:
            self.assertIn("stock gameplay and menus", console.getvalue())
        command = self.player.call_args.args[0]
        self.assertEqual(command.count("--profile"), 1)
        self.assertEqual(command.count("--saves"), 1)
        return command, self.player.call_args.kwargs

    def reject(self, reason, *args, game=None):
        error = io.StringIO()
        with redirect_stderr(error), self.assertRaises(SystemExit) as caught:
            self.invoke(*args, game=game)
        self.assertEqual(caught.exception.code, 2)
        self.assertIn(reason, error.getvalue())
        self.fast.assert_not_called()
        self.build.assert_not_called()
        self.player.assert_not_called()

    def test_default_vanilla_and_separate_legacy(self):
        for profile, flags, logfile in (("vanilla", [], "play-log.txt"),
                                        ("legacy", ["--profile", "legacy"], "legacy-play-log.txt"),
                                        ("vanilla", ["--profile", "vanilla"], "play-log.txt")):
            with self.subTest(profile=profile, flags=flags):
                command, launch = self.invoke(*flags)
                saves = self.private / (profile + "-saves")
                self.assertEqual(command[command.index("--profile")+1], profile)
                self.assertEqual(command[command.index("--saves")+1], str(saves))
                self.assertEqual(launch["stdout"].name, str(self.private / logfile))
                self.assertIs(launch["stdout"], launch["stderr"])
                self.assertNotIn("--legacy-outfits", command)
                self.assertTrue(saves.is_dir())
                if not flags:
                    (saves / "keep").write_bytes(b"old save")
                    (self.private / logfile).write_bytes(b"old report")
                if profile == "legacy":
                    self.assertEqual((self.private / "play-log.txt").read_bytes(), b"old report")
        self.assertEqual((self.private / "vanilla-saves/keep").read_bytes(), b"old save")
        self.assertFalse((self.private / "launcher").exists())

    def test_fast_cache_isolation_and_cold_run(self):
        with patch.dict(os.environ, {"S4_PIPELINES": "other-profile.bin"}):
            for profile, cache in (("vanilla", "pipelines.bin"), ("legacy", "legacy-pipelines.bin")):
                _, launch = self.invoke("--profile", profile, "--fast")
                self.assertEqual(launch["env"]["S4_PIPELINES"], str(self.private / "fast" / cache))
                _, cold = self.invoke("--profile", profile, "--fast", "--cold-pipelines")
                self.assertNotIn("S4_PIPELINES", cold["env"])
            self.assertEqual(os.environ["S4_PIPELINES"], "other-profile.bin")

    def test_legacy_pack_with_archive_and_extracted_layout(self):
        args = ("--profile", "legacy", "--legacy-outfits", self.pack)
        command, _ = self.invoke(*args)
        self.assertEqual(command[command.index("--legacy-outfits")+1], str(self.pack.resolve()))
        self.pack.write_bytes(b"S4OUTF2\nsynthetic")
        extracted = self.root / "extracted titles"
        title(extracted / "original", "base", 16)
        title(extracted / "patch", "update", 304)
        with patch.object(preflight.check_smash4_dump, "KNOWN", hashlib.sha1(PROGRAM).hexdigest()):
            command, _ = self.invoke(*args, game=extracted)
        self.assertEqual(command[command.index("--game")+1], str(extracted))
        self.assertEqual(command[command.index("--legacy-outfits")+1], str(self.pack.resolve()))

    def test_invalid_profile_or_overlay_rejected_before_build(self):
        self.reject("invalid choice", "--profile", "other")
        self.reject("choose one profile", "--profile", "legacy", "--profile", "vanilla")
        for flags in ([], ["--profile", "vanilla"], ["--profile", "legacy", "--fixture"]):
            self.reject("requires --profile legacy", "--legacy-outfits", self.pack, *flags)
        args = ("--fast", "--profile", "legacy", "--legacy-outfits")
        self.reject("missing Legacy", *args, "missing.bin")
        self.pack.write_bytes(b"not a pack")
        self.reject("unrecognized Legacy", *args, self.pack)
        self.pack.write_bytes(b"S4OUTF2\nsynthetic")
        self.reject("require extracted", *args, self.pack)
        self.assertFalse((self.private / "legacy-saves").exists())

    def test_shared_log_does_not_truncate_vanilla(self):
        old = self.private / "play-log.txt"
        old.write_bytes(b"vanilla")
        try:
            (self.private / "legacy-play-log.txt").hardlink_to(old)
        except OSError:
            self.skipTest("hard links unavailable")
        self.reject("separate local paths", "--profile", "legacy", "--fast")
        self.assertEqual(old.read_bytes(), b"vanilla")

    def test_legacy_input_not_overwritten_by_log_or_cache(self):
        for output in ("legacy-play-log.txt", "fast/legacy-pipelines.bin"):
            path = self.private / output
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(self.pack.read_bytes())
            self.reject("separate local paths", "--profile", "legacy", "--fast", "--legacy-outfits", path)
            self.assertEqual(path.read_bytes(), self.pack.read_bytes())

    def test_redirected_save_directory_rejected(self):
        old = self.private / "vanilla-saves"
        old.mkdir()
        try:
            (self.private / "legacy-saves").symlink_to(old, target_is_directory=True)
        except OSError:
            self.skipTest("directory links unavailable")
        self.reject("separate local paths", "--profile", "legacy")


if __name__ == "__main__":
    unittest.main()
