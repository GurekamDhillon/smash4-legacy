"""Exercise the window action dispatcher without Tk, a player or any devices."""
# SPDX-License-Identifier: GPL-3.0-or-later
from inspect import Parameter, signature
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

from launcher.client import Profile, Unavailable
from launcher.gc_ports import PortPair
from launcher.window import run_action


class ControllerAction(unittest.TestCase):
    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.source = Path(folder.name) / "controller ports.txt"
        self.game = Path(folder.name) / "local.wua"
        row = b" 128 128 128 128 0 2 80 90 70 60 90 80 60 75 150 155\n"
        self.original = b"4" + row + b"1" + row
        self.source.write_bytes(self.original)
        self.pair = PortPair.read(self.source)
        self.replacement = b"2" + row + b"3" + row
        self.source.write_bytes(self.replacement)

    def test_keyword_only_and_old_calls(self):
        params = signature(run_action).parameters
        for key, default in (("gc_ports", None), ("gc_check", False)):
            self.assertEqual(params[key].kind, Parameter.KEYWORD_ONLY)
            self.assertIs(params[key].default, default)
        for mode in ("legacy", "vanilla"):
            with self.subTest(mode=mode):
                obj = Mock(spec=Profile, mode=mode)
                run_action(obj, "local", self.game, (), False)
                obj.play_local.assert_called_once_with(self.game)
                run_action(obj, "save", str(self.game), ("51420",), False)
                obj.configure.assert_called_once_with(str(self.game), "51420", stock_buffer=False)

    def test_snapshot_only_during_local_play(self):
        self.assertEqual(self.pair.contents, self.original)
        for mode in ("legacy", "vanilla"):
            for check in (False, True):
                with self.subTest(mode=mode, check=check):
                    obj = Mock(spec=Profile, mode=mode)
                    legacy = dict(jump_windows="0,10", auto_landing=True) if mode == "legacy" else {}
                    used = []

                    def play(path, *, gc_pads, gc_check, **kwargs):
                        self.assertEqual(path, self.game)
                        self.assertEqual(kwargs, legacy)
                        self.assertIs(gc_check, check)
                        self.assertIsInstance(gc_pads, Path)
                        self.assertFalse(gc_pads.is_symlink())
                        self.assertFalse(gc_pads.samefile(self.source))
                        self.assertEqual(gc_pads.read_bytes(), self.original)
                        used.append(gc_pads)
                        return "completed"

                    obj.play_local.side_effect = play
                    result = run_action(obj, "local", str(self.game), (), False,
                                        gc_ports=self.pair, gc_check=check, **legacy)
                    self.assertEqual(result, "completed")
                    obj.play_local.assert_called_once()
                    obj.configure.assert_not_called()
                    self.assertFalse(used[0].exists())
                    self.assertEqual(self.source.read_bytes(), self.replacement)

    def test_launch_error_removes_snapshot(self):
        self.source.unlink()
        for error in (Unavailable("player refused"), OSError("player unavailable")):
            with self.subTest(error=type(error).__name__):
                obj = Mock(spec=Profile, mode="legacy")
                used = []

                def fail(path, *, gc_pads, gc_check):
                    self.assertTrue(gc_check)
                    self.assertEqual(gc_pads.read_bytes(), self.original)
                    used.append(gc_pads)
                    raise error

                obj.play_local.side_effect = fail
                with self.assertRaises((Unavailable, OSError)):
                    run_action(obj, "local", self.game, (), False, gc_ports=self.pair, gc_check=True)
                obj.play_local.assert_called_once()
                obj.configure.assert_not_called()
                self.assertFalse(used[0].exists())
                self.assertFalse(self.source.exists())

    def test_missing_title_does_not_launch(self):
        obj = Mock(spec=Profile, mode="vanilla")
        self.assertEqual(run_action(obj, "local", "", (), False, gc_ports=self.pair, gc_check=True),
                         run_action(obj, "local", "", (), False))
        self.assertEqual(obj.mock_calls, [])

    def test_incomplete_snapshot_is_removed_before_launch(self):
        obj = Mock(spec=Profile, mode="legacy")
        write = Path.write_bytes
        attempted = []

        def short_write(path, contents):
            self.assertNotEqual(path, self.source)
            attempted.append(path)
            write(path, contents[:4])
            raise OSError("short write")

        with patch.object(Path, "write_bytes", short_write), self.assertRaises((Unavailable, OSError)):
            run_action(obj, "local", self.game, (), False, gc_ports=self.pair)
        self.assertEqual(obj.mock_calls, [])
        self.assertEqual(len(attempted), 1)
        self.assertFalse(attempted[0].exists())
        self.assertEqual(self.source.read_bytes(), self.replacement)

    def test_only_local_can_use_ports(self):
        for mode in ("legacy", "vanilla"):
            for task in ("save", "connect", "session", "boot", "rollback"):
                for ports, check in ((self.pair, False), (self.pair, True), (None, True)):
                    with self.subTest(mode=mode, task=task, pair=ports is not None, check=check):
                        obj = Mock(spec=Profile, mode=mode)
                        with self.assertRaises(Unavailable):
                            run_action(obj, task, self.game, ("51420",), False,
                                       gc_ports=ports, gc_check=check)
                        self.assertEqual(obj.mock_calls, [])

    def test_invalid_inputs_never_launch(self):
        impostor = SimpleNamespace(ports=self.pair.ports, contents=self.pair.contents)
        invalid = [dict(gc_ports=p) for p in (False, 0, "", self.source, str(self.source),
                                              self.pair.contents, self.pair.ports, impostor)]
        invalid += [dict(gc_ports=self.pair, gc_check=x) for x in (0, 1, None, "yes", [], {})]
        invalid.append(dict(gc_check=True))
        for i, options in enumerate(invalid):
            with self.subTest(index=i):
                obj = Mock(spec=Profile, mode="vanilla")
                with self.assertRaises(Unavailable):
                    run_action(obj, "local", self.game, (), False, **options)
                self.assertEqual(obj.mock_calls, [])


if __name__ == "__main__":
    unittest.main()
