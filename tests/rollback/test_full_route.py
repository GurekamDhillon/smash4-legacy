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
        n = len(title)
        names.extend(bytes([n]) if n < 128 else bytes([128 | (n & 127), n >> 7]))
        names.extend(title)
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
        self.script.write_text("s4 input script 1\n19 2 gamepad none 0 0 0 0 0 0\n"
                               "20 1 pro a 0 0 0 0 0 0\n21 2 gamepad x 0 0 0 0 0 0\n")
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
        self.assertEqual(a["argv"][4:],["21","3","23","5","--match-sweep","--straight-reference"])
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

    def test_failed_verifier_cannot_feed_sweep(self):
        # A digest fallback makes the native trial exit before its summary.
        self.plan()
        failure = route.subprocess.CalledProcessError(1, ["verify.py"], stderr=b"field=digest-fallback")
        with patch.object(route.subprocess, "run", side_effect=failure) as launch:
            with self.assertRaises(route.subprocess.CalledProcessError):
                route.execute(self.args)
        launch.assert_called_once()
        self.assertIn("--evidence", launch.call_args.args[0])
        self.assertTrue(launch.call_args.kwargs["check"])

    def test_experimental_heap_stops_before_verifier_and_sweep(self):
        self.plan()
        with patch.dict(route.verify.os.environ, S4_HEAP_INDEX="1"), patch.object(route.subprocess, "run") as launch:
            with self.assertRaisesRegex(route.verify.Failed, "S4_HEAP_INDEX=1"):
                route.execute(self.args)
            launch.assert_not_called()
            self.assertFalse((self.root/self.args.out).exists())

    def windows(self, ports):
        active = {p:dict(samples=4, distinct_starts=1, at_or_over_12=0,
                         steps_alone_at_or_over_12=0, private=str(self.root)) for p in ports}
        changed = 4*len(active)
        return [dict(start=i, samples=10, changed=changed, inert=10-changed,
                     responsive_by_port=active) for i in (21,28,31,36,44,67)]

    def test_port_response_counts(self):
        def check(rows, changed=24, misses=0):
            return route.port_responses(dict(by_start=rows, changed=changed, inert=60-changed,
                                             load_plus_seven_ms=dict(at_or_over_12=misses)))
        rows = self.windows(["2"])
        self.assertEqual(check(rows)["1"]["samples"],0)
        self.assertEqual(check(rows)["2"]["samples"],24)
        self.assertEqual(check(self.windows([]),0)["2"]["samples"],0)
        for bad in [rows[1:], rows[:5]+rows[:1], self.windows(["3"]), [None]*6]:
            with self.assertRaises(ValueError):
                check(bad)
        with self.assertRaises(ValueError):
            check(rows, changed=25)
        with self.assertRaises(ValueError):
            check(rows, misses=37)
        for bad in (dict(samples=6),dict(distinct_starts=True),dict(at_or_over_12=-1),
                    dict(steps_alone_at_or_over_12=1),dict(at_or_over_12=1)):
            with patch.dict(rows[0]["responsive_by_port"]["2"],bad), self.assertRaises(ValueError):
                check(rows)

    def test_private_execution_and_bad_sweep(self):
        output = self.root / self.args.out
        self.plan()
        report = dict(scope="external-unverified", archive_supplied=True, depth=7, heap_index=False,
                      task7_accepted=False, first_confirmed=20, last_confirmed=10019,
                      straight_processes=2, differences=0, confirmed=10000,
                      replayed_endpoints=10000, headless={"revision":"abc","build":"clang config=Release"},
                      changed_draws=12, load_plus_seven_ms=dict(samples=10000,p50=2,p95=5,p99=8,
                                                               max=30,at_or_over_12=1,private=str(self.root)))
        def times(maximum, misses):
            return dict(samples=60, min=1, p50=6, p95=9, p99=maximum, max=maximum,
                        at_or_over_12=misses, private=str(self.root))
        summary = dict(reference_kind="straight-no-restores", partial=False, instrumented=False, revision_identified=True,
                       cross_revision=False, revision="abc", build="clang config=Release",
                       samples=60, compared_points=480, changed=48, inert=12,
                       by_start=self.windows(["1","2"]),
                       load_plus_seven_ms=times(11,0), phase_ms={"seven":times(12,1),"full":times(15,2)})

        def run(argv, **options):
            self.assertTrue(options["check"])
            self.assertNotEqual(options["env"].get("S4_HEAP_INDEX"), "1")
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
            self.assertIs(result["heap_index"],False)
            self.assertFalse(result["task7_accepted"])
            self.assertEqual(result["trial_ms"]["max"],30)
            self.assertEqual(result["reference_kind"],"straight-no-restores")
            self.assertEqual((result["responsive_sweep"],result["inert_sweep"]),(48,12))
            self.assertTrue(result["both_players_responsive"])
            self.assertEqual(result["responsive_by_port"]["1"]["samples"],24)
            self.assertEqual(result["sweep_ms"]["at_or_over_12"],0)
            self.assertEqual(result["phase_ms"]["seven"]["at_or_over_12"],1)
            self.assertEqual(result["phase_ms"]["full"]["at_or_over_12"],2)
            self.assertNotIn(str(self.root),json.dumps(result))
            for field, bad, reason in (("revision","other","incomplete sweep"),
                                       ("build","clang config=Debug","incomplete sweep"),
                                       ("inert",11,"responsiveness"),
                                       ("phase_ms",{"seven":times(13,1),"full":times(11,0)},"inconsistent sweep phases")):
                self.args.out = "private/mismatch-"+field
                output = self.root / self.args.out
                with patch.dict(summary,{field:bad}), self.assertRaisesRegex(ValueError,reason):
                    route.execute(self.args)
            self.args.out = "private/short"
            output = self.root / self.args.out
            report["confirmed"] = 9999
            with self.assertRaisesRegex(ValueError,"incomplete trial"):
                route.execute(self.args)
            self.assertEqual(launched.call_count,16)
            self.args.out = "private/one-responsive"
            output = self.root / self.args.out
            report["confirmed"] = 10000
            with patch.dict(summary, changed=24, inert=36, by_start=self.windows(["1"])):
                single = route.execute(self.args)
                self.assertFalse(single["both_players_responsive"])
                self.assertFalse(single["task7_accepted"])
                self.assertEqual(single["responsive_by_port"]["2"]["samples"],0)
            for n, bad in enumerate((dict(heap_index=True), dict(heap_index=0),
                                     dict(changed_draws=0), dict(changed_draws=True),
                                     dict(changed_draws=10001), dict(load_plus_seven_ms=times(11,0)),
                                     dict(load_plus_seven_ms={"max":1}),
                                     dict(load_plus_seven_ms={**report["load_plus_seven_ms"], "at_or_over_12":0}))):
                self.args.out = f"private/bad-trial-{n}"
                output = self.root / self.args.out
                with patch.dict(report, confirmed=10000, **bad), self.assertRaisesRegex(ValueError, "trial"):
                    route.execute(self.args)
                self.assertEqual(launched.call_count, 20+n)

    def test_separate_proof_cannot_alias_input(self):
        proof = self.root/"private/alias"
        try:
            proof.hardlink_to(self.script)
        except OSError:
            self.skipTest("filesystem lacks hard links")
        with self.assertRaisesRegex(ValueError,"separate local evidence"):
            self.plan(proof="private/alias")

    def test_actual_straight_shape_and_sweep(self):
        # The real headless footer has only 'complete' when --check-restore
        # is absent. Exercise both parsers without compiling or running a title.
        import correction_cost as cost
        out = self.root/"private"
        a, b = [out/f"straight-{i}.txt" for i in range(2)]
        start, last = 20, 74
        n = last-start+1-6
        rows = [f"{i} {i+1}"+" 0000000000000000"*4 for i in range(start,last+1)]
        trace = ["s4 frame log 1", "revision aabbcc0", "build clang", "platform windows",
                 "start_memory 0000000000000001","script 0000000000000002","start_time 0",
                 f"from {start}",f"frames {last+1}","system_functions_missing 0",
                 "frame pictures memory threads drawn heard", *rows,"complete"]
        def save(path, lines):
            path.write_bytes(("\r\n".join(lines)+"\r\n").encode("ascii"))
        save(a,trace)
        save(b,trace)
        report = dict(scope="external-unverified", archive_supplied=True, task7_accepted=False, heap_index=False,
                      straight_processes=2, straight_rows_each=len(rows), first_confirmed=start,
                      last_confirmed=start+n-1,headless=route.verify.read_trace(a,start,last+1,0)[0],
                      **route.verify.parse_trial(
                          f"confirmed={n} depth=7 endpoints={n} predicted={n*7} divergent_draws=2 differences=0\n"
                          f"load_plus_seven_ms n={n} p50=1.0 p95=2.0 p99=3.0 max=3.0 at_or_over_12=0",n))
        receipt = out/"result.json"
        receipt.write_text(json.dumps(report))
        sweep = ["match sweep 2 0000000000000001 0000000000000002 build clang"]
        for i in (21,28,31,36,44,67):
            sweep.append("correction diagnostic revision=aabbcc0 mode=WATCH slices=0 ns"+
                         (" prediction=held" if i==31 else ""))
            sweep.extend("reference "+r for r in rows[i-start:i-start+8])
            for rep in range(1,6):
                for side in (1,2):
                    sweep.append(f"cost {i} {side} {rep} 1 100 100 100 100 410 505 26 20 7")
            sweep.append("complete diagnostic only")
        sweep.append("complete match sweep diagnostic only")
        def read(lines, straight=True):
            return cost.analyze_sweep(sweep,lines,21,3,23,5,straight_reference=straight)
        parsed = cost.verified_straight(a)
        self.assertEqual(parsed,trace)
        result = read(parsed)
        self.assertEqual(result["reference_kind"],"straight-no-restores")
        self.assertEqual(result["build"],"clang")
        header = sweep[0]
        for bad in (header.replace("clang","other"), header.replace("clang","unknown"),
                    header.replace("sweep 2 ","sweep 1 ").removesuffix(" build clang")):
            sweep[0] = bad
            with self.assertRaisesRegex(ValueError,"sweep build"):
                read(parsed)
        sweep[0] = header
        self.assertEqual((result["samples"],result["compared_points"]),(60,480))
        self.assertEqual(route.port_responses(result)["2"]["samples"],30)
        import contextlib
        import io
        import runpy
        log = out/"sweep.txt"
        save(log,sweep)
        argv = [cost.__file__,str(log),str(a),"21","3","23","5","--match-sweep","--straight-reference"]
        output = io.StringIO()
        with patch.object(route.sys,"argv",argv), contextlib.redirect_stdout(output):
            runpy.run_path(cost.__file__,run_name="__main__")
        self.assertEqual(json.loads(output.getvalue()),result)
        with self.assertRaisesRegex(ValueError,"reference restore failure"):
            read(trace,False)
        for marker in ("restores 1 different 0","restores 1 different 1","restor"):
            modified = trace[:-1]+[marker,"complete"]
            save(a,modified)
            with self.assertRaises(ValueError):
                cost.verified_straight(a)
            with self.assertRaises(ValueError):
                read(modified)
        save(a,trace)
        save(b,trace[:-2]+[trace[-2][:-1]+"1","complete"])
        with self.assertRaises(ValueError):
            cost.verified_straight(a)
        save(b,trace)
        receipt.write_text(json.dumps({k:v for k,v in report.items() if k != "heap_index"}))
        with self.assertRaises(ValueError):
            cost.verified_straight(a)
        for changes in (dict(heap_index=True),dict(heap_index=0),
                        dict(confirmed=42),dict(scope="synthetic"),dict(differences=1),
                        dict(differences=False),dict(changed_draws=True),dict(straight_processes=2.0),
                        dict(archive_supplied=False),dict(headless={}),dict(diagnostic="preview")):
            receipt.write_text(json.dumps({**report,**changes}))
            with self.assertRaises(ValueError):
                cost.verified_straight(a)

    def test_wua_long_names_and_unrelated_entries(self):
        for n in (127, 128, 255, 256, 32767):
            raw = archive(b"0005000010144F00_v0", b"x"*n, b"0005000E10144F00_v304")
            self.game.write_bytes(raw)
            self.assertIn("unverified", self.plan()["layout"])

    def test_wua_table_and_name_bounds(self):
        raw = archive(b"0005000010144f00_v16", b"0005000e10144f00_v304", b"")
        tree = struct.unpack_from(">Q", raw, len(raw)-144+48)[0]
        for label, offset, fmt, value in (
                ("record table", len(raw)-144+16, ">Q", len(raw)+1),
                ("root name", tree, ">I", tree),
                ("file name", tree+48, ">I", 0x80000000 | tree),
                ("truncated prefix", tree-1, ">B", 128),
                ("truncated payload", tree-1, ">B", 3)):
            with self.subTest(label=label):
                damaged = raw.copy()
                struct.pack_into(fmt, damaged, offset, value)
                self.game.write_bytes(damaged)
                with self.assertRaises(ValueError):
                    self.plan()

    def test_last_pad_on_each_tick_wins(self):
        def sample(extra):
            self.script.write_text(original + extra)
            return self.plan(script_sha256=route.digest(self.script))
        original = self.script.read_text()
        unplug = "21 2 none none 0 0 0 0 0 0\n"
        with self.assertRaisesRegex(ValueError, "both players"):
            sample(unplug)
        with self.assertRaisesRegex(ValueError, "both players"):
            sample(unplug.replace("21 2 ", "21 +02 "))
        self.assertFalse(sample(unplug + "21 2 pro x 0 0 0 0 0 0\n")["task7_accepted"])
        with self.assertRaisesRegex(ValueError, "out-of-order"):
            sample("20 2 pro x 0 0 0 0 0 0\n")
        for buttons, axes in (("z", "0 0"), ("a++x", "0 0"), ("a", "0 -1"),
                              ("b", "101 0"), ("x", "-1.0 0"), ("x", "1_0 0")):
            with self.assertRaisesRegex(ValueError, "invalid script"):
                sample(f"21 2 pro {buttons} 0 0 0 {axes} 0\n")
        self.assertFalse(sample("21 2 pro a+x -100 100 0 +05 0 100\n")["task7_accepted"])

    def test_both_seats_active_before_lookahead_and_connected_through_it(self):
        original = self.script.read_text()
        def run(text):
            self.script.write_text(text)
            return self.plan(script_sha256=route.digest(self.script))
        neutral = "21 +02 gamepad none +00 -0 0 0 0 0\n"
        for bad in (original + neutral, original.replace("gamepad x", "gamepad plus+home"),
                    original.replace("pro a", "pro none"), original.replace("21 2", "10020 2"),
                    original.replace("19 2", "21 2").replace("20 1", "21 1"),
                    original + "10025 1 none none 0 0 0 0 0 0\n"):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, "both players"):
                run(bad)
        # Last confirmed tick counts. An unplug after the lookahead is irrelevant.
        for sample in ("gamepad none -70 0 0 0 0 0", "gamecube none 0 0 0 0 0 60"):
            run(original + neutral + f"10019 2 {sample}\n10026 1 none none 0 0 0 0 0 0\n")

    def test_reader_visible_samples(self):
        original = self.script.read_text()
        def run(text):
            self.script.write_text(text)
            return self.plan(script_sha256=route.digest(self.script))
        # Slot 2 carries a GamePad over from preroll. Only a final assignment
        # at the same tick can avert a hidden pad on that first reviewed tick.
        conflict = original.replace("20 1 pro", "20 1 gamepad")
        for bad in (conflict, original + "10025 1 gamepad a 0 0 0 0 0 0\n"):
            with self.assertRaisesRegex(ValueError, "one GamePad"):
                run(bad)
        run(conflict.replace("21 2", "20 1 pro a 0 0 0 0 0 0\n21 2"))
        for sample in ("gamepad none 0 0 0 0 100 0", "pro none 0 0 0 0 0 90",
                       "gamecube zl+sl+sr 0 0 0 0 0 0", "gamecube none 0 0 -1 1 0 0"):
            with self.subTest(sample=sample), self.assertRaisesRegex(ValueError, "both players active"):
                run(original + f"21 2 {sample}\n")
        for sample in ("gamecube none 0 0 -2 0 0 0", "gamecube zr 0 0 0 0 0 0",
                       "gamecube none 1 0 0 0 0 0", "pro zl 0 0 0 0 0 0"):
            run(original + f"21 2 {sample}\n")

    def test_runtime_script_shape(self):
        original = self.script.read_text()
        for bad in ("\ufeff"+original, original.replace("script 1", "script 2"),
                    original.rstrip() + " 0\n", original.rstrip()[:-1] + "\n"):
            self.script.write_text(bad,encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "invalid script"):
                self.plan(script_sha256=route.digest(self.script))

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
