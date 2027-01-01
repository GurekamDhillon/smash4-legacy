# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the correction diagnostic reader without starting any guest."""
import unittest
import correction_cost as cost


class CorrectionTests(unittest.TestCase):
    def setUp(self):
        hashes = " 0000000000000000"*4
        rows = [f"{i} {i-1}"+hashes for i in range(3000,3008)]
        self.trace = [cost.PARTIAL, "s4 frame log 1", "revision aabbcc0", "build clang", "platform windows",
                      "start_memory 0000000000000001", "script 0000000000000002", "start_time 0", "from 3000",
                      "frames 3008", "system_functions_missing 0", "frame pictures memory threads drawn heard",
                      *rows, "restores 1 different 0", "complete"]
        self.log = [cost.PARTIAL, "correction diagnostic revision=aabbcc0 mode=VERIFY slices=1 ns",
                    *["reference "+row for row in rows],
                    "cost 3000 1 1 1 100 100 100 100 410 505 26 20 7",
                    "cost 3000 2 1 1 100 100 100 100 410 505 26 20 7",
                    "slices 14 180", "bucket 2 00000000 00000000 14 180", "complete diagnostic only"]

    def read(self):
        return cost.analyze(self.log,self.trace,3000,1,8,1)

    def test_prediction_modes_are_distinguishable(self):
        self.assertEqual(self.read()["prediction"],"opposite_x")
        self.profile_log()
        self.log[1] += " prediction=held"
        self.assertEqual(self.read()["prediction"],"held")
        self.log[1] += " prediction=held"
        with self.assertRaisesRegex(ValueError,"diagnostic header"):
            self.read()

    def profile_log(self):
        self.log[1] += " steps=7"
        for port in (2, 1):
            self.log.insert(10 + port, f"steps 3000 {port} 1 " +
                            ("10 10 10 10 10 10 40 " if port == 2 else "40 10 10 10 10 10 10 ") +
                            ("0 0 0 0 0 0 0" if port == 2 else "12 13 14 15 16 17 18"))

    def test_seven_step_profile(self):
        self.profile_log()
        s = self.read()
        self.assertNotIn("restore_cycles", s)
        self.assertTrue(s["instrumented"])
        self.assertEqual(len(s["step_profile"]),7)
        last = s["step_profile"][-1]
        self.assertEqual(last["wall_ns"],dict(samples=2,p50=10,p95=40,p99=40,max=40))
        self.assertEqual(last["thread_cycles"]["samples"],1)
        self.assertEqual(last["thread_cycles"]["max"],18)
        self.assertEqual(s["seven_step_cycles"],dict(samples=1,p50=105,p95=105,p99=105,max=105))
        self.assertEqual(last["worst"],dict(frame=3006,start=3000,port=2,trial=1,ns=40,thread_cycles=None))
        self.log[1] = self.log[1].replace('slices=1','slices=0')
        del self.log[-3:-1]
        self.assertTrue(self.read()["instrumented"])
        self.log.pop(-2)
        with self.assertRaisesRegex(ValueError,"missing seven-step"):
            self.read()

    def test_first_budget_crossing(self):
        self.profile_log()
        for delay, changed, restore, steps, within in (
            (12000000, 1, 1, [0]*7, 1),
            (11999960, 1, 0, [1]+[0]*6, 1),
            (11999900, 1, 0, [0]*6+[1], 1),
            (11999899, 1, 0, [0]*7, 2),
            (12000000, 0, 0, [0]*7, 1),
        ):
            self.log[10] = f"cost 3000 1 1 {changed} {delay} 100 100 100 13000000 14000000 26 20 7"
            self.assertEqual(self.read()["responsive_first_12ms_crossing"],
                             dict(restore=restore, steps=steps, within=within))

    def test_optimistic_budget(self):
        self.profile_log()
        def measure(delays, responsive):
            for index, delay, changed in zip((10, 12), delays, responsive):
                port = 1 if index == 10 else 2
                self.log[index] = f"cost 3000 {port} 1 {changed} {delay} 100 100 100 13000000 14000000 26 20 7"
            return self.read()["responsive_12ms_budget"]
        # First port has 60 ns left. Removing the largest (40 ns) still
        # exactly hits 12 ms. The second port cannot meet the budget at all.
        self.assertEqual(measure([11999940,12000000], [1,1]), dict(
            trials=2, misses_if_largest_steps_free=[2,2,1,1,1,1,1,1],
            restore_alone_misses=1, median_step_cost_over_remaining_budget=100/60))
        self.assertEqual(measure([11999940,12000000], [0,1]), dict(
            trials=1, misses_if_largest_steps_free=[1]*8,
            restore_alone_misses=1, median_step_cost_over_remaining_budget=None))
        self.assertEqual(measure([11999940,11999939], [1,1])["misses_if_largest_steps_free"],
                         [2,1,0,0,0,0,0,0])
        self.assertEqual(measure([11999940,11999939], [0,0])["trials"], 0)

    def test_restore_cycles(self):
        self.profile_log()
        self.log[1] += " restore-cycles=1"
        self.log[11] += " 71"
        self.log[12] = self.log[12].replace("1 1 100 ", "1 1 108 ")
        self.log[13] += " 0"
        s = self.read()
        self.assertEqual(s["restore_cycles"]["samples"], 1)
        self.assertEqual(s["restore_cycles"]["p50"], 71)
        self.assertEqual(s["load_plus_seven_cycles"]["samples"], 1)
        self.assertEqual(s["load_plus_seven_cycles"]["max"], 176)
        self.assertEqual(s["worst_restore"], dict(start=3000,port=2,trial=1,ns=108,thread_cycles=None))
        self.log[13] = self.log[13][:-2] + " 92"
        self.assertEqual(self.read()["load_plus_seven_cycles"]["samples"], 1)
        self.log[13] = self.log[13][:-3] + " " + str(2**64)
        with self.assertRaisesRegex(ValueError, "invalid restore cycles"):
            self.read()
        self.log[13] = self.log[13].rsplit(" ",1)[0]
        with self.assertRaisesRegex(ValueError, "missing seven-step"):
            self.read()

    def test_slice_steps(self):
        self.profile_log()
        self.log[1] += " slice-steps=7"
        suffix = " 2 40" + " 2 20"*5 + " 2 40"
        self.log[-3] += suffix
        self.log[-2] += suffix
        rows = self.read()["slice_steps"]
        self.assertEqual([r["wall_ns"] for r in rows], [50]+[20]*5+[50])
        self.assertEqual(rows[0]["buckets"], [dict(rank=1,calls=2,ns=40)])
        self.assertEqual(sum(r["slice_ns"] for r in rows),180)
        self.assertTrue(all(r["omitted_ns"] == r["omitted_calls"] == 0 for r in rows))
        valid = self.log[:]
        for index, bad in [(1,self.log[1].replace(" steps=7","")),
                           (1,self.log[1].replace("slices=1","slices=0")),
                           (-2,self.log[-2][:-5]), (-3,self.log[-3]+" 1 1"),
                           (-3,self.log[-3].replace("2 40","2 41",1)),
                           (-2,self.log[-2].replace("2 40 2 20","2 39 2 21")),
                           (-2,self.log[-2].replace("2 40 2 20","0 40 4 20"))]:
            self.log = valid[:]
            self.log[index] = bad
            with self.assertRaises(ValueError):
                self.read()
        self.log = [line.replace("2 40 2 20","2 39 2 21") for line in valid]
        with self.assertRaisesRegex(ValueError,"per-step slice totals"):
            self.read()

    def test_reject_bad_profile(self):
        self.profile_log()
        valid = self.log[11]
        for bad in ["",valid.replace("3000 1","3000 2"),valid.replace("40 ","41 "),
                    valid.replace("40 10","50 0"),valid+" 0",valid[:-3]+" "+str(2**64)]:
            self.log[11] = bad
            with self.assertRaises(ValueError):
                self.read()
        self.log[11] = valid
        self.log[1] = self.log[1].replace(" steps=7","")
        with self.assertRaises(ValueError):
            self.read()

    def test_compares_every_endpoint(self):
        s = self.read()
        self.assertEqual((s["corrected_points"],s["changed"],s["slice_wall_percent"]),(16,2,90))
        self.assertTrue(s["partial"])
        for i in range(2,10):
            before = self.log[i]
            self.log[i] = before[:-1]+"A"
            with self.assertRaisesRegex(ValueError,"different straight"):
                self.read()
            self.log[i] = before

    def test_uninstrumented_profile(self):
        del self.log[-3:-1]
        self.log[1] = self.log[1].replace("slices=1","slices=0").replace("VERIFY","CACHED")
        self.assertFalse(self.read()["instrumented"])
        self.assertEqual(self.read()["mode"],"CACHED")

    def test_threshold_uses_integer_times(self):
        self.log[10] = self.log[10].replace("410 505", "11999999 12000000")
        self.log[11] = self.log[11].replace("410 505", "12000000 12000001")
        for mode in ("WATCH", "WATCH_VERIFY"):
            self.log[1] = f"correction diagnostic revision=aabbcc0 mode={mode} slices=1 ns"
            s = self.read()
            self.assertEqual(s["seven_ms"][0], 12.0)
            self.assertEqual(s["seven_at_or_over_12_ms"], 1)
            self.assertEqual(s["full_at_or_over_12_ms"], 2)
            self.assertEqual(s["mode"], mode)
        self.log[-1] = "FAIL frame=3008 field=digest-fallback"
        with self.assertRaises(ValueError):
            self.read()

    def test_rejects_incomplete_logs(self):
        for seq, i in [(self.trace,0),(self.log,0),(self.trace,-1),(self.log,-1),(self.log,-3),
                       (self.log,10),(self.log,11),(self.log,5),(self.trace,13)]:
            item = seq.pop(i)
            with self.assertRaises(ValueError):
                self.read()
            seq.insert(i if i>=0 else len(seq)+1+i,item)

    def test_exact_target_excludes_hash_capture_and_extra_step(self):
        self.log[10] = "cost 3000 1 1 1 2000000 3000000 9999999 7000000 22000000 80000000 26 20 7"
        self.log[11] = "cost 3000 2 1 1 1000000 1000000 11000000 5000000 19000000 20000000 26 20 7"
        s = self.read()
        self.assertEqual(s["load_plus_seven_ms"], dict(samples=2, min=11.999999, p50=11.999999,
                         p95=12.0, p99=12.0, max=12.0, at_or_over_12=1))
        self.assertEqual(s["seven_ms"], [19,20.5,22])
        self.assertEqual(s["full_ms"], [20,50,80])
        self.assertEqual(s["seven_at_or_over_12_ms"],2)
        self.assertEqual(s["full_at_or_over_12_ms"],2)
        ports = s["responsive_by_port"]
        self.assertEqual(ports["1"]["at_or_over_12"], 0)
        self.assertEqual(ports["2"]["at_or_over_12"], 1)
        self.assertEqual(ports["2"]["steps_alone_at_or_over_12"], 0)
        self.assertEqual(ports["1"]["p50"]["hash_ns"], 7000000)
        self.assertEqual(ports["2"]["worst"]["full_ns"], 20000000)

    def test_responsive_trials_keep_paired_stage_costs(self):
        self.log[1] = self.log[1].replace("slices=1","slices=0")
        self.log[10:-1] = [
            f"cost 3000 {port} {trial} {int(port == 1)} 100 100 {steps} {trial} 15000000 16000000 26 20 7"
            for trial, steps in enumerate([12000000, 2000000, 13000000], 1)
            for port in (1, 2)]
        by_port = cost.analyze(self.log, self.trace, 3000, 1, 8, 3)["responsive_by_port"]
        self.assertEqual(list(by_port), ["1"])
        p = by_port["1"]
        self.assertEqual((p["samples"], p["distinct_starts"], p["steps_alone_at_or_over_12"]), (3, 1, 2))
        self.assertEqual((p["p50"]["trial"], p["p50"]["hash_ns"]), (1, 1))
        self.assertEqual((p["worst"]["trial"], p["worst"]["hash_ns"]), (3, 3))

    def test_nearest_rank_on_paired_samples(self):
        self.log[1] = self.log[1].replace("slices=1","slices=0")
        rows = []
        # Reverse order, anti-correlated restore and step times. Adding the
        # marginal percentiles instead would give incorrect tail costs.
        for index in range(100):
            trial, slot = divmod(index,2)
            restore = (index+1)*100
            steps = (100-index)*1_000_000 - restore
            rows.append(f"cost 3000 {slot+1} {trial+1} 1 {restore} 100 {steps} 100 100001000 110000000 1 2 3")
        self.log[10:-1] = rows
        result = cost.analyze(self.log,self.trace,3000,1,8,50)["load_plus_seven_ms"]
        self.assertEqual(result,dict(samples=100,min=1,p50=50,p95=95,p99=99,max=100,at_or_over_12=89))

    def test_rejects_impossible_timing_breakdowns(self):
        row = self.log[10].split()
        for column, value in ((5, "0"), (6, "0"), (7, "0"), (8, "0"), (10, "410"),
                              (5, "-1"), (7, "nan"), (6, "1.5"),
                              (9, "399"), (10, "409"), (10, str(2**64)), (11, str(2**64))):
            with self.subTest(column=column,value=value):
                bad = row.copy()
                bad[column] = value
                self.log[10] = " ".join(bad)
                with self.assertRaises(ValueError):
                    self.read()

    def test_cross_revision_requires_opt_in(self):
        self.trace[2] = "revision abcdef1"
        with self.assertRaisesRegex(ValueError, "revisions differ"):
            self.read()
        s = cost.analyze(self.log,self.trace,3000,1,8,1,allow_cross_revision=True)
        self.assertTrue(s["cross_revision"])
        self.assertEqual(s["reference_revision"], "abcdef1")
        self.trace[2] = "wrong abcdef1"
        with self.assertRaisesRegex(ValueError, "reference revision"):
            cost.analyze(self.log,self.trace,3000,1,8,1,allow_cross_revision=True)

    def test_slice_key_order_and_accounting(self):
        def bucket(index, count, ns):
            return f"bucket {index} 00000000 00000000 {count} {ns}"
        base = self.log[:-2]
        for rows in ([bucket(2,11,100)], [bucket(2,14,179)],
                     [bucket(2,7,90), bucket(2,7,90)],
                     [bucket(2,14,180), bucket(3,0,0)],
                     [bucket(2,7,80), bucket(3,7,100)]):
            self.log = base + rows + ["complete diagnostic only"]
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                self.read()
        self.log = base + [bucket(2,7,90), bucket(3,7,90), "complete diagnostic only"]
        self.assertEqual(self.read()["top_slice_percent"], [50,50])

    def test_slice_top_forty_can_omit_only_smaller_buckets(self):
        for i in (10,11):
            self.log[i] = self.log[i].removesuffix(" 7") + " 21"
        self.log[-3:-1] = ["slices 42 168"] + [
            f"bucket 2 00000000 {i:08X} 1 4" for i in range(40)]
        self.assertEqual(self.read()["slice_wall_percent"],84)
        self.log[12] = "slices 42 169"
        with self.assertRaisesRegex(ValueError, "slice counters"):
            self.read()

    def test_inert_replays_are_counted_separately(self):
        for i in (10, 11):
            self.log[i] = self.log[i].replace(" 1 1 100", " 1 0 100")
        s = self.read()
        self.assertEqual((s["inert"],s["compared_points"],s["corrected_points"]), (2,16,0))
        self.assertEqual(s["responsive_by_port"], {})

    def test_rejects_inconsistent_counts_and_bad_scope(self):
        for seq,i,line in [(self.log,11,self.log[10]),(self.log,-3,"slices 15 200"),(self.log,-3,"slices 14 205"),
                           (self.log,10,self.log[10].replace("410","300")),(self.trace,-2,"restores 1 different 1"),
                           (self.trace,10,"system_functions_missing 1"),(self.trace,9,"frames 3010"),
                           (self.log,-2,"bucket 5 00000000 00000000 15 180")]:
            before = seq[i]
            seq[i] = line
            with self.assertRaises(ValueError):
                self.read()
            seq[i] = before


class SweepTests(unittest.TestCase):
    def setUp(self):
        self.starts = (3000, 3007, 3010, 3015, 3023, 3046)
        rows = [f"{i} {i-1}" + " 0000000000000000"*4 for i in range(3000, 3054)]
        self.trace = [cost.PARTIAL, "s4 frame log 1", "revision aabbcc0", "build clang", "platform windows",
                      "start_memory 0000000000000001", "script 0000000000000002", "start_time 0", "from 3000",
                      "frames 3054", "system_functions_missing 0", "frame pictures memory threads drawn heard",
                      *rows, "restores 1 different 0", "complete"]
        self.blocks = []
        for start in self.starts:
            prediction = " prediction=held" if start == 3010 else ""
            self.blocks.append([cost.PARTIAL, "correction diagnostic revision=aabbcc0 mode=VERIFY slices=0 ns"
                                + prediction,
                                *["reference "+rows[i-3000] for i in range(start, start+8)],
                                f"cost {start} 1 1 0 100 100 11999899 100 12000200 12000300 26 20 7",
                                f"cost {start} 2 1 1 100 100 11999900 100 12000200 12000300 26 20 7",
                                "complete diagnostic only"])

    def log(self):
        return ["match sweep 1 0000000000000001 0000000000000002", *[row for block in self.blocks for row in block],
                "complete match sweep diagnostic only"]

    def read(self, lines=None, **kwargs):
        return cost.analyze_sweep(self.log() if lines is None else lines, self.trace, 3000, 3, 23, 1, **kwargs)

    def test_pool_trials_and_separate_predictions(self):
        s = self.read()
        self.assertTrue(s["partial"])
        self.assertEqual([row["start"] for row in s["by_start"]], list(self.starts))
        self.assertEqual(s["by_start"][2]["prediction"], "held")
        self.assertEqual((s["samples"], s["changed"], s["compared_points"], s["corrected_points"]),
                         (12, 6, 96, 48))
        self.assertEqual(s["load_plus_seven_ms"], dict(samples=12, min=11.999999, p50=11.999999,
                         p95=12.0, p99=12.0, max=12.0, at_or_over_12=6))
        self.assertEqual(s["phase_ms"]["steps"]["p50"], 11.999899)
        self.assertEqual(s["phase_ms"]["seven"]["at_or_over_12"], 12)
        self.trace.pop(0)
        for block in self.blocks:
            block.pop(0)
        self.assertFalse(self.read()["partial"])

    def test_bounds_and_framing(self):
        log = self.log()
        for args in ((3000, 2, 23, 1), (3000, 3, 22, 1), (99999947, 3, 23, 1), (3000, 3, 23, 1001)):
            with self.assertRaisesRegex(ValueError, "sweep range"):
                cost.analyze_sweep(log, self.trace, *args)
        for bad in (log[1:], log[:-1], log + [""], log[:-1] + self.blocks[0] + log[-1:],
                    log[:1] + log[14:], log[:1] + self.blocks[1] + self.blocks[0] + log[27:]):
            with self.assertRaises(ValueError):
                self.read(bad)

    def test_old_logs_stay_diagnostic_and_version_two_requires_build(self):
        log = self.log()
        legacy = self.read(log)
        v2 = log[0].replace("sweep 1 ", "sweep 2 ")
        # A diagnostic comparison can intentionally use a different configuration.
        self.assertEqual(self.read([v2 + " build clang config=Debug", *log[1:]]), legacy)
        for header in (log[0] + " build clang", v2, v2 + " build ", v2.replace("sweep 2 ", "sweep 3 ")):
            with self.subTest(header=header), self.assertRaises(ValueError):
                self.read([header, *log[1:]])

    def test_start_state_script_and_time_are_bound_to_reference(self):
        for index in (5, 6, 7):
            with self.subTest(index=index):
                original = self.trace[index]
                self.trace[index] = original[:-1] + "9"
                with self.assertRaisesRegex(ValueError, "start state"):
                    self.read(allow_cross_revision=True)
                self.trace[index] = original

    def test_independent_reference_and_build_identity(self):
        self.trace[2] = "revision other"
        with self.assertRaisesRegex(ValueError, "revisions differ"):
            self.read()
        self.assertTrue(self.read(allow_cross_revision=True)["cross_revision"])
        for i, line, replacement in ((1, 1, "correction diagnostic revision=other mode=VERIFY slices=0 ns"),
                                     (4, 1, self.blocks[4][1].replace("VERIFY", "WATCH")),
                                     (2, 1, self.blocks[0][1]), (5, 1, self.blocks[2][1]),
                                     (1, 0, ""), (5, 9, self.blocks[5][9][:-1]+"A")):
            old = self.blocks[i][line]
            self.blocks[i][line] = replacement
            with self.assertRaises(ValueError):
                self.read(allow_cross_revision=True)
            self.blocks[i][line] = old

    def test_slice_step_sweep(self):
        self.add_slices()
        for block in self.blocks:
            block[1] = block[1].replace("steps=7", "steps=7 slice-steps=7")
            suffix = " 2 2"*6 + " 2 11999988"
            block[-3] += suffix
            block[-2] += suffix
        report = self.read()
        self.assertEqual(len(report["by_start"]), 6)
        for window in report["by_start"]:
            self.assertEqual(len(window["slice_steps"]), 7)
            self.assertEqual(window["slice_steps"][6]["slice_ns"], 11999988)
        block = self.blocks[-1]
        block[1] = block[1].replace(" slice-steps=7", "")
        for idx in (-3,-2):
            block[idx] = block[idx].removesuffix(suffix)
        with self.assertRaisesRegex(ValueError,"mixed sweep"):
            self.read()

    def test_wide_slice_window_requires_all_rows_until_cap(self):
        self.add_slices()
        for block in self.blocks:
            block[1] = block[1].replace("steps=7", "steps=7 slice-steps=7 cap=512")
            for i in (10,12):
                block[i] = block[i].removesuffix(" 7") + " 257"
            block[-3:-1] = ["slices 514 514" + " 0 0"*6 + " 514 514"] + [
                f"bucket {i} 00000000 00000000 1 1" + " 0 0"*6 + " 1 1" for i in range(512)]
        self.assertEqual(self.read()["by_start"][0]["slice_steps"][6]["omitted_calls"], 2)
        del self.blocks[0][15+40:-1]  # Only the first 40 buckets remain.
        with self.assertRaisesRegex(ValueError, "inconsistent slice counters"):
            self.read()

    def add_slices(self):
        for block in self.blocks:
            block[1] = block[1].replace("slices=0 ns", "slices=1 ns steps=7")
            for port in (2, 1):
                start = block[10][5:9]
                block.insert(10+port, f"steps {start} {port} 1 " + "1 "*6 + str(11999892+port) + " 0"*7)
            block[-1:-1] = ["slices 14 12000000", "bucket 2 00000000 00000000 14 12000000"]

    def test_hot_frames_are_opt_in_and_keep_overlapping_starts_separate(self):
        with self.assertRaisesRegex(ValueError, "seven-step profile"):
            self.read(hot_frames=True)
        self.add_slices()
        self.blocks[2][13] = self.blocks[2][13].removesuffix(" 0"*7) + " 9 8 7 6 5 4 3"
        report = self.read(hot_frames=True)
        hot = report.pop("hot_frames")
        self.assertEqual(report, self.read())
        self.assertEqual(len(hot), 42)
        self.assertEqual(hot[0], dict(start=3000, step=7, frame=3006, samples=1, ports=[2],
                                      wall_p50_ns=11999894, thread_cycles_p50=None,
                                      misses_avoided_if_free=1))
        self.assertEqual([(r["start"], r["step"], r["thread_cycles_p50"]) for r in hot
                          if r["frame"] == 3011], [(3007, 5, None), (3010, 2, 8)])

    def test_hot_frames_rank_repeated_cost_and_pair_each_budget(self):
        # A single slow first step must not outrank the consistently slow second.
        # Removing it leaves exactly 12 ms on trial 2, still over the strict gate.
        rows = [((10, port, trial), [wall, 20, 1, 1, 1, 1, 1], [cycles]*7, None, restore, True)
                for port, trial, wall, cycles, restore in (
                    (1, 1, 100, 9, 11999974), (1, 2, 1, 0, 11999975),
                    (2, 1, 2, 7, 10), (2, 2, 4, 8, 10))]
        hot = cost._hot_frames(rows)
        self.assertEqual([r["step"] for r in hot], [2, 1, 3, 4, 5, 6, 7])
        self.assertEqual(hot[1], dict(start=10, step=1, frame=10, samples=4, ports=[1, 2],
                                      wall_p50_ns=2, thread_cycles_p50=None,
                                      misses_avoided_if_free=1))
        self.assertEqual(cost._hot_frames([(*row[:-1], False) for row in rows]), [])

    def test_pair_frames_separates_overlapping_predictions_and_requires_a_shared_window(self):
        with self.assertRaisesRegex(ValueError, "seven-step profile"):
            self.read(compare_frames=[(3011, 3012)])
        self.add_slices()
        self.blocks[2][13] = self.blocks[2][13].removesuffix(" 0"*7) + " 9 8 4 6 5 4 3"
        report = self.read(compare_frames=[(3011, 3012), (3018, 3015)])
        pairs = report.pop("frame_comparisons")
        self.assertEqual(report, self.read())
        self.assertEqual([(r["start"], r["target"], r["control"]) for r in pairs],
                         [(3007, 3011, 3012), (3010, 3011, 3012), (3015, 3018, 3015)])
        self.assertEqual(pairs[0]["ports"], [2])
        self.assertIsNone(pairs[0]["thread_cycles"]["median_ratio"])
        self.assertEqual(pairs[1]["thread_cycles"],
                         dict(samples=1, higher=1, median_delta=4, median_ratio=2))
        for pair in [(3000, 3007), (3001, 3001), (3005, 3011)]:
            with self.assertRaises(ValueError):
                self.read(compare_frames=[pair])

    def test_pair_frames_uses_per_trial_ratios_and_strict_deadline(self):
        # At the control cost, the first trial lands exactly on 12 ms and
        # still misses. The second drops one ns below. The last is inert.
        rows = [((10, port, trial), [x, y, 1, 1, 1, 1, 1], [c, 5, 1, 1, 1, 1, 1],
                 None, restore, changed)
                for port, trial, x, y, c, restore, changed in (
                    (1, 1, 50, 10, 10, 11999975, True),
                    (2, 1, 40, 20, 0, 11999954, True),
                    (1, 2, 100, 100, 1, 50, True),
                    (2, 2, 900, 1, 40, 11999900, False))]
        pair, = cost._compare_frames(rows, 10, 11)
        self.assertEqual(pair["ports"], [1, 2])
        self.assertEqual(pair["wall_ns"], dict(samples=3, higher=2, median_delta=20, median_ratio=2))
        self.assertEqual(pair["thread_cycles"], dict(samples=2, higher=1, median_delta=0.5, median_ratio=1.1))
        self.assertEqual(pair["misses_avoided_at_control_cost"], 1)
        inert, = cost._compare_frames(rows[-1:], 10, 11)
        self.assertEqual(inert["wall_ns"]["samples"], 0)
        self.assertIsNone(inert["wall_ns"]["median_delta"])

    def test_profile_and_slice_consistency(self):
        self.add_slices()
        self.blocks[1][11] = self.blocks[1][11].removesuffix(" 0"*7) + " 1 2 3 4 5 6 7"
        self.blocks[2][13] = self.blocks[2][13].removesuffix(" 0"*7) + " 9 9 9 9 0 9 9"
        result = self.read()
        self.assertTrue(result["instrumented"])
        self.assertEqual(result["step_profile"][0]["wall_ns"]["samples"],12)
        self.assertEqual(result["step_profile"][0]["thread_cycles"]["samples"],2)
        self.assertEqual(result["step_profile"][4]["thread_cycles"]["samples"],1)
        self.assertEqual(result["seven_step_cycles"],dict(samples=1,p50=28,p95=28,p99=28,max=28))
        self.assertEqual(result["slice_wall_percent"],50.0)
        block = self.blocks[-1]
        block[1] = block[1].replace(" steps=7", "")
        del block[13], block[11]
        with self.assertRaisesRegex(ValueError, "mixed sweep"):
            self.read()
        for block in self.blocks[:-1]:
            block[1] = block[1].replace(" steps=7", "")
            del block[13], block[11]
        block = self.blocks[-1]
        block[1] = block[1].replace("slices=1", "slices=0")
        del block[-3:-1]
        with self.assertRaisesRegex(ValueError, "mixed sweep"):
            self.read()


if __name__ == "__main__":
    unittest.main()
