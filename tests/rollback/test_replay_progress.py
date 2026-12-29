"""No title data or subprocess required."""
from io import StringIO
import unittest

from replay_progress import inspect
from verify import Failed


class ProgressTests(unittest.TestCase):
    full = ("PROGRESS confirmed=250 total=251 first=3000 last=3249 "
            "slowest=3188 max_ms=15.00000 at_or_over_12=2\n")
    tail = ("PROGRESS confirmed=251 total=251 first=3250 last=3250 "
            "slowest=3250 max_ms=10.00000 at_or_over_12=0\n")
    summary = ("confirmed=251 depth=7 endpoints=251 predicted=1757 divergent_draws=2 differences=0\n"
               "load_plus_seven_ms n=251 p50=9.00000 p95=10.00000 p99=10.10000 max=15.00000 at_or_over_12=2\n")

    def read(self, log, summary=None):
        return inspect(StringIO(log), 3000, 251, summary)

    def test_short_tail_and_summary(self):
        lines = self.full+self.tail
        self.assertEqual(self.read(lines)["state"], "provisional")
        result = self.read(lines, self.summary)
        self.assertEqual((result["state"], result["confirmed"], result["groups"]), ("summary_matched", 251, 2))
        self.assertEqual((result["worst"]["slowest"], result["at_or_over_12"]), (3188, 2))
        self.assertFalse(result["approved"])

    def test_unflushed_or_stalled(self):
        self.assertIsNone(self.read("")["worst"])
        result = self.read("do not echo\n"+self.full+self.tail[:-1])
        self.assertEqual(result["confirmed"], 250)
        self.assertNotIn("echo", str(result))
        for log in ("", self.full, self.full+self.tail[:-1]):
            with self.assertRaises(Failed):
                self.read(log, self.summary)

    def test_disagreement(self):
        for summary in (self.summary.replace("15.00000", "16.00000"),
                        self.summary.replace("at_or_over_12=2", "at_or_over_12=1"),
                        self.summary.replace("predicted=1757", "predicted=1756")):
            with self.assertRaises(Failed):
                self.read(self.full+self.tail, summary)

    def test_failure_and_later_progress(self):
        log = self.full+"FAIL frame=3256 phase=replay field=drawn\n"
        result = self.read(log)
        self.assertEqual(result["state"], "failure")
        self.assertEqual(result["failure"], dict(frame=3256, phase="replay", field="drawn"))
        with self.assertRaises(Failed):
            self.read(log+self.tail)
        with self.assertRaises(Failed):
            self.read(self.full+self.tail+"FAIL frame=3250 phase=confirm field=memory\n", self.summary)

    def test_misordered_or_impossible(self):
        for old, new in (("3188", "3250"), ("3188", "2999"), ("3000", "3001"), ("3249", "3248"),
                         ("total=251", "total=249"), ("confirmed=250", "confirmed=249"),
                         ("15.00000", "11.99999"), ("12=2", "12=0"), ("12=2", "12=251")):
            with self.subTest(new=new), self.assertRaises(Failed):
                self.read(self.full.replace(old, new))
        for log in (self.tail, self.full*2, self.full+self.tail*2, "PROGRESS x\n", "FAIL x\n"):
            with self.assertRaises(Failed):
                self.read(log)

    def test_printed_threshold_can_round_either_way(self):
        lines = self.full.replace("15.00000", "12.00000")+self.tail.replace("10.00000", "12.00000")
        self.assertEqual(self.read(lines)["at_or_over_12"], 2)


if __name__ == "__main__":
    unittest.main()
