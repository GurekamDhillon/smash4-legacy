"""Launcher contracts. No graphical session, network, game assets or persistent profiles."""
from pathlib import Path
import json
import hashlib
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(1, str(Path(__file__).resolve().parent))
from launcher import client
from launcher.client import Profile, Unavailable, address
from launcher.window import run_action
from test_outfit_mount import staging


class LauncherTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        # Windows can return an 8.3 alias for TEMP. Use the real directory
        # before creating the fixture, keeping diagnostic path checks strict.
        self.store = Path(tmp.name).resolve(strict=True)
        self.legacy = Profile(storage=self.store)
        self.stock = Profile("vanilla", self.store)

    def test_window_actions_persist_only_on_explicit_save(self):
        args = ("52420", "127.0.0.1:52421", 0, "a" * 64)
        for profile in (self.legacy, self.stock):
            with self.subTest(mode=profile.mode):
                with self.assertRaises(Unavailable):
                    run_action(profile, "boot", str(self.store / "absent"), args, False)
                self.assertFalse(profile.directory.exists())
                run_action(profile, "save", "working", args, False)
                path = profile.directory / "settings.json"
                before = path.read_bytes()
                self.assertEqual(profile.settings(), {"game": "working", "port": 52420})
                self.assertNotIn(args[3].encode(), before)
                changed = ("52422", *args[1:])
                with self.assertRaises(Unavailable):
                    run_action(profile, "boot", str(self.store / "absent"), changed, False)
                for task in ("connect", "session", "rollback"):
                    with patch.object(Profile, task, return_value="done") as check:
                        self.assertEqual(run_action(profile, task, "changed", changed, True), "done")
                        if task == "session":
                            check.assert_called_once_with(*changed, synthetic_pads=True)
                        elif task == "connect":
                            check.assert_called_once_with(*changed)
                        else:
                            check.assert_called_once_with()
                self.assertEqual(path.read_bytes(), before)

    def test_offline_action_uses_selected_profile(self):
        for profile in (self.legacy, self.stock):
            with patch.object(Profile, "play_local", autospec=True) as local:
                self.assertIn("Select", run_action(profile, "local", "", (), False))
                local.assert_not_called()
                run_action(profile, "local", "select.wua", (), False)
                local.assert_called_once_with(profile, Path("select.wua"))
        with patch.object(Profile, "play_local") as local, patch("builtins.print"), \
                patch.object(sys, "argv", ["launcher", "--play-local", "game.wua",
                                          "--profile", "vanilla", "--gc-pads", "ports.txt"]):
            client.main()
            local.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=Path("ports.txt"))
        for argv in (["--play-local", "game.wua", "--legacy-outfits", "pack", "--profile", "vanilla"],
                     ["--play-local", "game.wua", "--rollback-check"],
                     ["--play-local", "game.wua", "--profile", "legacy", "--profile", "vanilla"],
                     ["--gc-pads", "ports.txt", "--boot-check", "game.wua"]):
            with patch.object(sys, "argv", ["launcher", *argv]), patch.object(sys, "stderr"), \
                    self.assertRaises(SystemExit) as err:
                client.main()
            self.assertEqual(err.exception.code, 2)

    def test_landing_override_is_local_and_legacy_only(self):
        with patch.object(Profile, "play_local") as local, patch("builtins.print"), \
                patch.object(sys, "argv", ["launcher", "--play-local", "game.wua",
                                          "--legacy-jump-window", "0,10"]):
            client.main()
            local.assert_called_once_with(Path("game.wua"), outfits=None, gc_pads=None,
                                          jump_windows="0,10", auto_landing=True)
            local.reset_mock()
            run_action(self.legacy, "local", "game.wua", (), False, "7,2")
            local.assert_called_once_with(Path("game.wua"), jump_windows="7,2")
        for args in (["--play-local", "game.wua", "--profile", "vanilla"],
                     ["--boot-check", "game.wua"], ["--rollback-check"],
                     ["--play-local", "game.wua", "--legacy-jump-window", "0,0"]):
            with patch.object(sys, "argv", ["launcher", *args, "--legacy-jump-window", "0,10"]), \
                    patch.object(sys, "stderr"), self.assertRaises(SystemExit) as err:
                client.main()
            self.assertEqual(err.exception.code, 2)
        title = self.store / "sample.wua"
        for bad in ("0,11", "01,0", "1,２", "1,1,1", "2,", "9,+1", "", 2):
            with self.assertRaisesRegex(Unavailable, "Legacy landing jump"):
                self.legacy.play_local(title, self.store, jump_windows=bad)
        with self.assertRaisesRegex(Unavailable, "Legacy landing jump"):
            self.stock.play_local(title, self.store, jump_windows="1,1")
        title.touch()
        for file in ("generated/image.bin", "build/game/play" + client.EXT):
            path = self.store / file
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        with patch.object(client.subprocess, "run") as launch:
            launch.return_value.returncode = 0
            self.legacy.play_local(title, self.store, jump_windows="5,7")
            command = launch.call_args.args[0]
            self.assertEqual(command[command.index("--legacy-jump-window")+1], "5,7")
            self.stock.play_local(title, self.store)
            self.assertNotIn("--legacy-jump-window", launch.call_args.args[0])

    def test_offline_player_separates_profiles_and_cleans_overlay(self):
        from types import SimpleNamespace
        title = self.store / "title with spaces.wua"
        title.touch()
        image = self.store / "generated/image.bin"
        program = self.store / "build/game" / ("play" + client.EXT)
        card = program.with_name("play-card" + client.EXT)
        pads = self.store / "gc ports.txt"
        pads.touch()
        stage = self.store / "outfits"
        staging(stage)
        packs = []
        calls = []
        def play(command, **kw):
            mode = command[command.index("--profile")+1]
            directory = (self.store / mode).resolve()
            self.assertEqual(command[0], str(program.resolve()))
            self.assertEqual(command[command.index("--image")+1], str(image.resolve()))
            self.assertEqual(command[command.index("--game")+1], str(title.resolve()))
            self.assertEqual(command[command.index("--saves")+1], str(directory / "saves"))
            self.assertTrue(kw["cwd"].resolve().is_relative_to(directory / "reports"))
            self.assertEqual(Path(kw["env"]["S4_PIPELINES"]), directory / "pipelines.bin")
            self.assertEqual([k for k in kw["env"] if k.upper().startswith("S4_")], ["S4_PIPELINES"])
            self.assertFalse(kw["shell"])
            self.assertNotIn("--frames", command)
            if mode == "legacy":
                pack = Path(command[command.index("--legacy-outfits")+1])
                self.assertEqual(pack.read_bytes()[:8], b"S4OUTF1\n")
                self.assertEqual(command[command.index("--gc-pads")+1], str(pads.resolve()))
                packs.append(pack)
            else:
                self.assertNotIn("--legacy-outfits", command)
                self.assertNotIn("--gc-pads", command)
            calls.append(mode)
            kw["stdout"].write(b"adapter failed\n23 presents accepted\n" + b"timing data" * 50)
            return SimpleNamespace(returncode=int(len(calls) == 3))
        with patch.object(client.subprocess, "run", side_effect=play), \
                patch.dict(client.os.environ, {"S4_PIPELINES": "other.bin", "S4_FILL": "0"}):
            with self.assertRaises(Unavailable):
                self.legacy.play_local(title, self.store)
            for file in (program, image):
                file.parent.mkdir(parents=True, exist_ok=True)
                file.touch()
            with self.assertRaises(Unavailable):
                self.stock.play_local(title, self.store, outfits=stage)
            with self.assertRaises(Unavailable):
                self.legacy.play_local(title, self.store, gc_pads=self.store / "absent")
            with self.assertRaisesRegex(Unavailable, "separate"):
                self.legacy.play_local(title, self.store, outfits=self.stock.directory)
            self.assertFalse(self.legacy.directory.exists())
            self.assertEqual(calls, [])
            self.legacy.play_local(title, self.store, outfits=stage, gc_pads=pads)
            card.touch()
            self.stock.play_local(title, self.store)
            with self.assertRaisesRegex(Unavailable, "adapter failed"):
                self.legacy.play_local(title, self.store, outfits=stage, gc_pads=pads)
        self.assertEqual(calls, ["legacy", "vanilla", "legacy"])
        self.assertTrue(all(not p.exists() for p in packs))
        self.assertFalse((self.legacy.directory / "settings.json").exists())
        self.assertFalse((self.stock.directory / "settings.json").exists())

    def test_offline_player_build_layouts(self):
        title = self.store / "title.wua"
        image = self.store / "generated/image.bin"
        program = self.store / "build/game" / ("play" + client.EXT)
        card = program.with_name("play-card" + client.EXT)
        peer = self.store / "build/peers/driver" / program.name
        report = self.store / "evidence/report.txt"
        for path in (title, image, card, program, peer, report):
            path.parent.mkdir(parents=True, exist_ok=True)
        for path in (title, image, card):
            path.touch()
        with patch.object(client.subprocess, "run") as play:
            play.return_value.returncode = 0

            def check(expected):
                self.stock.play_local(title, self.store)
                command = play.call_args.args[0]
                self.assertEqual(command[0], str(expected.resolve()))
                self.assertEqual(command[command.index("--image") + 1], str(image.resolve()))

            check(card)
            peer.touch()
            check(peer)
            program.touch()
            check(program)
            success = ("Requested targets: headless, rollback_trial, correction_cost, s4_direct_title, play\n"
                       f"Player executable: build/peers/driver/{program.name}\nResult: DONE\n")
            for text in (success.replace("DONE", "NOT DONE"), success.replace(", play", ""),
                         success.replace("peers/driver", "../outside"), success + success,
                         "X" * 65536 + "\n" + success):
                report.write_text(text, encoding="utf-8")
                check(program)
            report.write_text(success, encoding="utf-8")
            check(peer)
            original = Path.is_symlink
            with patch.object(Path, "is_symlink", lambda p: p == peer.parent or original(p)):
                check(program)
            client.os.utime(report, (1, 1))
            check(program)

    def test_offline_player_refuses_redirected_peer_and_reports_startup_failure(self):
        title = self.store / "title.wua"
        peer = self.store / "build/peers/driver" / ("play" + client.EXT)
        for path in (title, self.store / "generated/image.bin", peer):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        with patch.object(client.subprocess, "run", side_effect=OSError("cannot load")) as launch:
            original = Path.is_symlink
            with patch.object(Path, "is_symlink", lambda p: p == peer.parent or original(p)):
                with self.assertRaisesRegex(Unavailable, "redirection"):
                    self.stock.play_local(title, self.store)
            launch.assert_not_called()
            with self.assertRaisesRegex(Unavailable, "Cannot start play.*cannot load"):
                self.stock.play_local(title, self.store)
            launch.assert_called_once()
        if client.os.name == "nt":
            with patch.object(client.subprocess, "run") as launch:
                for code in (0xC0000135, 0xC0000135 - 2**32):
                    launch.return_value.returncode = code
                    with self.assertRaisesRegex(Unavailable, "DLL was missing"):
                        self.stock.play_local(title, self.store)

    def test_offline_optimized_player_requires_matching_pair(self):
        title = self.store / "title.wua"
        title.touch()
        target = self.store / "optimized" / ("play" + client.EXT)
        image = self.store / "generated/image.bin"
        pair = target.with_name("pair.json")
        for path in (target, image):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(path.name.encode())
        pins = {key: hashlib.sha256(path.read_bytes()).hexdigest()
                for key, path in (("player", target), ("image", image))}
        with patch.object(client.subprocess, "run") as play:
            for invalid in (None, "{", "[]", "{}", json.dumps({**pins, "image": pins["player"]})):
                if invalid is not None:
                    pair.write_text(invalid, encoding="utf-8")
                with self.assertRaisesRegex(Unavailable, "matching image"):
                    self.stock.play_local(title, self.store)
            play.assert_not_called()
            pair.write_text(json.dumps(pins), encoding="utf-8")
            play.return_value.returncode = 0
            self.stock.play_local(title, self.store)
            self.assertEqual(play.call_args.args[0][0], str(target.resolve()))
            target.write_bytes(b"changed")
            with self.assertRaisesRegex(Unavailable, "matching image"):
                self.stock.play_local(title, self.store)
            play.assert_called_once()

    def test_default_after_stock(self):
        self.stock.configure("stock", 53000)
        self.assertEqual(Profile(storage=self.store).mode, "legacy")
        self.assertEqual(self.legacy.settings(), {})
        self.assertEqual(self.stock.settings(), {"game": "stock", "port": 53000})
        self.legacy.configure("mod", 54000)
        self.assertEqual(self.stock.settings()["game"], "stock")
        self.assertEqual(self.legacy.settings()["game"], "mod")
        self.assertNotEqual(self.stock.report("boot").parent, self.legacy.report("boot").parent)
        self.assertNotEqual((self.stock.directory / "saves").resolve(), (self.legacy.directory / "saves").resolve())
        self.assertEqual(set(json.loads((self.stock.directory / "settings.json").read_text())), {"game","port","profile"})

    def test_no_cross_profile_settings(self):
        self.stock.prepare()
        (self.stock.directory / "settings.json").write_text('{"profile":"legacy"}')
        with self.assertRaises(Unavailable):
            self.stock.settings()
        for bad in ("legacy-mod", "../vanilla", "", "default", None):
            with self.assertRaises(ValueError):
                Profile(bad, self.store)

    def test_redirected_saves(self):
        original = Path.is_symlink
        with patch.object(Path, "is_symlink", lambda p: p.name == "saves" or original(p)):
            with self.assertRaises(Unavailable):
                self.stock.prepare()

    def test_reject_endpoint(self):
        for bad in ("127.0.0.1:0", "0.0.0.0:5", "127.0.0.1:65536", "192.168.1.1:5 --extra",
                    "232.1.1.1:12", "host:5123", "255.255.255.255:12", "--profile"):
            with self.assertRaises(Unavailable):
                address(bad)

    @patch.object(client, "run")
    def test_connect_exact_profile(self, run):
        code = "1a"*32
        for endpoint,flag in (("127.0.0.1:57001","--loopback"), ("192.0.2.1:51420","--direct")):
            run.return_value = json.dumps(dict(status="acknowledged", profile="vanilla", slot=1, playable=False))
            self.stock.connect(57000, endpoint, 1, code)
            args = run.call_args.args[0]
            self.assertIn(flag, args)
            self.assertIn(endpoint, args)
            self.assertIn("vanilla", args)
            self.assertNotIn(code, str(args))
            self.assertEqual(run.call_args.kwargs["data"], (code+"\n").encode())
        with self.assertRaises(Unavailable):
            self.legacy.connect(57000, "127.0.0.1:57001", 1, code)

    @patch.object(client, "run")
    def test_no_invite_rejected(self, run):
        for bad in ("", "1"*63, "x"*64, "f"*65):
            with self.assertRaises(Unavailable):
                self.legacy.connect(51420, "127.0.0.1:51421", 0, bad)
        run.assert_not_called()

    @patch.object(client, "run")
    def test_incomplete_title_explains_missing_layer_before_launch(self, run):
        from test_base_readiness import title
        dump = self.store / "selected-dump"
        title(dump / "update-only", "update", 304)
        title(dump / "addon", "dlc", 96)
        for profile in (self.stock, self.legacy):
            with self.assertRaises(Unavailable) as error:
                profile.boot(dump, self.store)
            message = str(error.exception)
            self.assertIn("0005000010144F00", message)
            self.assertIn("content/movie/", message)
            self.assertNotIn(str(self.store), message)
            self.assertFalse(profile.directory.exists())
        run.assert_not_called()

    @patch.object(client, "run")
    def test_bad_update_media_stops_before_profile_writes(self, run):
        import hashlib
        from test_base_readiness import preflight, PROGRAM, title
        dump = self.store / "selected-dump"
        base = title(dump / "private-base", "base", 16)
        update = title(dump / "private-patch", "update", 304)
        movie = preflight.STARTUP_MEDIA[0]
        (base / movie).write_bytes(b"base media")
        (update / movie).parent.mkdir(parents=True)
        (update / movie).write_bytes(b"")
        with patch.object(preflight.check_smash4_dump, "KNOWN", hashlib.sha1(PROGRAM).hexdigest()):
            for profile in (self.stock, self.legacy):
                with self.assertRaises(Unavailable) as error:
                    profile.boot(dump, self.store)
                message = str(error.exception)
                self.assertIn("Repair the US v304 update", message)
                self.assertIn(movie, message)
                self.assertNotIn("private-patch", message)
                self.assertNotIn(str(self.store), message)
                self.assertFalse(profile.directory.exists())
        run.assert_not_called()

    @patch.object(client, "run", side_effect=Unavailable("stopped before launch"))
    def test_peer_build_fallback_and_standalone_priority(self, run):
        name = "headless" + client.EXT
        game = self.store / "sample.wua"
        image = self.store / "generated/image.bin"
        standalone = self.store / "build/game" / name
        peer = self.store / "build/peers/driver" / name
        for path in (peer, image):
            path.parent.mkdir(parents=True)
            path.touch()
        game.touch()
        for expected in (peer, standalone):
            if expected == standalone:
                standalone.parent.mkdir(parents=True)
                standalone.touch()
            for profile in (self.stock, self.legacy):
                with self.assertRaisesRegex(Unavailable, "stopped before launch"):
                    profile.boot(game, self.store)
                cmd = run.call_args.args[0]
                self.assertEqual(cmd[0], expected.resolve())
                self.assertEqual(cmd[cmd.index("--image")+1], image.resolve())
                self.assertEqual(cmd[cmd.index("--profile")+1], profile.mode)
        image.unlink()
        run.reset_mock()
        with self.assertRaisesRegex(Unavailable, "Build the native startup"):
            self.stock.boot(game, self.store)
        run.assert_not_called()

    def test_native_saves_and_no_overlays(self):
        target = self.store / "build/game" / ("headless" + client.EXT)
        target.parent.mkdir(parents=True)
        target.touch()
        image = self.store / "generated/image.bin"
        image.parent.mkdir()
        image.touch()
        title = self.store / "sample.wua"
        title.touch()
        header = ["s4 frame log 1", "revision abc", "build fixture", "platform test",
                  "start_memory 0123456789ABCDEF", "script 025373931E324CC6",
                  "start_time 0", "from 0", "frames 60", "system_functions_missing 0",
                  "frame pictures memory threads drawn heard"]
        trace = header + [f"{f} 0" + " 0123456789ABCDEF" * 4 for f in range(60)] + ["complete"]
        for p in (self.legacy, self.stock):
            def fake(args, cwd, **kw):
                self.assertEqual(args.count("--profile"), 1)
                self.assertEqual(args[args.index("--profile")+1], p.mode)
                self.assertEqual(args[args.index("--saves")+1], (p.directory/"saves").resolve())
                self.assertTrue(cwd.is_relative_to(p.directory))
                self.assertNotIn("--probe-update-only",args)
                self.assertNotIn("--mod",args)
                self.assertNotIn("--legacy-outfits", args)
                (cwd/"frames.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
            with patch.object(client, "run", fake):
                for lines in ([], trace[:-1], trace[:-2] + [trace[-3], "complete"],
                              trace[:5] + ["script 0123456789ABCDEF"] + trace[6:],
                              ["diagnostic Legacy outfit overlay", *trace],
                              trace[:9] + ["system_functions_missing 1"] + trace[10:]):
                    with self.assertRaises(Unavailable):
                        p.boot(title, self.store)
                lines = trace
                self.assertIn("No graphics",p.boot(title,self.store))

    def test_pinned_startup_does_not_replace_installed_runner(self):
        folder = self.store / "trial/build/driver"
        folder.mkdir(parents=True)
        target = folder / ("headless" + client.EXT)
        target.write_bytes(b"host")
        image = self.store / "generated/image.bin"
        image.parent.mkdir()
        image.write_bytes(b"image")
        title = self.store / "sample.wua"
        title.touch()
        host = hashlib.sha256(b"host").hexdigest()
        data = hashlib.sha512(b"image").hexdigest()
        build = client.StartupBuild("trial", "revision-a", host, data)
        with patch.object(client, "run") as start:
            for profile in (self.legacy, self.stock):
                with self.assertRaises(Unavailable):
                    profile.boot(title, self.store)
                for bad in (("../trial",host,data),("trial","0"*64,data),("trial",host,"0"*128)):
                    with self.assertRaises(Unavailable):
                        profile.boot(title, self.store, diagnostic=client.StartupBuild(
                            bad[0], "revision-a", bad[1], bad[2]))
            start.assert_not_called()

        def launch(command, cwd, **kwargs):
            self.assertEqual(command[0], target.resolve())
            self.assertEqual(command[command.index("--profile")+1], profile.mode)
            self.assertEqual(command[command.index("--saves")+1], (profile.directory / "saves").resolve())
            rows = ["s4 frame log 1", "revision " + revision, "build fixture", "platform test",
                    "start_memory 0123456789ABCDEF", "script 025373931E324CC6",
                    "start_time 0", "from 0", "frames 60", "system_functions_missing 0",
                    "frame pictures memory threads drawn heard"]
            rows.extend(f"{i} 0" + " 0123456789ABCDEF"*4 for i in range(60))
            (cwd / "frames.txt").write_text("\n".join(rows+["complete"]), encoding="ascii")
        with patch.object(client, "run", launch):
            for profile in (self.legacy, self.stock):
                revision = "revision-b"
                with self.assertRaises(Unavailable):
                    profile.boot(title, self.store, diagnostic=build)
                revision = "revision-a"
                self.assertIn("No graphics", profile.boot(title, self.store, diagnostic=build))

    def test_outfits_are_one_private_boot_only(self):
        title = self.store / "game.wua"
        title.touch()
        for path in (self.store / "build/game" / ("headless" + client.EXT), self.store / "generated/image.bin"):
            path.parent.mkdir(parents=True)
            path.touch()
        root = self.store / "staging"
        with patch.object(client, "run") as run:
            with self.assertRaisesRegex(Unavailable, "offline Legacy"):
                self.stock.boot(title, self.store, outfits=root)
            with self.assertRaisesRegex(Unavailable, "staging"):
                self.legacy.boot(title, self.store, outfits=root)
            run.assert_not_called()
        staging(root)
        folders = []
        header = ["diagnostic Legacy outfit overlay", "s4 frame log 1", "revision abc", "build fixture",
                  "platform test", "start_memory 0123456789ABCDEF", "script 025373931E324CC6",
                  "start_time 0", "from 0", "frames 60",
                  "system_functions_missing 0", "frame pictures memory threads drawn heard"]
        trace = header + [f"{f} 1" + " 0123456789ABCDEF" * 4 for f in range(60)] + ["complete"]

        def fake(args, cwd, **kw):
            self.assertEqual(args[args.index("--profile") + 1], "legacy")
            pack = args[args.index("--legacy-outfits") + 1]
            self.assertTrue(pack.is_relative_to(self.legacy.directory.resolve()))
            self.assertEqual(pack.read_bytes()[:8], b"S4OUTF1\n")
            folders.append(pack.parent)
            self.assertEqual(args[args.index("--saves") + 1], pack.parent / "saves")
            if lines is None:
                raise Unavailable("process failed")
            (cwd / "frames.txt").write_text("\n".join(lines) + "\n", encoding="ascii")

        with patch.object(client, "run", fake):
            for lines in (None, trace[1:], trace[:-1], trace[:-2] + [trace[-3], trace[-1]]):
                with self.assertRaises(Unavailable):
                    self.legacy.boot(title, self.store, outfits=root)
                self.assertFalse(folders[-1].exists())
            lines = trace
            answer = self.legacy.boot(title, self.store, outfits=root)
        self.assertIn("1 fighter", answer)
        self.assertIn("4 tables", answer)
        self.assertFalse(folders[-1].exists())
        self.assertEqual(self.legacy.settings(), {})
        self.assertFalse(self.stock.directory.exists())

    def test_outfit_cli_scope(self):
        for args in ([], ["--rollback-check"], ["--connect", "127.0.0.1:51234"], ["--session", "127.0.0.1:51234"],
                     ["--boot-check", "title", "--profile", "vanilla"]):
            with patch.object(sys, "argv", ["launcher", "--legacy-outfits", "staging", *args]), \
                    patch.object(sys, "stderr"), self.assertRaises(SystemExit) as err:
                client.main()
            self.assertEqual(err.exception.code, 2)
        with patch.object(sys, "argv", ["launcher", "--boot-check", "title", "--legacy-outfits", "staging"]), \
                patch.object(Profile, "boot") as boot, patch("builtins.print"):
            client.main()
            boot.assert_called_once_with(Path("title"), outfits=Path("staging"))

    def test_mixed_report_rejected(self):
        def fake(args, **kw):
            Path(args[args.index("--report")+1]).write_text(json.dumps(dict(
                profile="legacy",protocol="0x5304",descriptor_format=4,quick=True,
                runs=[dict(test="profile_mismatch",refused_by_both=True)])))
        with patch.object(client, "run", fake):
            with self.assertRaises(Unavailable):
                self.stock.rollback()


if __name__ == "__main__":
    unittest.main()
