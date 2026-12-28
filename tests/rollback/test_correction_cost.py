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
                    "slices 14 180", "bucket 2 00000000 00000000 11 100", "complete diagnostic only"]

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
        self.assertTrue(s["instrumented"])
        self.assertEqual(len(s["step_profile"]),7)
        last = s["step_profile"][-1]
        self.assertEqual(last["wall_ns"],dict(samples=2,p50=10,p95=40,p99=40,max=40))
        self.assertEqual(last["thread_cycles"]["samples"],1)
        self.assertEqual(last["thread_cycles"]["max"],18)
        self.assertEqual(last["worst"],dict(frame=3006,start=3000,port=2,trial=1,ns=40,thread_cycles=None))
        self.log[1] = self.log[1].replace('slices=1','slices=0')
        del self.log[-3:-1]
        self.assertTrue(self.read()["instrumented"])
        self.log.pop(-2)
        with self.assertRaisesRegex(ValueError,"missing seven-step"):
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


if __name__ == "__main__":
    unittest.main()
