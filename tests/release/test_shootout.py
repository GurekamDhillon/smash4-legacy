"""Synthetic receipts for parser tests only. Never export as a benchmark."""
import unittest
import shootout

REV = "1" * 40


def receipt(revision=REV):
    controls = {}
    n = 100
    for i, (control, kind) in enumerate(shootout.CONTROLS.items()):
        exe = str(i+2) * 64
        pairs = []
        for cache in shootout.CACHE:
            for r in range(14):
                pair = []
                for ours in (True, False):
                    n += 1
                    mode = ("vanilla" if kind == "stock" else "legacy") if ours else kind
                    pair.append(dict(machine="a"*64, settings="b"*64, scene="c"*64, input="d"*64,
                                     output="e"*64, exe="1"*64 if ours else exe, trace=f"{n:064x}",
                                     mode=mode, cache=cache, correct=True, rendered=True, ticks=3600,
                                     presses=35, interpolated=False, speed_percent=100,
                                     work_us=[[7000 if ours else 10000, 3600]],
                                     present_us=[[16667, 3600]], button_us=[[41200, 35]]))
                pairs.append(pair if r % 2 == 0 else pair[::-1])
        controls[control] = dict(exe=exe, package="f"*64, version="test", rounds=pairs)
    controls["4glory-poyo"].update(version="0.3.18", backend="cemu-poyo")
    controls["4glory-4xm"].update(version="0.3.18", backend="native", modVersion="1.8.2")
    return dict(schema=1, scope="real-pc-match", machine="a"*64, candidate="1"*64,
                revision=revision, inventory=shootout.CONTROLS.copy(), controls=controls)


class Shootout(unittest.TestCase):
    def setUp(self):
        self.doc = receipt()
        self.pairs = self.doc["controls"]["smash4pc"]["rounds"]

    def grade(self):
        return shootout.grade(self.doc, REV)

    def test_distinct_workloads(self):
        for i, pair in enumerate(self.doc["controls"]["4glory-4xm"]["rounds"]):
            pair[i % 2]["output"] = "9"*64
        r = self.grade()
        self.assertTrue(r["target_met"])
        self.assertEqual(len(r["results"]), 8)
        self.assertEqual(r["results"][0]["work_interval"], [30, 30])
        self.assertFalse(r["results"][-1]["same_rules"])

    def test_equal_workload(self):
        row = self.pairs[0][0]
        for key, value in dict(machine="f"*64, settings="1"*64, scene="3"*64, input="4"*64,
                               trace=self.pairs[0][1]["trace"], mode="legacy", cache="warm",
                               exe="2"*64, rendered=False, interpolated=True, speed_percent=120,
                               correct=False, output="1"*64, ticks=3599, presses=2).items():
            with self.subTest(key=key):
                old = row[key]
                row[key] = value
                with self.assertRaises(ValueError):
                    self.grade()
                row[key] = old

    def test_benchmark_versions(self):
        poyo = self.doc["controls"]["4glory-poyo"]
        mod = self.doc["controls"]["4glory-4xm"]
        for record, key, value in ((poyo, "version", "0.1.0"), (mod, "version", "0.3.19"),
                                   (poyo, "version", "latest"), (poyo, "backend", "native"),
                                   (mod, "modVersion", "1.8.1"), (mod, "backend", None)):
            old = record[key]
            record[key] = value
            with self.assertRaises(ValueError):
                self.grade()
            record[key] = old
        poyo["version"] = mod["version"] = "0.1.0"
        with self.assertRaises(ValueError):
            self.grade()

    def test_no_omissions(self):
        with self.assertRaises(ValueError):
            shootout.grade(self.doc, "f"*40)
        self.pairs[1].reverse()
        with self.assertRaises(ValueError):
            self.grade()
        self.pairs[1].reverse()
        for field in ("controls", "inventory"):
            del self.doc[field]["4glory-poyo"]
        with self.assertRaises(ValueError):
            self.grade()

    def test_no_cherry_picking(self):
        for i in range(3):
            self.pairs[i][i % 2]["work_us"] = [[10000, 3600]]
        self.assertFalse(self.grade()["target_met"])
        self.pairs.pop()
        with self.assertRaises(ValueError):
            self.grade()

    def test_slow_tails_and_weak_lead(self):
        for field, us, count in (("button_us",42000,35), ("present_us",18000,3600),
                                 ("work_us",8001,3600)):
            for i in range(14, 28):
                self.pairs[i][i % 2][field] = [[us, count]]
            self.assertFalse(self.grade()["target_met"])
            self.setUp()

    def test_measurements(self):
        self.assertEqual(shootout.percentile([[5,94],[43,6]],95,100),43)
        for bad in [[], [[100,99]], [[100,100],[150,1]], [[0,100]], [[20,5],[10,95]],
                    [[10,True]], [[float("inf"),100]], [[10,-2],[15,102]]]:
            with self.assertRaises(ValueError):
                shootout.percentile(bad,95,100)


if __name__ == "__main__":
    unittest.main()
