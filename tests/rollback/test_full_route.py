# SPDX-License-Identifier: GPL-3.0-or-later
"""Synthetic metadata only. No game, subprocess or network."""
import argparse
import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
import full_route as route


def archive(*titles):
    names = bytearray()
    tree = bytearray(struct.pack(">4I",0x7fffffff,1,len(titles),0))
    for title in titles:
        tree.extend(struct.pack(">4I",len(names),0,0,0))
        names.extend(bytes([len(title)])+title)
    tail = bytearray(144)
    struct.pack_into(">4Q",tail,32,0,len(names),len(names),len(tree))
    struct.pack_into(">QII",tail,128,len(names)+len(tree)+144,0x61bf3a01,0x169f52d6)
    return names+tree+tail


class RouteTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name).resolve()
        root_patch = patch.object(route,"ROOT",root)
        root_patch.start()
        self.addCleanup(root_patch.stop)
        self.root = root
        self.game = root/"test game.wua"
        self.game.write_bytes(archive(b"0005000010144f00_v16",b"0005000e10144f00_v304"))
        p = root/"private"
        p.mkdir()
        ext = ".exe" if route.sys.platform=="win32" else ""
        (p/"bin").mkdir()
        for name in ("headless","rollback_trial","correction_cost"):
            (p/"bin"/(name+ext)).write_bytes(b"dummy")
        for name in ("image","proof"):
            (p/name).write_bytes(b"test"+name.encode())
        self.script = p/"input"
        self.script.write_text("s4 input script 1\n20 1 pro a 0 0 0 0 0 0\n21 2 gamepad x 0 0 0 0 0 0\n")
        self.args = argparse.Namespace(game=str(self.game),image="private/image",script="private/input",
            bin_dir="private/bin",review="private/review.json",out="private/new")
        self.review = dict(first=20,last=10025,sweepFirst=21,stride=23,completeBase=True,playable=True,
            players=2,proof="private/proof",script_sha256=route.digest(self.script),image_sha256=route.digest(p/"image"))

    def plan(self,**changes):
        (self.root/self.args.review).write_text(json.dumps({**self.review,**changes}))
        return route.plan(self.args)

    def test_commands(self):
        result = self.plan()
        self.assertFalse(result["task7_accepted"])
        v,c,a = result["commands"]
        self.assertEqual(v["argv"][-6:-2],["--from-frame","20","--frames","10000"])
        self.assertEqual(c["argv"][3:],["21","3","23","5",str(self.game),"--match-sweep"])
        self.assertEqual(a["argv"][2],c["stdout"])
        self.assertEqual(a["argv"][4:],["21","3","23","5","--match-sweep"])
        self.assertNotIn("--probe",json.dumps(result))
        self.assertFalse((self.root/self.args.out).exists())

    def test_missing_proof_and_bounds(self):
        for bad in [dict(first=False),dict(first=-1),dict(last=10024),dict(stride=22),dict(sweepFirst=9973),
                    dict(players=1),dict(playable=False),dict(completeBase=False),dict(proof="private/input"),
                    dict(proof="private/../test game.wua"),dict(proof="outside"),dict(image_sha256="changed")]:
            with self.subTest(bad=bad),self.assertRaises(ValueError):
                self.plan(**bad)
        self.args.out="private/bin"
        with self.assertRaises(ValueError):
            self.plan()

    def test_short_window_must_be_explicit_and_cover_last_lookahead(self):
        with self.assertRaises(ValueError):
            self.plan(last=74)
        self.args.diagnostic = True
        self.assertTrue(self.plan(last=74)["short_diagnostic"])
        with self.assertRaises(ValueError):
            self.plan(last=73)

    def test_private_execution_and_bad_sweep(self):
        output = self.root / self.args.out
        self.plan()
        report = dict(scope="external-unverified", archive_supplied=True, depth=7,
                      straight_processes=2, differences=0, confirmed=10000,
                      replayed_endpoints=10000, headless={"revision":"abc"},
                      changed_draws=12, load_plus_seven_ms={"max":30})
        summary = dict(partial=False, instrumented=False, revision_identified=True,
                       cross_revision=False, revision="abc", samples=60, compared_points=480,
                       changed=60, load_plus_seven_ms={"max":20})

        def run(argv, **options):
            self.assertTrue(options["check"])
            self.assertNotIn("shell",options)
            if "--evidence" in argv:
                output.mkdir()
                (output/"result.json").write_text(json.dumps(report))
            elif argv[1].endswith("correction_cost.py"):
                options["stdout"].write(json.dumps(summary).encode())
            else:
                options["stdout"].write(b"local")

        with patch.object(route.subprocess,"run",side_effect=run) as launched:
            result = route.execute(self.args)
            self.assertEqual(launched.call_count,3)
            self.assertFalse(result["task7_accepted"])
            self.assertEqual(result["trial_ms"]["max"],30)
            self.assertNotIn(str(self.root),json.dumps(result))
            self.args.out = "private/mismatch"
            output = self.root / self.args.out
            summary["revision"] = "other"
            with self.assertRaisesRegex(ValueError,"incomplete sweep"):
                route.execute(self.args)
            self.args.out = "private/short"
            output = self.root / self.args.out
            report["confirmed"] = 9999
            with self.assertRaisesRegex(ValueError,"incomplete trial"):
                route.execute(self.args)
            self.assertEqual(launched.call_count,7)

    def test_title_guards(self):
        for raw in [b"garbage",archive(b"0005000e10144f00_v304"),
                    archive(b"0005000010144f00_v16",b"0005000e10144f00_v300")]:
            self.game.write_bytes(raw)
            with self.assertRaises(ValueError):
                self.plan()
        self.args.game=str(self.root)
        with patch.object(route.base_readiness,"inspect",return_value={"route":"partial_probe_only"}):
            with self.assertRaises(ValueError):
                self.plan()
        with patch.object(route.base_readiness,"inspect",return_value={"route":"layout_candidate"}):
            self.assertIn("unverified",self.plan()["layout"])

    def test_preview_and_changed_script(self):
        with patch.object(route.verify,"preview_records",return_value=["preview"]):
            with self.assertRaises(ValueError):
                self.plan()
        self.script.write_text(self.script.read_text()+"# changed\n")
        with self.assertRaises(ValueError):
            self.plan()


if __name__ == "__main__":
    unittest.main()
