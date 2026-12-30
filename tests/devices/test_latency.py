"""Synthetic timestamps only."""
import csv
from pathlib import Path
import tempfile
import unittest
import latency


class Capture(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.mu, self.s4 = (Path(d.name) / f for f in ("mu.csv", "s4.csv"))
        self.write(self.mu, "mu")
        self.write(self.s4, "s4")

    def write(self, path, game, change=None, count=40, offset=0):
        with path.open("w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=latency.FIELDS)
            w.writeheader()
            for n in range(1, count + 1):
                row = dict(game=game, revision=("a" if game=="mu" else "b")*40,
                           capture=game, probe="P", controller="C", display="D",
                           refresh_mHz=120000, action="jump", trial=n, press_us=n*50000,
                           photon_us=n*50000+10000+n+offset)
                if change and n==3:
                    row.update(change)
                w.writerow(row)

    def test_nearest_rank_and_regression(self):
        self.write(self.s4, "s4", offset=470)
        r = latency.compare(self.mu, self.s4)
        self.assertEqual(r["mu"]["p95"], 10038)
        self.assertEqual(r["delta_us"]["p95"], 470)
        self.assertFalse(r["device_accepted"])
        self.assertEqual(sum(n for _, n in r["s4"]["button_us"]), 40)

    def test_rejected(self):
        for key, val in dict(trial=5, press_us=0, photon_us=150000,
                             probe="other", controller="other", display="other",
                             revision="c"*40, action="dodge", refresh_mHz=60000).items():
            self.write(self.s4, "s4", {key: val})
            with self.subTest(key=key), self.assertRaises(ValueError):
                latency.compare(self.mu, self.s4)
        for count in (0, 29, 39):
            self.write(self.s4, "s4", count=count)
            with self.assertRaises(ValueError):
                latency.compare(self.mu, self.s4)
        with self.assertRaises(ValueError):
            latency.compare(self.mu, self.mu)

    def test_mismatched_setup(self):
        for old, new in [(",P,", ",Q,"), ("120000,", "60000,"), (",s4,", ",mu,")]:
            self.write(self.s4, "s4")
            self.s4.write_text(self.s4.read_text().replace(old, new))
            with self.assertRaises(ValueError):
                latency.compare(self.mu, self.s4)

    def test_refresh(self):
        self.write(self.mu, "s4")
        self.mu.write_text(self.mu.read_text().replace("120000,", "59940,").replace(",s4,", ",low,"))
        self.write(self.s4, "s4", offset=2100)
        r = latency.refresh(self.mu, self.s4)
        self.assertEqual(r["refresh_mHz"], [59940, 120000])
        self.assertEqual(r["slower"], ["p50", "p95", "worst"])
        self.assertEqual(r["delta_us"]["p95"], 2100)
        self.assertFalse(r["device_accepted"])
        self.write(self.s4, "s4", offset=-5)
        self.s4.write_text(self.s4.read_text().replace("120000,", "240000,"))
        self.assertFalse(latency.refresh(self.mu, self.s4)["slower"])
        with self.assertRaises(ValueError):
            latency.refresh(self.s4, self.mu)
        with self.assertRaises(ValueError):
            latency.refresh(self.mu, self.mu)
        original = self.s4.read_text()
        for old, new in [("b"*40, "d"*40), (",s4,", ",low,"), (",P,", ",X,"),
                         (",C,", ",X,"), (",D,", ",X,"), ("jump", "jab"), ("240000,", "90000,")]:
            self.s4.write_text(original.replace(old, new))
            with self.subTest(old=old), self.assertRaises(ValueError):
                latency.refresh(self.mu, self.s4)
        self.write(self.s4, "s4", count=39)
        with self.assertRaises(ValueError):
            latency.refresh(self.mu, self.s4)


if __name__ == "__main__":
    unittest.main()
