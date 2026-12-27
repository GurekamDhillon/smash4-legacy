# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the correction diagnostic reader without starting any guest."""
import unittest
import correction_cost as cost


class CorrectionTests(unittest.TestCase):
    def setUp(self):
        hashes = " 0000000000000000"*4
        rows = [f"{i} {i-1}"+hashes for i in range(3000,3008)]
        self.trace = [cost.PARTIAL, "s4 frame log 1", "revision abcdef1", "build clang", "platform windows",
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
