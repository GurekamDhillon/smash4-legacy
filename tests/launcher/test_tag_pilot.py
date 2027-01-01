"""Offline menu-to-launcher checks with temporary profiles and scripted pads."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import MagicMock, Mock, patch

from launcher import client, window
from launcher.client import Profile, Unavailable
from launcher.window import LANDING, offline_controls, run_action


class TagPilot(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.profile = Profile("legacy", self.root)
        self.stock = Profile("vanilla", self.root)
        self.game = self.root / "test.wua"
        self.game.touch()
        self.player = self.root / "build/game" / ("play" + client.EXT)
        image = self.root / "generated/image.bin"
        for path in (self.player, image):
            path.parent.mkdir(parents=True, exist_ok=True)
        image.touch()

    def write(self, name, n):
        path = self.profile.directory / "options" / (name.encode().hex() + ".txt")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"s4-options-1\na 0\nb 1\nx 2\ny 3\nl 4\nr 5\nzl 6\nzr 7\nmanual_landing 1\n"
                         + f"buffer {n}\nrumble 0\n".encode())
        return path

    def launch_pair(self, profile=None, **kwargs):
        self.player.touch()
        with patch.object(client.subprocess, "run") as play:
            play.return_value.returncode = 0
            (profile or self.profile).play_local(self.game, self.root, **kwargs)
            args = play.call_args.args[0]
            if "--legacy-jump-window" not in args:
                return None
            self.assertEqual(args.count("--legacy-jump-window"), 1)
            self.assertNotIn("--legacy-jump-tags", args)
            return args[args.index("--legacy-jump-window")+1]

    def test_save_and_restart_only_keeps_source(self):
        p1, p2 = "team/蓝", "Con"
        self.write(p1, 5)
        self.write(p2, 10)
        run_action(self.profile, "save", self.game, ("51421",), False, jump_tags=(p1, p2))
        fresh = Profile("legacy", self.root)
        self.assertEqual(fresh.settings(), dict(game=str(self.game), port=51421, jump_tags=[p1, p2]))
        self.assertIsNone(self.launch_pair(fresh))
        self.assertEqual(self.launch_pair(fresh, jump_tags=fresh.settings()["jump_tags"]), "5,10")
        self.write(p1, 2)
        self.assertEqual(self.launch_pair(fresh, jump_tags=(p2, p1)), "10,2")
        self.assertEqual(self.launch_pair(fresh, jump_tags=(p1, p2), jump_windows="0,4"), "0,4")
        self.assertEqual(fresh.settings()["jump_tags"], [p1, p2])
        run_action(fresh, "save", self.game, ("51422",), False, "1,10")
        self.assertEqual(self.profile.settings(), dict(game=str(self.game), port=51422, jump_windows="1,10"))
        self.assertEqual(self.stock.settings(), {})

    def test_fresh_guest_and_damaged_records(self):
        self.assertEqual(self.launch_pair(jump_tags=("New", "")), "0,0")
        self.assertFalse((self.profile.directory / "options").exists())
        self.write("Second", 6)
        path = self.write("First", 9)
        valid = path.read_bytes()
        for damaged in (valid + b"x", valid[:-1], valid.replace(b"9", b"09"), valid.replace(b"9", b"11"),
                        valid.replace(b"1\n", b"1\r\n"), valid.replace(b"rumble 0", b"rumble 8"), b"x" * 1024):
            path.write_bytes(damaged)
            self.assertEqual(self.launch_pair(jump_tags=("First", "Second")), "0,6")
            self.assertEqual(path.read_bytes(), damaged)
        for button in (b"x 2", b"l 4"):
            path.write_bytes(valid.replace(button, button[:2] + b"0"))
            with self.assertRaisesRegex(Unavailable, "default controls"):
                self.launch_pair(jump_tags=("First", "Second"))
            self.assertEqual(self.launch_pair(jump_tags=("First", "Second"), jump_windows="1,3"), "1,3")

    def test_isolation_and_invalid_seats(self):
        with patch.object(client, "tag_buffer", side_effect=AssertionError):
            self.assertIsNone(self.launch_pair(self.stock))
            with self.assertRaises(Unavailable):
                self.launch_pair(self.stock, jump_tags=("P1", "P2"))
            with self.assertRaises(Unavailable):
                self.stock.configure("test", 51420, jump_tags=("P1", "P2"))
            for names in (("A", "A"), ("", "rules"), "AB", [0, 1], ("A",), ["a"*126, ""], ["", "x\0"]):
                with self.assertRaises(Unavailable):
                    self.launch_pair(jump_tags=names)

    def test_offline_defaults_reach_native_command_and_leave_vanilla_clean(self):
        self.player.touch()
        cli = ["launcher", "--play-local", str(self.game)]
        original = Profile.play_local

        def local(profile, game, **choices):
            return original(Profile(profile.mode, self.root), game, self.root, **choices)

        with patch.object(Profile, "play_local", local), patch("builtins.print"), \
                patch.object(client.subprocess, "run") as start:
            start.return_value.returncode = 0
            for mode in ("legacy", "vanilla", "legacy"):
                with patch.object(sys, "argv", [*cli, "--profile", mode]):
                    client.main()
                native = start.call_args.args[0]
                choice, enabled, windows = offline_controls(mode)
                run_action(self.profile if mode == "legacy" else self.stock, "local",
                           self.game, (), False, windows if enabled else None, auto_landing=LANDING[choice] == "all")
                for command in (native, start.call_args.args[0]):
                    for flag, value in (("--legacy-auto-landing", "yes"), ("--legacy-jump-window", "0,0")):
                        self.assertEqual(command.count(flag), int(mode == "legacy"))
                        if mode == "legacy":
                            self.assertEqual(command[command.index(flag)+1], value)
                    self.assertNotIn("--legacy-neutral-landing", command)
            self.assertEqual(start.call_count, 6)

    def test_save_preserves_stock_buffer_and_restores_pair_when_reenabled(self):
        for disabled in (True, False):
            run_action(self.profile, "save", self.game, ("51421",), False, "1,9", stock_buffer=disabled)
            saved = Profile("legacy", self.root).settings()
            self.assertEqual(saved["jump_windows"], "1,9")
            choice, enabled, windows = offline_controls("legacy", saved)
            self.assertEqual(enabled, not disabled)
            self.assertEqual(windows, "1,9")
            self.assertEqual(LANDING[choice], "all")
            with patch.object(Profile, "play_local") as play:
                run_action(self.profile, "local", self.game, (), False,
                           windows if enabled else None, auto_landing=LANDING[choice] == "all")
                self.assertEqual(play.call_args.kwargs, {"auto_landing": True} if disabled else
                                 {"auto_landing": True, "jump_windows": "1,9"})
        for bad in (1, "true", None):
            with self.assertRaises(Unavailable):
                self.profile.configure(self.game, 51421, stock_buffer=bad)
        with self.assertRaises(Unavailable):
            self.stock.configure(self.game, 51421, stock_buffer=True)

    def test_legacy_stock_controls_are_independent_and_offline_only(self):
        cli = ["launcher", "--play-local", "game.wua"]
        lag, buffer = "--legacy-stock-landing", "--legacy-stock-buffer"
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            for flags, wanted in (([], dict(auto_landing=True, jump_windows="0,0")),
                                  ([lag], dict(jump_windows="0,0")), ([buffer], dict(auto_landing=True)),
                                  ([lag, buffer], {}), ([lag, "--legacy-jump-window", "1,9"], dict(jump_windows="1,9")),
                                  ([buffer, "--legacy-neutral-landing", "auto,manual"],
                                   dict(neutral_landing="auto,manual"))):
                with patch.object(sys, "argv", cli + flags):
                    client.main()
                play.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=None, **wanted)
                play.reset_mock()
            invalid = [[*cli, lag, "--legacy-auto-landing", "yes"],
                       [*cli, lag, "--legacy-neutral-landing", "manual,auto"],
                       [*cli, buffer, "--legacy-jump-window", "0,1"],
                       [*cli, buffer, "--legacy-jump-tags", "A", "B"],
                       [*cli, buffer, "--legacy-jump-buttons", "x,y"]]
            for flag in (lag, buffer):
                invalid.extend(([*cli, flag, flag], [*cli, flag, "--profile", "vanilla"],
                                ["launcher", "--boot-check", "game.wua", flag],
                                ["launcher", "--session", "localhost:1234", flag]))
            for args in invalid:
                with patch.object(sys, "argv", args), patch.object(sys, "stderr"), self.assertRaises(SystemExit) as err:
                    client.main()
                self.assertEqual(err.exception.code, 2)
            play.assert_not_called()

    def test_cli_and_window_resolve_the_same_source(self):
        tags = ["Tag One", ""]
        args = ["--play-local", "game.wua", "--legacy-jump-tags", *tags]
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            with patch.object(sys, "argv", ["launcher", *args]):
                client.main()
            self.assertEqual(play.call_args.kwargs["jump_tags"], tags)
            run_action(self.profile, "local", "game.wua", (), False, jump_tags=tags)
            play.assert_called_with(Path("game.wua"), jump_tags=tags)
            with patch.object(sys, "argv", ["launcher", *args, "--legacy-jump-window", "9,5"]):
                client.main()
            self.assertNotIn("jump_tags", play.call_args.kwargs)
            self.assertEqual(play.call_args.kwargs["jump_windows"], "9,5")
            play.reset_mock()
            for command in ([*args, "--profile", "vanilla"], [*args, "--legacy-jump-tags", "A", "B"],
                            ["--rollback-check", *args[2:]], ["--boot-check", "game.wua", *args[2:]]):
                with patch.object(sys, "argv", ["launcher", *command]), patch.object(sys, "stderr"), \
                        self.assertRaises(SystemExit) as err:
                    client.main()
                self.assertEqual(err.exception.code, 2)
            play.assert_not_called()

    def test_jump_buttons_cli_requires_offline_legacy_window_or_tags(self):
        cli = ["launcher", "--play-local", "game.wua"]
        window = ["--legacy-jump-window", "0,10"]
        tags = ["--legacy-jump-tags", "First", "Second"]
        flag = "--legacy-jump-buttons"
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            for pair in ("x,x", "x,y", "y,x", "y,y"):
                for source, expected in ((window, dict(jump_windows="0,10")),
                                         (tags, dict(jump_tags=tags[1:])),
                                         (tags + window, dict(jump_windows="0,10"))):
                    with patch.object(sys, "argv", [*cli, flag, pair, *source]):
                        client.main()
                    play.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=None,
                                                 jump_buttons=pair, auto_landing=True, **expected)
                    play.reset_mock()
        buttons = [flag, "x,y"]
        invalid = [[*cli, *window, flag, value] for value in
                   ("", "x", "x,y,y", "a,y", "X,Y", "x, y", "x,y\n", "y,x ")]
        invalid.extend(([*cli, *buttons], [*cli, *window, flag], [*cli, *window, *buttons, *buttons],
                        [*cli, *tags, *buttons, flag, "y,x"], [*cli, *window, *buttons, "--profile", "vanilla"],
                        [*cli, *buttons, "--legacy-jump-window", "0,11"],
                        [*cli, *buttons, "--legacy-jump-tags", "Same", "Same"],
                        ["launcher", "--boot-check", "game.wua", *buttons],
                        ["launcher", "--rollback-check", *buttons],
                        ["launcher", "--session", "127.0.0.1:51420", *buttons]))
        with patch.object(client, "Profile") as profile, patch.object(sys, "stderr"), \
                patch("getpass.getpass", side_effect=AssertionError):
            for command in invalid:
                with self.subTest(command=command), patch.object(sys, "argv", command):
                    with self.assertRaises(SystemExit) as err:
                        client.main()
                    self.assertEqual(err.exception.code, 2)
            profile.assert_not_called()

    def test_jump_buttons_are_explicit_and_do_not_remap_or_persist(self):
        self.player.touch()
        tags = ["First", "Second"]
        files = [self.write(tags[0], 2), self.write(tags[1], 7)]
        self.profile.configure(self.game, 51420, jump_tags=tags)
        files.append(self.profile.directory / "settings.json")
        before = [path.read_bytes() for path in files]
        flag = "--legacy-jump-buttons"
        with patch.object(client.subprocess, "run") as play:
            play.return_value.returncode = 0
            for pair in ("x,x", "x,y", "y,x", "y,y"):
                for options, windows in ((dict(jump_tags=tags), "2,7"), (dict(jump_windows="0,0"), "0,0")):
                    self.profile.play_local(self.game, self.root, jump_buttons=pair, **options)
                    command = play.call_args.args[0]
                    for option, expected in ((flag, pair), ("--legacy-jump-window", windows)):
                        self.assertEqual(command.count(option), 1)
                        self.assertEqual(command[command.index(option)+1], expected)
                    self.assertNotIn("--legacy-jump-tags", command)
            self.assertEqual(before, [path.read_bytes() for path in files])
            for profile, options in ((Profile("legacy", self.root), dict(jump_tags=tags)), (self.stock, {})):
                profile.play_local(self.game, self.root, **options)
                self.assertNotIn(flag, play.call_args.args[0])

    def test_invalid_jump_buttons_cannot_create_reports_or_start_play(self):
        self.player.touch()
        path = self.write("Other", 3)
        remapped = path.read_bytes().replace(b"y 3", b"y 0")
        path.write_bytes(remapped)
        with patch.object(Profile, "report") as report, patch.object(client.subprocess, "run") as play:
            for value in (0, True, ("x", "y"), ["y,x"], "y", "y,Y", "x,z", "x, y", "x,y\n"):
                with self.subTest(value=value), self.assertRaises(Unavailable):
                    self.profile.play_local(self.game, self.root, jump_windows="0,10", jump_buttons=value)
            for profile, options in ((self.profile, {}), (self.profile, dict(jump_windows="01,2")),
                                     (self.stock, dict(jump_windows="0,10")), (self.stock, {}),
                                     (self.profile, dict(jump_tags=["Other", ""]))):
                with self.assertRaises(Unavailable):
                    profile.play_local(self.game, self.root, jump_buttons="x,y", **options)
            report.assert_not_called()
            play.assert_not_called()
        self.assertEqual(path.read_bytes(), remapped)
        self.assertFalse((self.profile.directory / "reports").exists())
        self.assertFalse(self.stock.directory.exists())

    def test_auto_landing_is_a_separate_explicit_offline_option(self):
        cli = ["launcher", "--play-local", "game.wua"]
        flag = ["--legacy-auto-landing", "yes"]
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            with patch.object(sys, "argv", [*cli, *flag]):
                client.main()
            play.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=None,
                                         auto_landing=True, jump_windows="0,0")
            with patch.object(sys, "argv", [*cli, *flag, "--legacy-jump-window", "0,8"]):
                client.main()
            play.assert_called_with(Path("game.wua"), outfits=None, gc_pads=None,
                                    jump_windows="0,8", auto_landing=True)
            run_action(self.profile, "local", "game.wua", (), False, jump_tags=("One", "Two"), auto_landing=True)
            play.assert_called_with(Path("game.wua"), jump_tags=["One", "Two"], auto_landing=True)
            play.reset_mock()
            for command in ([*cli, *flag, "--profile", "vanilla"], [*cli, *flag, *flag],
                            [*cli, flag[0]], [*cli, flag[0], "true"], [*cli, flag[0], "no"],
                            ["launcher", "--boot-check", "game.wua", *flag],
                            ["launcher", "--rollback-check", *flag],
                            ["launcher", "--session", "127.0.0.1:51420", *flag]):
                with patch.object(sys, "argv", command), patch.object(sys, "stderr"), \
                        self.assertRaises(SystemExit) as err:
                    client.main()
                self.assertEqual(err.exception.code, 2)
            play.assert_not_called()
        for task in ("save", "boot", "rollback", "connect", "session"):
            with self.assertRaises(Unavailable):
                run_action(self.profile, task, "game.wua", (), False, auto_landing=True)
        for invalid in (None, 0, 1, "yes", "false"):
            with self.assertRaises(Unavailable):
                self.launch_pair(auto_landing=invalid)
        with self.assertRaises(Unavailable):
            self.launch_pair(self.stock, auto_landing=True)

    def test_auto_landing_does_not_change_tag_files_or_follow_a_restart(self):
        tags = ["Alpha", "Beta"]
        files = [self.write(tags[0], 4), self.write(tags[1], 2)]
        self.profile.configure(self.game, 51420, jump_tags=tags)
        files.append(self.profile.directory / "settings.json")
        before = [p.read_bytes() for p in files]
        self.player.touch()
        incomplete = self.root / "update_only"
        incomplete.mkdir()
        with patch.object(client.subprocess, "run") as start:
            start.return_value.returncode = 0
            with self.assertRaises(Unavailable):
                self.profile.play_local(incomplete, self.root, auto_landing=True)
            start.assert_not_called()
            self.profile.play_local(self.game, self.root, jump_tags=tags, auto_landing=True)
            command = start.call_args.args[0]
            self.assertEqual(command.count("--legacy-auto-landing"), 1)
            self.assertEqual(command[command.index("--legacy-auto-landing") + 1], "yes")
            self.assertEqual(command[command.index("--legacy-jump-window") + 1], "4,2")
            self.assertEqual(before, [p.read_bytes() for p in files])
            for profile in (Profile("legacy", self.root), self.stock):
                profile.play_local(self.game, self.root)
                self.assertNotIn("--legacy-auto-landing", start.call_args.args[0])
                self.assertNotIn("--legacy-jump-window", start.call_args.args[0])

    def test_dash_file_requires_explicit_offline_legacy_selection(self):
        path = self.root / "prepared parameters.txt"
        path.write_text("test table awaiting native validation", encoding="ascii")
        flag = ["--legacy-dash", str(path)]
        cli = ["launcher", "--play-local", "game.wua"]
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            with patch.object(sys, "argv", [*cli, *flag]):
                client.main()
            play.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=None, dash=path,
                                         auto_landing=True, jump_windows="0,0")
            run_action(self.profile, "local", "game.wua", (), False, dash=str(path))
            play.assert_called_with(Path("game.wua"), dash=path)
            play.reset_mock()
            for command in ([*cli, *flag, "--profile", "vanilla"], [*cli, *flag, *flag],
                            ["launcher", "--boot-check", "game.wua", *flag], ["launcher", "--rollback-check", *flag],
                            ["launcher", "--session", "127.0.0.1:51420", *flag]):
                with patch.object(sys, "argv", command), patch.object(sys, "stderr"), \
                        self.assertRaises(SystemExit) as err:
                    client.main()
                self.assertEqual(err.exception.code, 2)
            play.assert_not_called()
        for task in ("save", "boot", "rollback", "connect", "session"):
            with self.assertRaises(Unavailable):
                run_action(self.profile, task, "game.wua", (), False, dash=path)
        self.player.touch()
        self.profile.configure(self.game, 51420)
        with patch.object(client.subprocess, "run") as run:
            run.return_value.returncode = 0
            self.profile.play_local(self.game, self.root, dash=path, auto_landing=True, jump_windows="3,9")
            command = run.call_args.args[0]
            for name, value in (("--legacy-dash", str(path.resolve())), ("--legacy-auto-landing", "yes"),
                                ("--legacy-jump-window", "3,9")):
                self.assertEqual(command.count(name), 1)
                self.assertEqual(command[command.index(name)+1], value)
            self.assertNotIn(path.name, (self.profile.directory / "settings.json").read_text("utf-8"))
            for profile in (Profile("legacy", self.root), self.stock):
                profile.play_local(self.game, self.root)
                self.assertNotIn("--legacy-dash", run.call_args.args[0])
            run.reset_mock()
            with self.assertRaises(Unavailable):
                self.stock.play_local(self.game, self.root, dash=path)
            for invalid in (self.root, self.root / "missing", self.profile.directory / "settings.json"):
                with self.assertRaises(Unavailable):
                    self.profile.play_local(self.game, self.root, dash=invalid)
            for size in (0, 65536):
                path.write_bytes(b"x" * size)
                with self.assertRaises(Unavailable):
                    self.profile.play_local(self.game, self.root, dash=path)
            run.assert_not_called()

    def test_movement_menu_binding_clear_save_and_profile_switch(self):
        # Exercise open_launcher's actual callbacks without creating a Tcl
        # interpreter, opening a window, spawning a worker or starting a game.
        buttons, options = {}, {}

        class Field:
            def __init__(self, value=""):
                self.value = value

            def set(self, value):
                self.value = value

            def get(self):
                return self.value

        def widget(*args, **kwargs):
            control = Mock()
            control.winfo_manager.return_value = ""
            control.pack.side_effect = lambda **kw: setattr(control.winfo_manager, "return_value", "pack")
            control.pack_forget.side_effect = lambda: setattr(control.winfo_manager, "return_value", "")
            control.add_checkbutton.side_effect = lambda label, variable: options.update({label: variable})
            if "text" in kwargs:
                buttons[kwargs["text"]] = control
                control.invoke.side_effect = kwargs.get("command")
            return control

        root = Mock()
        root.after.side_effect = lambda delay, fn: fn()
        reference = self.root / "params.txt"
        reference.write_bytes(b"fixture")
        choices = widget()
        tk = SimpleNamespace(Tk=lambda: root, StringVar=Field, BooleanVar=Field, IntVar=Field,
                             OptionMenu=lambda *args: MagicMock(), filedialog=Mock(), messagebox=Mock(),
                             Menu=Mock(return_value=choices),
                             **{k: widget for k in ("Frame", "Label", "Button", "Entry", "Menubutton",
                                                    "Checkbutton", "Radiobutton", "Spinbox")})
        tk.filedialog.askopenfilename.return_value = str(reference)
        self.profile.configure(self.game, 51420)
        self.stock.configure(self.game, 51421)
        with patch.dict(sys.modules, {"tkinter": tk}), \
                patch.object(window, "Thread", side_effect=lambda target, daemon: SimpleNamespace(start=target)), \
                patch.object(Profile, "play_local") as play:
            window.open_launcher(self.profile)
            menu = buttons["Movement options ▾"]
            menu.configure.assert_called_once_with(menu=choices)
            select = buttons["Movement file…"].invoke
            launch = buttons["Play offline"].invoke
            self.assertEqual(list(options), ["Jump timing", "Run speed", "Walk speed", "Traction",
                                             "Air drift", "Fall speeds", "Gravity and jump heights"])
            self.assertFalse(menu.winfo_manager())
            select()
            self.assertTrue(menu.winfo_manager())
            defaults = dict(auto_landing=True, jump_windows="0,0")
            for name, key in zip(options, ("movement", "run_speed", "walk_speed", "traction",
                                           "air_drift", "fall_speed", "gravity")):
                options[name].set(True)
                launch()
                expected = {"movement": reference} if key == "movement" else {"dash": reference, key: True}
                play.assert_called_once_with(self.game, **defaults, **expected)
                play.reset_mock()
                options[name].set(False)
            for field in options.values():
                field.set(True)
            buttons["Save"].invoke()
            self.assertEqual(self.profile.settings(), dict(game=str(self.game), port=51420, jump_windows="0,0"))
            self.assertNotIn("params.txt", (self.profile.directory / "settings.json").read_text("utf-8"))
            select()  # Clear
            self.assertFalse(menu.winfo_manager())
            self.assertFalse(any(v.get() for v in options.values()))
            launch()
            play.assert_called_once_with(self.game, **defaults)
            play.reset_mock()
            # The controller menu belongs to the local preview. A later error
            # or a profile switch must hide the previous result.
            controller = {entry.kwargs["label"]: entry.kwargs["command"]
                          for entry in choices.add_command.call_args_list}
            row = b" 128 128 128 128 0 2 80 90 70 60 90 80 60 75 150 155\n"
            calibration = self.root / "ports.txt"
            calibration.write_bytes(b"4" + row + b"1" + row)
            tk.filedialog.askopenfilename.return_value = str(calibration)
            controller["GameCube · choose ports and check…"]()
            tk.filedialog.askopenfilename.return_value = ""
            controller["GameCube · choose ports…"]()
            play.return_value = "Local controller totals"
            launch()
            self.assertIs(play.call_args.kwargs["gc_check"], True)
            self.assertFalse(play.call_args.kwargs["gc_pads"].exists())
            choices.entryconfigure.assert_called_with("View last check…", state="normal")
            controller["View last check…"]()
            tk.messagebox.showinfo.assert_called_once_with("GameCube controller check",
                                                          "Local controller totals", parent=root)
            play.side_effect = Unavailable("Test error")
            launch()
            choices.entryconfigure.assert_called_with("View last check…", state="disabled")
            play.reset_mock(side_effect=True)
            tk.filedialog.askopenfilename.return_value = str(reference)
            select()
            for field in options.values():
                field.set(True)
            buttons[window.NAME["vanilla"]].invoke()
            self.assertFalse(menu.winfo_manager())
            self.assertFalse(any(v.get() for v in options.values()))
            launch()
            play.assert_called_once_with(self.game)
            play.reset_mock()
            buttons[window.NAME["legacy"]].invoke()
            launch()
            play.assert_called_once_with(self.game, **defaults)

    def test_movement_options_are_independent_and_cleared_each_launch(self):
        path = self.root / "reference.txt"
        path.write_bytes(b"fixture")
        self.player.touch()
        cli = ["launcher", "--play-local", str(self.game)]
        features = {"run": "run_speed", "walk": "walk_speed", "traction": "traction",
                    "air-drift": "air_drift", "fall-speed": "fall_speed", "gravity": "gravity"}
        for mask in range(128):
            mode = "movement" if mask & 1 else "dash"
            flags, selected = [], {mode: path}
            for i, (flag, key) in enumerate(features.items(), 1):
                if mask & (1 << i):
                    flags += ["--legacy-" + flag, "yes"]
                    selected[key] = True
            with patch.object(Profile, "play_local") as play, patch("builtins.print"):
                with patch.object(sys, "argv", [*cli, "--legacy-" + mode, str(path), *flags]):
                    client.main()
                play.assert_called_once_with(self.game, outfits=None, gc_pads=None,
                                             auto_landing=True, jump_windows="0,0", **selected)
                play.reset_mock()
                run_action(self.profile, "local", self.game, (), False, **selected)
                play.assert_called_once_with(self.game, **selected)
            with patch.object(client.subprocess, "run") as start:
                start.return_value.returncode = 0
                self.profile.play_local(self.game, self.root, **selected)
                command = start.call_args.args[0]
                for flag, key in features.items():
                    option = "--legacy-" + flag
                    self.assertEqual(command.count(option), int(key in selected))
                    if key in selected:
                        self.assertEqual(command[command.index(option) + 1], "yes")
        for flag, key in features.items():
            option = ["--legacy-" + flag, "yes"]
            for extras in (option, ["--legacy-dash", str(path), *option, *option],
                           ["--legacy-dash", str(path), *option, "--profile", "vanilla"]):
                with patch.object(sys, "argv", cli + extras), patch.object(sys, "stderr"), \
                        patch.object(Profile, "play_local") as play, self.assertRaises(SystemExit) as err:
                    client.main()
                self.assertEqual(err.exception.code, 2)
                play.assert_not_called()
            with self.assertRaises(Unavailable):
                self.profile.play_local(self.game, self.root, **{key: 1}, dash=path)
            with self.assertRaises(Unavailable):
                self.stock.play_local(self.game, self.root, **{key: True}, dash=path)

    def test_run_settings_require_exactly_one_private_movement_source(self):
        path = self.root / "private table.txt"
        path.write_bytes(b"local reference")
        self.player.touch()
        cli = ["launcher", "--play-local", str(self.game)]
        run = ["--legacy-run", "yes"]
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            for mode in ("dash", "movement"):
                option = {mode: path}
                with patch.object(sys, "argv", [*cli, "--legacy-" + mode, str(path), *run]):
                    client.main()
                play.assert_called_once_with(self.game, outfits=None, gc_pads=None, **option,
                                             run_speed=True, jump_windows="0,0", auto_landing=True)
                play.reset_mock()
                run_action(self.profile, "local", self.game, (), False, **option, run_speed=True)
                play.assert_called_once_with(self.game, **option, run_speed=True)
                play.reset_mock()
            dash = ["--legacy-dash", str(path)]
            for args in ([*cli, *run], [*cli, *dash, *run, *run], [*cli, *dash, "--legacy-run", "no"],
                         [*cli, *dash, *run, "--legacy-movement", str(path)],
                         [*cli, *dash, *run, "--profile", "vanilla"],
                         ["launcher", "--boot-check", str(self.game), *dash, *run]):
                with patch.object(sys, "argv", args), patch.object(sys, "stderr"), self.assertRaises(SystemExit) as err:
                    client.main()
                self.assertEqual(err.exception.code, 2)
            play.assert_not_called()
        with patch.object(client.subprocess, "run") as start:
            start.return_value.returncode = 0
            for mode in ("dash", "movement"):
                self.profile.play_local(self.game, self.root, **{mode: path}, run_speed=True)
                command = start.call_args.args[0]
                self.assertEqual(command.count("--legacy-run"), 1)
                self.assertEqual(command[command.index("--legacy-run")+1], "yes")
                self.assertEqual(command[command.index("--legacy-"+mode)+1], str(path.resolve()))
                self.profile.play_local(self.game, self.root, **{mode: path})
                self.assertNotIn("--legacy-run", start.call_args.args[0])
            start.reset_mock()
            for invalid in (dict(run_speed=True), dict(run_speed=1, dash=path)):
                with self.assertRaises(Unavailable):
                    self.profile.play_local(self.game, self.root, **invalid)
            for task in ("save", "boot", "connect", "session"):
                with self.assertRaises(Unavailable):
                    run_action(self.profile, task, self.game, (), False, dash=path, run_speed=True)
            start.assert_not_called()

    def test_combined_movement_and_neutral_air_are_local_only(self):
        from launcher.window import LANDING
        values = {v for v in LANDING.values() if v and v != "all"}
        self.assertEqual(values, set(client.NEUTRAL_LANDING))
        path = self.root / "private table.txt"
        path.write_bytes(b"local reference")
        self.player.touch()
        cli = ["launcher", "--play-local", "game.wua"]
        move = ["--legacy-movement", str(path)]
        seat = ["--legacy-neutral-landing", "manual,auto"]
        with patch.object(Profile, "play_local") as play, patch("builtins.print"):
            with patch.object(sys, "argv", [*cli, *move, *seat]):
                client.main()
            play.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=None,
                                         movement=path, neutral_landing="manual,auto", jump_windows="0,0")
            run_action(self.profile, "local", "game.wua", (), False,
                       movement=str(path), neutral_landing="auto,manual")
            play.assert_called_with(Path("game.wua"), movement=path, neutral_landing="auto,manual")
            play.reset_mock()
            for args in ([*cli, *move, *move], [*cli, *seat, *seat], [*cli, *move, "--legacy-dash", str(path)],
                         [*cli, *seat, "--legacy-auto-landing", "yes"], [*cli, "--legacy-neutral-landing", "auto"],
                         [*cli, *move, "--profile", "vanilla"], [*cli, *seat, "--profile", "vanilla"],
                         ["launcher", "--session", "127.0.0.1:51420", *move], ["launcher", "--rollback-check", *seat]):
                with patch.object(sys, "argv", args), patch.object(sys, "stderr"), self.assertRaises(SystemExit) as exc:
                    client.main()
                self.assertEqual(exc.exception.code, 2)
            for task in ("boot", "session", "rollback", "save", "connect"):
                for opts in (dict(movement=path), dict(neutral_landing="auto,auto")):
                    with self.assertRaises(Unavailable):
                        run_action(self.profile, task, "game.wua", (), False, **opts)
            play.assert_not_called()
        with patch.object(client.subprocess, "run") as play:
            play.return_value.returncode = 0
            for pair in client.NEUTRAL_LANDING:
                self.profile.play_local(self.game, self.root, neutral_landing=pair, movement=path)
                command = play.call_args.args[0]
                self.assertEqual(command[command.index("--legacy-neutral-landing")+1], pair)
                self.assertEqual(command[command.index("--legacy-movement")+1], str(path.resolve()))
                self.assertNotIn("--legacy-dash", command)
                self.assertNotIn("--legacy-auto-landing", command)
            for profile in (self.profile, self.stock):
                profile.play_local(self.game, self.root)
                self.assertNotIn("--legacy-movement", play.call_args.args[0])
                self.assertNotIn("--legacy-neutral-landing", play.call_args.args[0])
            play.reset_mock()
            for profile, options in ((self.profile, dict(movement=path, dash=path)),
                                     (self.profile, dict(neutral_landing="auto,manual", auto_landing=True)),
                                     (self.profile, dict(neutral_landing="auto")),
                                     (self.profile, dict(movement=self.root)),
                                     (self.stock, dict(movement=path)), (self.stock, dict(neutral_landing="auto,auto"))):
                with self.assertRaises(Unavailable):
                    profile.play_local(self.game, self.root, **options)
            play.assert_not_called()

    def test_cpp_menu_save_to_native_jump_filter(self):
        compiler = shutil.which("clang++") or shutil.which("g++")
        if not compiler:
            self.skipTest("C++20 compiler required for menu and jump filter test")
        source = Path(__file__).with_name("tag_pilot.cpp").resolve()
        extra = dict(creationflags=client.FLAGS, stdin=subprocess.DEVNULL, check=True, timeout=60)
        subprocess.run([compiler, "-std=c++20", "-ffp-contract=off", "-I", str(client.ROOT / "runtime/ppc"),
                        str(source), "-o", str(self.player)], cwd=self.root, **extra)
        self.profile.prepare()
        subprocess.run([str(self.player), "save-menu", "."], cwd=self.profile.directory, **extra)
        for pair, masks in (("x,y", "4,8"), ("y,x", "8,4"), ("y,y", "8,8"), ("x,x", "4,4")):
            report = self.profile.play_local(self.game, self.root, jump_tags=("Left/Tag", "Right Tag"),
                                             jump_buttons=pair)
            name = report.split("Report in ")[-1].removesuffix(".")
            actual = (self.profile.directory / "reports" / name / "play.txt").read_text().strip()
            self.assertEqual(actual, masks + " 3,9 -> 0,1")
        for tags, override, expected in (
            (("Left/Tag", "Right Tag"), None, "3,9 -> 0,1"),
            (("Right Tag", "Left/Tag"), None, "9,3 -> 1,0"),
            (("", "Right Tag"), None, "0,9 -> 0,1"),
            (("Left/Tag", "Right Tag"), "5,5", "5,5 -> 1,1"),
        ):
            report = self.profile.play_local(self.game, self.root, jump_tags=tags, jump_windows=override)
            name = report.split("Report in ")[-1].removesuffix(".")
            self.assertEqual((self.profile.directory / "reports" / name / "play.txt").read_text().strip(), expected)
