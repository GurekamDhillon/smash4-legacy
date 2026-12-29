# SPDX-License-Identifier: GPL-3.0-or-later
import unittest

import compare_sweeps
import test_correction_cost as fixture


class CompareTests(unittest.TestCase):
    def setUp(self):
        sweep = fixture.SweepTests()
        sweep.setUp()
        self.reference = sweep.trace
        self.logs = []
        # A1 wins every first pair; B2 wins every second pair.
        for revision, steps in (("aabbcc0", 3), ("bbccdd1", 7), ("bbccdd1", 9), ("aabbcc0", 11)):
            lines = []
            for line in sweep.log():
                if line.startswith("cost "):
                    row = line.split()
                    row[5:11] = map(str, (1000000, 100, steps*1000000, 100,
                                           (steps+2)*1000000, (steps+3)*1000000))
                    line = " ".join(row)
                lines.append(line.replace("aabbcc0", revision))
            self.logs.append(lines)

    def read(self, allow=True):
        return compare_sweeps.compare(self.logs, self.reference, 3000, 23, 1, allow_cross_revision=allow)

    def profile(self):
        for lines, cycles in zip(self.logs, (10, 7, 8, 12)):
            lines[0] = lines[0].replace("sweep 1 ", "sweep 2 ") + " build clang"
            for i in reversed(range(len(lines))):
                if lines[i].startswith("correction diagnostic "):
                    lines[i] = lines[i].replace(" ns", " ns steps=7 restore-cycles=1")
                if lines[i].startswith("cost "):
                    fields = lines[i].split()
                    times = [1]*6 + [int(fields[7])-6]
                    lines.insert(i+1, " ".join(["steps", *fields[1:4],
                                                *map(str, times + [cycles]*7 + [100-cycles])]))

    def counters(self):
        return compare_sweeps.compare(self.logs, self.reference, 3000, 23, 1,
                                      allow_cross_revision=True, step_cycles=True)

    def test_cycles_are_paired_before_ranking(self):
        self.profile()
        with self.assertRaisesRegex(ValueError, "profiling"):
            self.read()
        result = self.counters()
        self.assertTrue(result["instrumented"] and result["diagnostic_only"])
        rows = result["responsive"]
        self.assertEqual(rows["seven_step_cycles"]["B_wins_both"], 6)
        self.assertEqual(rows["restore_cycles"]["A_wins_both"], 6)
        self.assertEqual(rows["seven_step_cycles"]["B"]["p50"], 49)
        self.assertEqual(rows["step_7_cycles"]["A"]["max"], 12)
        self.assertEqual(rows["load_plus_seven_cycles"]["B"]["max"], 148)
        self.assertEqual(rows["load_plus_seven_ms"]["split"], 6)

    def test_missing_or_incompatible_counters(self):
        with self.assertRaises(ValueError):
            self.counters()
        self.profile()
        lines = self.logs[1]
        lines[0] += " extra"
        with self.assertRaisesRegex(ValueError, "identical build"):
            self.counters()
        lines[0] = self.logs[0][0]
        i = next(i for i, row in enumerate(lines) if row.startswith("steps "))
        original = lines[i].split()
        for position in (-8, -1):
            values = original.copy()
            values[position] = "0"
            lines[i] = " ".join(values)
            with self.assertRaisesRegex(ValueError, "missing thread cycles"):
                self.counters()

    def test_pair_and_pool_raw_trials(self):
        result = self.read()
        self.assertTrue(result["diagnostic_only"] and result["partial"])
        self.assertEqual((result["pairs"],result["inert_pairs"],result["compared_points"]),(24,12,384))
        values = result["pooled"]["load_plus_seven_ms"]
        self.assertEqual((values["A_wins"],values["B_wins"],values["ties"]),(12,12,0))
        self.assertEqual([values["A"][k] for k in ("p50","p95","max","at_or_over_12")],[4,12,12,12])
        self.assertEqual(result["responsive"]["steps_ms"]["A"]["samples"],12)
        self.assertEqual(result["pooled"]["seven_ms"]["B"]["max"],11)
        self.assertEqual(result["pooled"]["full_ms"]["B"]["max"],12)
        self.assertEqual([values[k] for k in ("A_wins_both","B_wins_both","split","either_tied")],
                         [0,0,12,0])
        self.assertEqual(result["responsive"]["steps_ms"]["split"],6)
        self.assertEqual(result["responsive"]["budget"]["A"]["worst"]["steps_ns"],11_000_000)
        self.assertEqual(result["responsive"]["budget"]["A"]["projected_misses_at_10x"],0)

    def test_strict_budget_with_paired_fixed_costs(self):
        def row(frame, restore, steps):
            return (frame, 2, 1, 1, restore, 20, steps, 30, restore+steps+50, restore+steps+100)
        rows = [row(1,11_000_000,10_000_000), row(2,10_999_999,10_000_000),
                row(3,12_000_000,1), row(4,1_000_000,100_000_000)]
        result = compare_sweeps.bottlenecks(rows)
        self.assertEqual(result["projected_misses_at_10x"],2)
        self.assertEqual(result["checked_misses_at_10x"],3)
        self.assertEqual(result["restore_alone_misses"],1)
        self.assertEqual(result["worst"]["frame"],4)
        self.assertEqual(result["worst"]["restore_ns"],1_000_000)

    def test_reference_consent_and_duplicates(self):
        with self.assertRaisesRegex(ValueError,"allow-cross-revision"):
            self.read(False)
        self.assertRaises(ValueError,compare_sweeps.compare,self.logs,[],3000,23,1,allow_cross_revision=True)
        self.logs[1] = [line.replace("aabbcc0","bbccdd1") for line in self.logs[0]]
        with self.assertRaisesRegex(ValueError,"duplicate"):
            self.read()

    def test_order_identity_and_mode(self):
        original = self.logs[1]
        for old,new in (("bbccdd1","unknown"),("bbccdd1","aabbcc0"),("VERIFY","WATCH"),
                        ("cost 3000 1 1 0","cost 3000 1 1 1"),("cost 3000 1","cost 3000 2")):
            self.logs[1] = [row.replace(old,new) for row in original]
            with self.subTest(new=new), self.assertRaises(ValueError):
                self.read()
        self.logs[1] = original
        self.logs.reverse()
        self.assertEqual(self.read()["pairs"],24)
        self.logs[0],self.logs[1] = self.logs[1],self.logs[0]
        self.assertRaises(ValueError,self.read)

    def test_profiling_and_all_inert(self):
        for lines in self.logs:
            lines[:] = [row.replace(" 2 1 1 "," 2 1 0 ") if row.startswith("cost ") else row for row in lines]
        self.assertEqual(self.read()["responsive"],{})
        lines = self.logs[0]
        lines[:] = [row.replace("slices=0","slices=1") for row in lines]
        for i in reversed(range(len(lines))):
            if lines[i] == "complete diagnostic only":
                lines[i:i] = ["slices 14 180","bucket 2 00000000 00000000 14 180"]
        with self.assertRaisesRegex(ValueError,"profiling"):
            self.read()


if __name__ == "__main__":
    unittest.main()
