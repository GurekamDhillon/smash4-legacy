"""Exercise tools/play.py argument handling without a compiler, USB device or window."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import chdir, redirect_stderr, redirect_stdout
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[2] / "tools"
with patch.object(sys, "path", [str(TOOLS), *sys.path]):
    import play


class GameCubePlay(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.enterContext(chdir(root))
        self.private = root / "private"
        self.work = self.private / "complete"
        self.normal = self.work / "build/game"
        self.fast = self.private / "fast/build/game"
        self.image = self.work / "generated/image.bin"
        self.game = root / "test game.wua"
        self.pads = Path("controller profiles/two seats.txt")
        for file in (self.normal / "build.ninja", self.image, self.game, self.pads):
            file.parent.mkdir(parents=True, exist_ok=True)
            file.touch()
        self.enterContext(patch.object(subprocess, "Popen", side_effect=AssertionError("unexpected launch")))
        self.run_player = self.enterContext(patch.object(subprocess, "run"))
        self.run_player.return_value.returncode = 0
        self.build = self.enterContext(patch.object(play.card_check, "build", return_value=root / "player"))
        self.optimize = self.enterContext(patch.object(play.card_check, "optimized", return_value=self.fast))
        self.config = self.enterContext(patch.object(play.card_check, "configuration",
                                                    return_value={"S4_PLAYER_LIBUSB": "test USB directory"}))

    def invoke(self, *options):
        argv = ["play.py", str(self.work), str(self.game), *options]
        with patch.object(sys, "argv", argv), redirect_stdout(io.StringIO()):
            return play.main()

    def reject(self, reason, *options):
        error = io.StringIO()
        with redirect_stderr(error), self.assertRaises(SystemExit) as caught:
            self.invoke(*options)
        self.assertEqual(caught.exception.code, 2)
        self.assertIn(reason, error.getvalue())
        self.build.assert_not_called()
        self.run_player.assert_not_called()
        self.assertFalse((self.private / "vanilla-saves").exists())
        self.assertFalse((self.private / "play-log.txt").exists())

    def test_invalid_limits_stop_before_build(self):
        for value in ("0", "-1", str(2**64)):
            with self.subTest(frames=value):
                self.reject("--measure requires", "--fast", "--measure", value)
        for value in ("0", "-1"):
            with self.subTest(jobs=value):
                self.reject("--jobs must", "--fast", "--jobs", value)
        self.optimize.assert_not_called()

    def test_bounded_player(self):
        self.assertEqual(self.invoke("--measure", "1", "--jobs", "1"), 0)
        self.build.assert_called_once_with(self.normal, self.work / "card-src", 1, "play")
        self.assertEqual(self.run_player.call_args.args[0][-4:], ["--frames", "1", "--fast-forward", "yes"])

    def test_default_does_not_require_usb(self):
        self.assertEqual(self.invoke(), 0)
        self.optimize.assert_not_called()
        self.config.assert_not_called()
        self.build.assert_called_once_with(self.normal, self.work / "card-src", 2, "play")
        self.run_player.assert_called_once()
        self.assertNotIn("--gc-pads", self.run_player.call_args.args[0])

    def test_fast_without_calibration_keeps_default_input(self):
        self.assertEqual(self.invoke("--fast"), 0)
        self.optimize.assert_called_once_with(self.normal, self.private / "fast")
        self.config.assert_not_called()
        self.run_player.assert_called_once()
        self.assertNotIn("--gc-pads", self.run_player.call_args.args[0])

    def test_missing_default_calibration(self):
        self.reject("missing GameCube calibration file", "--gc-pads", "absent.txt")
        self.config.assert_not_called()

    def test_missing_or_directory_calibration_stops_before_fast_build(self):
        for path in (self.pads.parent, self.pads.with_name("missing.txt")):
            with self.subTest(path=path):
                self.reject("missing GameCube calibration file", "--fast", "--gc-pads", str(path))
                self.optimize.assert_not_called()
                self.config.assert_not_called()

    def test_missing_usb_setting(self):
        self.config.return_value = {}
        self.reject("S4_PLAYER_LIBUSB", "--gc-pads", str(self.pads))
        self.config.assert_called_once_with(self.normal)

    def test_empty_fast_usb_setting(self):
        self.config.return_value = {"S4_PLAYER_LIBUSB": ""}
        self.reject("S4_PLAYER_LIBUSB", "--fast", "--gc-pads", str(self.pads))
        self.config.assert_called_once_with(self.fast)

    def check_launch(self, fast):
        flags = ["--fast"] if fast else []
        self.assertEqual(self.invoke(*flags, "--gc-pads", str(self.pads)), 0)
        if fast:
            self.optimize.assert_called_once_with(self.normal, self.private / "fast")
        else:
            self.optimize.assert_not_called()
        folder = self.fast if fast else self.normal
        self.config.assert_called_once_with(folder)
        self.build.assert_called_once_with(folder, folder.parents[1] / "card-src", 2, "play")
        self.run_player.assert_called_once()
        command = self.run_player.call_args.args[0]
        self.assertEqual(self.run_player.call_args.kwargs["cwd"], self.private)
        for flag, path in (("--gc-pads", self.pads.resolve()), ("--image", self.image),
                           ("--game", self.game), ("--saves", self.private / "vanilla-saves")):
            self.assertEqual(command.count(flag), 1)
            self.assertEqual(command[command.index(flag) + 1], str(path))

    def test_calibration_path(self):
        self.check_launch(False)
        self.assertNotIn("--gc-check", self.run_player.call_args.args[0])

    def test_report_requires_live_controllers(self):
        self.reject("--gc-check requires --gc-pads", "--gc-check")
        self.reject("normal full-game play", "--gc-pads", str(self.pads), "--gc-check", "--measure", "12")

    def test_controller_report(self):
        self.assertEqual(self.invoke("--gc-pads", str(self.pads), "--gc-check"), 0)
        argv = self.run_player.call_args.args[0]
        self.assertEqual(argv.count("--gc-check"), 1)
        self.assertEqual(argv[argv.index("--gc-check")+1], "yes")

    def test_fast_calibration_path(self):
        self.check_launch(True)


if __name__ == "__main__":
    unittest.main()
