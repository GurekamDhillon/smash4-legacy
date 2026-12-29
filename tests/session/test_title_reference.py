"""Independent recorded title comparison, no network or title files."""
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import title_reference as ref
from test_title_pair import reports


class TitleReference(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        folder = Path(temp.name)
        self.recording = folder / "input.txt"
        self.trace = folder / "offline.txt"
        self.revision = "a" * 40
        self.script = ["s4 input script 1", "0 1 gamepad none 0 0 0 0 0 0",
                       "0 2 pro a 0 0 0 0 0 0", "5 2 pro b -100 1 0 0 10 0",
                       "5 2 pro none 0 0 0 0 0 0"]
        self.recording.write_text("\n".join(self.script))
        lines = ["s4 frame log 1", "revision " + self.revision, "build fixture", "platform test",
                 "start_memory " + "0"*16, "script " + ref.review_seats.script_id(self.script),
                 "start_time 0", "from 0", "frames 60", "system_functions_missing 0",
                 "frame pictures memory threads drawn heard"]
        rows = [f"{i} {max(0, i-4)}" + f" {i:016X}" * 4 for i in range(60)]
        self.trace.write_text("\n".join(lines + rows + ["complete", ""]))
        state, output = ref.offline_digest([r.split() for r in rows])
        self.data = dict(scope="headless loopback", gameplay_accepted=False,
                         peers=reports(0), delay_ms=0, stress=False)
        # Repeated records on one tick must use the last state. Only the
        # first five frames hold A on the second pad.
        def neutral(kind, buttons=0):
            return (((kind << 17) + buttons)*201**4*101**2).to_bytes(8, "little")
        payload = (neutral(1)+neutral(2, 1))*5 + (neutral(1)+neutral(2))*55
        for peer in self.data["peers"]:
            peer["games"][0].update(controls_digest=hashlib.blake2b(payload, digest_size=32).hexdigest(),
                                    state_digest=state, output_digest=output)

    def review(self):
        return ref.review(self.data, self.trace, self.recording, self.revision, 60, 5)

    def test_matching_diagnostic(self):
        self.assertFalse(self.review()["gameplay_accepted"])

    def test_malformed_peer(self):
        for bad in (None, {"games": [None]}, {"games": []}):
            self.data["peers"][1] = bad
            with self.assertRaisesRegex(RuntimeError, "invalid game receipt"):
                self.review()

    def test_large_swap_counter(self):
        rows = self.trace.read_text().splitlines()
        for n in range(60):
            fields = rows[n-61].split()
            fields[1] = str(2**32 + max(0, n-4))
            rows[n-61] = " ".join(fields)
        self.trace.write_text("\n".join(rows) + "\n")
        with self.assertRaisesRegex(RuntimeError, "invalid reference swap counter"):
            self.review()

    def pair(self, full, delay):
        pair = reports(delay, full)
        for peer in pair:
            for key in ("controls_digest", "state_digest", "output_digest"):
                peer["games"][0][key] = self.data["peers"][0]["games"][0][key]
        return pair

    def test_verify_both_arms_and_recompute_summary(self):
        baseline = self.pair(True, 0)
        self.data.update(baseline=baseline, comparison=ref.title_pair.compare(baseline, self.data["peers"]))
        self.assertEqual([run["early_inputs"] for run in self.review()["runs"]], [False, True])
        self.data["comparison"]["early_inputs"]["samples"] += 1
        with self.assertRaisesRegex(RuntimeError, "comparison summary"):
            self.review()
        self.data["comparison"]["early_inputs"]["samples"] -= 1
        for peer in baseline:
            peer["games"][0]["output_digest"] = "f"*64
        with self.assertRaisesRegex(RuntimeError, "disagree on output_digest"):
            self.review()
        del self.data["baseline"]
        with self.assertRaisesRegex(RuntimeError, "incomplete comparison"):
            self.review()

    def test_matrix_checks_all_delays(self):
        runs = ref.title_pair.delay_matrix(self.pair)
        del self.data["delay_ms"], self.data["peers"]
        self.data["runs"] = runs
        self.assertEqual([m["delay_ms"] for m in self.review()["runs"]], [0,0,40,40,80,80,120,120])
        for key in ("baseline", "peers"):
            for peer in runs[-1][key]:
                peer["games"][0]["state_digest"] = "0"*64
        with self.assertRaisesRegex(RuntimeError, "reference mismatch on state_digest"):
            self.review()
        runs.pop()
        with self.assertRaisesRegex(RuntimeError, "incomplete delay matrix"):
            self.review()

    def test_stress_is_explicit(self):
        self.data["peers"][0]["games"][0]["dropped"] = 1
        with self.assertRaisesRegex(RuntimeError, "unexpected injected faults"):
            self.review()
        self.data["stress"] = True
        self.assertTrue(self.review()["stress"])
        self.data["stress"] = 1
        with self.assertRaisesRegex(RuntimeError, "invalid stress flag"):
            self.review()

    def test_worker_only_on_early_arm(self):
        def worker(full, delay):
            peers = self.pair(full, delay)
            if not full:
                for peer in peers:
                    peer["games"][0].update(overlap_input=True, early_polls=59, revisions=59)
            return peers
        runs = ref.title_pair.delay_matrix(worker, overlap=True)
        del self.data["delay_ms"], self.data["peers"]
        self.data.update(runs=runs, overlap_input=True)
        self.assertTrue(self.review()["overlap_input"])
        self.data["overlap_input"] = False
        with self.assertRaises(RuntimeError):
            self.review()
        self.data["overlap_input"] = True
        game = runs[2]["peers"][1]["games"][0]
        for change in (dict(revisions=58), dict(early_polls=58), dict(revised_changes=1)):
            with self.subTest(change=change):
                game.update(revisions=59, early_polls=59, revised_changes=0)
                game.update(change)
                with self.assertRaises(RuntimeError):
                    self.review()

    def test_native_trailing_plus(self):
        self.recording.write_text(self.recording.read_text().replace(" pro a ", " pro a+ "))
        self.assertTrue(self.review()["early_inputs"])
        self.recording.write_text(self.recording.read_text().replace(" pro a+ ", " pro a++b "))
        with self.assertRaises(RuntimeError):
            self.review()

    def test_equal_but_incorrect_peers(self):
        for field in ("state_digest", "output_digest", "controls_digest", "swaps"):
            with self.subTest(field=field):
                for peer in self.data["peers"]:
                    game = peer["games"][0]
                    saved = game[field]
                    game[field] = 12 if field == "swaps" else "0"*64
                with self.assertRaisesRegex(RuntimeError, "reference mismatch on "+field):
                    self.review()
                for peer in self.data["peers"]:
                    peer["games"][0][field] = saved

    def test_changed_script_even_if_same_pads(self):
        self.recording.write_text("\n".join(self.script + ["61 1 gamepad a 0 0 0 0 0 0"]))
        with self.assertRaisesRegex(RuntimeError, "recording differs"):
            self.review()

    def test_wrong_revision(self):
        self.revision = "b"*40
        with self.assertRaisesRegex(RuntimeError, "wrong reference"):
            self.review()

    def test_missing_frame(self):
        self.trace.write_text(self.trace.read_text().split("59 55")[0])
        with self.assertRaises(ref.verify.Failed):
            self.review()
