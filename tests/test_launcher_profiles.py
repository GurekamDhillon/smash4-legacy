"""Launcher contracts. No graphical session, network, game assets or persistent profiles."""
from pathlib import Path
import json
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher import client
from launcher.client import Profile, Unavailable, address


class LauncherTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.store = Path(tmp.name)
        self.legacy = Profile(storage=self.store)
        self.stock = Profile("vanilla", self.store)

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

    def test_native_saves_and_no_overlays(self):
        target = self.store / "build/game" / ("headless" + client.EXT)
        target.parent.mkdir(parents=True)
        target.touch()
        image = self.store / "generated/image.bin"
        image.parent.mkdir()
        image.touch()
        title = self.store / "sample.wua"
        title.touch()
        for p in (self.legacy, self.stock):
            def fake(args, cwd, **kw):
                self.assertEqual(args[args.index("--saves")+1], (p.directory/"saves").resolve())
                self.assertTrue(cwd.is_relative_to(p.directory))
                self.assertNotIn("--probe-update-only",args)
                self.assertNotIn("--mod",args)
                (cwd/"frames.txt").write_text("fixture")
            with patch.object(client, "run", fake):
                self.assertIn("No graphics",p.boot(title,self.store))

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
