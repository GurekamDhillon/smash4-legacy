"""Offline control snapshots use synthetic tag records and a mocked player."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

from launcher import client


class ControlTags(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.profile = client.Profile("legacy", self.root)
        self.game = self.root / "sample.wua"
        for file in (self.game, self.root / "build/game" / ("play" + client.EXT),
                     self.root / "generated/image.bin"):
            file.parent.mkdir(parents=True, exist_ok=True)
            file.touch()
        self.names = ["team/蓝", "Private P2"]
        self.files = []
        for tag, face in zip(self.names, ("1023", "0132")):
            path = self.profile.directory / "options" / (tag.encode().hex() + ".txt")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(("s4-options-1\n" + "".join(f"{k} {v}\n" for k, v in zip("abxy", face))
                              + "l 4\nr 5\nzl 6\nzr 7\nmanual_landing 0\nbuffer 9\nrumble 1\n").encode())
            self.files.append(path)

    def test_two_anonymous_maps(self):
        with patch.object(client.subprocess, "run") as run:
            run.return_value.returncode = 0
            for names, pair in [(self.names, "10234567,01324567"), (self.names[::-1], "01324567,10234567")]:
                self.profile.play_local(self.game, self.root, control_tags=names, jump_windows="3,2")
                command = run.call_args.args[0]
                self.assertEqual(command.count("--legacy-control-maps"), 1)
                self.assertEqual(command[command.index("--legacy-control-maps")+1], pair)
                self.assertEqual(command[command.index("--legacy-jump-window")+1], "3,2")
                for tag in names:
                    self.assertNotIn(tag, str(command))
                    self.assertNotIn(tag.encode().hex(), str(command))
            self.profile.play_local(self.game, self.root)
            self.assertNotIn("--legacy-control-maps", run.call_args.args[0])

    def test_combined_pair_reads_each_profile_once(self):
        self.files[0].write_bytes(self.files[0].read_bytes().replace(b"buffer 9", b"buffer 0"))
        with patch.object(client.subprocess, "run") as run, \
             patch.object(client, "tag_record", wraps=client.tag_record) as read:
            run.return_value.returncode = 0
            for names, maps, windows in ((self.names, "10234567,01324567", "0,9"),
                                         (self.names[::-1], "01324567,10234567", "9,0")):
                read.reset_mock()
                self.profile.play_local(self.game, self.root, control_tags=tuple(names),
                                        jump_tags=names, jump_buttons="y,x", aerial_window=True)
                self.assertEqual([c.args[1] for c in read.call_args_list], names)
                args = run.call_args.args[0]
                for flag, value in (("control-maps", maps), ("aerial-window", windows), ("jump-buttons", "y,x")):
                    self.assertEqual(args[args.index("--legacy-" + flag)+1], value)
                for name in names:
                    self.assertNotIn(name, str(args))
                    self.assertNotIn(name.encode().hex(), str(args))
            run.reset_mock()
            read.reset_mock()
            with self.assertRaises(client.Unavailable):
                self.profile.play_local(self.game, self.root, control_tags=self.names, jump_tags=self.names[::-1])
            run.assert_not_called()
            read.assert_not_called()

    def test_combined_cli(self):
        with patch.object(client.Profile, "play_local") as play, patch("builtins.print"), \
             patch.object(sys, "argv", ["launcher", "--play-local", str(self.game),
                           "--legacy-control-tags", *self.names, "--legacy-jump-tags", *self.names]):
            client.main()
            self.assertEqual(play.call_args.kwargs["jump_tags"], self.names)
            self.assertEqual(play.call_args.kwargs["control_tags"], self.names)
            self.assertNotIn("jump_windows", play.call_args.kwargs)

    def test_incomplete_pair_stops_before_report(self):
        with patch.object(client.subprocess, "run") as run:
            for i, path in enumerate(self.files):
                record = path.read_bytes()
                for bad in (record + b"x", record[:-1], record.replace(b"rumble 1", b"rumble 2"),
                            record.replace(b"zl 6", b"zl 8"), record.replace(b"buffer 9", b"buffer 11"),
                            record.replace(b"a 1" if i == 0 else b"a 0", b"a 2")):
                    path.write_bytes(bad)
                    with self.assertRaises(client.Unavailable):
                        self.profile.play_local(self.game, self.root, control_tags=self.names)
                path.unlink()
                with self.assertRaises(client.Unavailable):
                    self.profile.play_local(self.game, self.root, control_tags=self.names)
                path.write_bytes(record)
            self.assertFalse((self.profile.directory / "reports").exists())
            run.assert_not_called()

    def test_cli_isolation(self):
        tags = ["--legacy-control-tags", *self.names]
        cli = ["--play-local", str(self.game), *tags]
        with patch.object(client.Profile, "play_local") as play, patch("builtins.print"):
            with patch.object(sys, "argv", ["launcher", *cli]):
                client.main()
            self.assertEqual(play.call_args.kwargs["control_tags"], self.names)
            self.assertEqual(play.call_args.kwargs["jump_windows"], "0,0")
            play.reset_mock()
            for args in ([*cli, *tags], [*cli, "--profile", "vanilla"], [*cli, "--gc-check"],
                         [*cli, "--legacy-jump-tags", "P1", "P2"], ["--rollback-check", *tags],
                         ["--play-local", str(self.game), "--legacy-control-tags", "P1", ""]):
                with patch.object(sys, "argv", ["launcher", *args]), patch.object(sys, "stderr"), \
                     self.assertRaises(SystemExit) as error:
                    client.main()
                self.assertEqual(error.exception.code, 2)
            play.assert_not_called()
