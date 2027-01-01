"""Independent recorded title comparison, no network or title files."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
from copy import deepcopy
import compare_combat
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import title_reference as ref
from test_title_pair import reports

PILOT = ("diagnostic Legacy landing jump windows 0 0\n"
         "diagnostic Legacy automatic landing requested\n")


class TitleReference(unittest.TestCase):
    def test_pilot_requires_supported_pairs_at_every_confirmed_tick(self):
        def pair(tick, left, right):
            return [f"{tick} {seat} {kind} none 0 0 0 0 0 0"
                    for seat, kind in enumerate((left, right), 1)]
        for left, right in (("gamepad", "pro"), ("pro", "pro"), ("gamecube", "gamecube")):
            script = self.script[:1] + pair(0, left, right) + pair(8, "pro", "pro")
            self.recording.write_text("\n".join(script))
            self.assertEqual(ref.controls(self.recording, 60),
                             ref.controls(self.recording, 60, legacy_landing_pilot=True))
        for left, right in (("pro", "gamepad"), ("gamepad", "gamecube"),
                            ("gamecube", "pro"), ("pro", "gamecube"), ("gamecube", "gamepad")):
            for tick in (0, 59):
                with self.subTest(left=left, right=right, tick=tick):
                    script = self.script[:1] + pair(0, "pro", "pro") + pair(tick, left, right)
                    self.recording.write_text("\n".join(script))
                    ref.controls(self.recording, 60)
                    with self.assertRaisesRegex(RuntimeError, "unsupported Legacy landing"):
                        ref.controls(self.recording, 60, legacy_landing_pilot=True)

    def test_gesture_recording_requires_released_button_and_stable_kind(self):
        self.assertEqual(ref.controls(self.recording, 60), ref.controls(self.recording, 60, gesture=True))
        for row in ("21 2 pro a+x", "22 1 gamepad x", "41 2 gamecube none"):
            self.recording.write_text("\n".join(self.script + [row + " 0 0 0 0 0 0"]))
            with self.subTest(row=row), self.assertRaisesRegex(RuntimeError, "gesture needs"):
                ref.controls(self.recording, 60, gesture=True)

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
        result = self.review()
        self.assertFalse(result["gameplay_accepted"])
        self.assertNotIn("depth7_replay_ranges_ns", result)

    def direct_pair(self):
        self.windows(0, [(22, 11_999_999)])
        self.windows(1, [(33, 12_000_000)])
        peers = self.data["peers"]
        for peer in peers:
            peer.update(transport="direct", source_revision=self.revision)
        return peers

    def direct(self, peers, delay=0, *, pilot=False):
        return ref.review_direct(peers, self.trace, self.recording, self.revision, 60, 5,
                                 delay_ms=delay, legacy_landing_pilot=pilot)

    def pilot_pair(self, delay=0, mode="normal"):
        peers = self.direct_delay(delay, mode)
        for peer in peers:
            peer.update(profile="legacy", legacy_landing_pilot=True)
        return peers

    def test_legacy_pilot_profile_and_diagnostic_scope(self):
        vanilla = self.trace.read_text()
        peers = self.pilot_pair()
        with self.assertRaises(ref.verify.Failed):
            self.direct(peers, pilot=True)
        with self.assertRaises(RuntimeError):
            self.direct(peers)
        self.trace.write_text(PILOT + vanilla)
        for delay in (0, 40, 80, 120):
            for mode in ("normal", "overlap", "full"):
                result = self.direct(self.pilot_pair(delay, mode), delay, pilot=True)
                self.assertEqual(result["injected_delay_ms"], delay)
                self.assertEqual(result["profile"], "legacy")
                self.assertIs(result["legacy_landing_pilot"], True)
                self.assertIs(result["gameplay_accepted"], False)
                self.assertIs(result["independent_machines_verified"], False)
        with self.assertRaises(ref.verify.Failed):
            self.direct(self.direct_delay(0))
        with self.assertRaises(RuntimeError):
            self.direct(self.direct_delay(0), pilot=True)
        for field, value in (("source_revision", "b" * 40), ("transport", "loopback"),
                             ("profile", "vanilla"), ("legacy_landing_pilot", False)):
            for slot in (0, 1):
                bad = deepcopy(peers)
                bad[slot][field] = value
                with self.subTest(slot=slot, field=field), self.assertRaises(RuntimeError):
                    self.direct(bad, pilot=True)
        bad = deepcopy(peers)
        for peer in bad:
            peer["games"][0]["state_digest"] = "f" * 64
        with self.assertRaisesRegex(RuntimeError, "reference mismatch"):
            self.direct(bad, pilot=True)
        self.trace.write_text(PILOT + vanilla.replace(self.revision, "b" * 40))
        with self.assertRaisesRegex(RuntimeError, "wrong reference build"):
            self.direct(peers, pilot=True)

    def test_legacy_trace_requires_only_the_two_ordered_markers(self):
        vanilla = self.trace.read_text()
        first, second = PILOT.splitlines(keepends=True)
        for prefix in ("", first, second, second + first, PILOT + second,
                       first.replace("0 0", "1 0") + second, first.replace("0 0", "0 1") + second,
                       first + "diagnostic Legacy landing jump buttons x y\n" + second,
                       PILOT + "diagnostic Legacy initial dash requested\n",
                       "diagnostic incomplete base title\n" + PILOT, PILOT + "\n"):
            self.trace.write_text(prefix + vanilla)
            with self.subTest(prefix=prefix), self.assertRaises(ref.verify.Failed):
                ref.verify.read_trace(self.trace, 0, 60, 0, boot_until=4, legacy_landing_pilot=True)
        self.trace.write_text(PILOT + vanilla)
        for options in ({}, {"legacy_landing_pilot": 1}, {"legacy_landing_pilot": True, "partial": True}):
            with self.assertRaises(ref.verify.Failed):
                ref.verify.read_trace(self.trace, 0, 60, 0, **options)

    def test_pilot_cli_requires_a_direct_pair(self):
        self.data["legacy_landing_pilot"] = False
        with self.assertRaises(RuntimeError):
            self.review()
        self.trace.write_text(PILOT + self.trace.read_text())
        files = [self.recording.parent / name for name in ("p1.json", "p2.json")]
        for path, peer in zip(files, self.pilot_pair(40)):
            path.write_text(json.dumps(peer), encoding="utf8")
        base = [str(files[0]), str(self.trace), str(self.recording), "--revision", self.revision,
                "--frames", "60", "--fight", "5"]
        pair = ["--direct-peer", str(files[1]), "--delay-ms", "40"]
        pilot = ["--legacy-landing-pilot"]
        with redirect_stdout(io.StringIO()) as out:
            ref.main(base + pair + pilot)
        self.assertIs(json.loads(out.getvalue())["legacy_landing_pilot"], True)
        for options, code in ((pair, 1), (pilot, 2), (pair + pilot * 2, 2), (pair + ["--legacy"], 2)):
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as exc:
                ref.main(base + options)
            self.assertEqual(exc.exception.code, code)

    def direct_delay(self, delay, mode="normal"):
        peers = deepcopy(self.direct_pair())
        for slot, peer in enumerate(peers):
            game, = peer["games"]
            # Delays and modes are negotiated. The two inbound queues may
            # have different lengths and different undelivered tails.
            delivered = 100 + delay + slot if delay else 0
            game.update(delay_ms=delay, delayed_queued=delivered + (slot if delay else 0),
                        delayed_delivered=delivered, delayed_peak=delay // 10 + slot if delay else 0,
                        paced_stalls=slot if delay else 0)
            if mode == "full":
                game.update(early_inputs=False, early_polls=0, samples=0)
            if mode == "overlap":
                game.update(overlap_input=True, early_polls=59, revisions=59,
                            overlap_receive_polls=0 if delay else 118)
        return peers

    def test_direct_fixed_delays_and_both_receive_queues(self):
        for delay in (0, 40, 80, 120):
            for mode in ("normal", "full", "overlap"):
                peers = self.direct_delay(delay, mode)
                with self.subTest(delay=delay, mode=mode):
                    result = self.direct(peers, delay)
                    self.assertEqual(result["injected_delay_ms"], delay)
                    self.assertEqual(result["early_inputs"], mode != "full")
                    self.assertFalse(result["gameplay_accepted"])
                    self.assertFalse(result["independent_machines_verified"])
                    with self.assertRaises(RuntimeError):
                        self.direct(peers, 0 if delay else 40)
                for slot in (0, 1):
                    changes = {"delay_ms": 40 if delay != 40 else 80,
                               "delayed_queued": 0 if delay else 1,
                               "delayed_delivered": 0 if delay else 1,
                               "delayed_peak": 257 if delay else 1,
                               "paced_stalls": -1, "reordered": 1}
                    if mode == "overlap":
                        changes["overlap_receive_polls"] = 118 if delay else 0
                    for name, value in changes.items():
                        bad = deepcopy(peers)
                        bad[slot]["games"][0][name] = value
                        with self.subTest(delay=delay, mode=mode, slot=slot, field=name), self.assertRaises(RuntimeError):
                            self.direct(bad, delay)
        for field in ("paced_stalls", "overlap_receive_polls"):
            peers = self.direct_delay(40, "overlap")
            for peer in peers:
                del peer["games"][0][field]
            with self.assertRaisesRegex(RuntimeError, "missing direct delay counters"):
                self.direct(peers, 40)
        for invalid in (False, 40.0, 10, 160):
            with self.assertRaisesRegex(RuntimeError, "invalid expected direct delay"):
                self.direct(self.direct_delay(40), invalid)

    def test_direct_delay_command_line(self):
        folder = self.recording.parent
        files = [folder / name for name in ("p1.json", "p2.json")]
        for path, peer in zip(files, self.direct_delay(80)):
            path.write_text(json.dumps(peer), encoding="utf8")
        base = [str(files[0]), str(self.trace), str(self.recording), "--revision", self.revision,
                "--frames", "60", "--fight", "5"]
        direct = ["--direct-peer", str(files[1])]
        delay = ["--delay-ms", "80"]
        with redirect_stdout(io.StringIO()) as out:
            ref.main(base + direct + delay)
        self.assertEqual(json.loads(out.getvalue())["injected_delay_ms"], 80)
        for options, code in ((direct, 1), (direct + ["--delay-ms", "40"], 1), (delay, 2),
                              (direct + delay * 2, 2), (direct + ["--delay-ms", "080"], 2)):
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as exc:
                ref.main(base + options)
            self.assertEqual(exc.exception.code, code)

    def test_direct_timings_are_diagnostic_only(self):
        pair = self.direct_pair()
        for mode in ("normal", "overlap", "full"):
            peers = deepcopy(pair)
            for peer in peers:
                game, = peer["games"]
                if mode == "overlap":
                    game.update(overlap_input=True, early_polls=59, revisions=59)
                if mode == "full":
                    game.update(early_inputs=False, early_polls=0, samples=0)
            result = self.direct(peers)
            self.assertTrue(result["scope"] == "headless direct")
            self.assertFalse(result["gameplay_accepted"])
            self.assertFalse(result["independent_machines_verified"])
            self.assertNotIn("delay_ms", result)
            self.assertEqual(result["injected_delay_ms"], 0)
            self.assertEqual(result["early_inputs"], mode != "full")
            self.assertEqual(result["depth7_replay_ranges_ns"]["from_fight"]["misses_12ms"], 1)
        with self.assertRaisesRegex(RuntimeError, "transport"):
            self.review()

    def test_direct_requires_matching_raw_peers(self):
        with self.assertRaisesRegex(RuntimeError, "transport"):
            self.direct(self.data["peers"])
        peers = self.direct_pair()
        for invalid in (peers[:1], peers[::-1], [peers[0]]*2):
            with self.assertRaises(RuntimeError):
                self.direct(invalid)
        for field, value in (("source_revision", "b"*40), ("transport", "loopback"),
                             ("slot", True), ("input", "xinput"), ("playable", True)):
            broken = deepcopy(peers)
            broken[1][field] = value
            with self.subTest(field=field), self.assertRaises(RuntimeError):
                self.direct(broken)
        for field, value in (("transcript", "0"*64), ("transcript", "f"*64),
                             ("depth7_windows", None), ("delay_ms", 40), ("dropped", 1),
                             ("confirmed", 59), ("controls_digest", "c"*64),
                             ("state_digest", "d"*64), ("output_digest", "e"*64)):
            broken = deepcopy(peers)
            broken[1]["games"][0][field] = value
            with self.subTest(field=field), self.assertRaises(RuntimeError):
                self.direct(broken)
        for peer in peers:
            peer["games"][0]["state_digest"] = "f"*64
        with self.assertRaisesRegex(RuntimeError, "reference mismatch"):
            self.direct(peers)

    def test_reject_duplicate_receipt_fields(self):
        path = self.trace.with_suffix(".json")
        path.write_text('{"games":[{"confirmed":0,"confirmed":60}]}')
        with self.assertRaisesRegex(RuntimeError, "duplicate"):
            ref.load_receipt(path)

    def windows(self, slot, observations):
        game = self.data["peers"][slot]["games"][0]
        rows = [[head, int(head < 60), ns + 2_000_000, ns - 7, *([1]*7)]
                for head, ns in observations]
        summary = ref.title_pair.timing_distribution
        worst = max(rows, key=lambda row: sum(row[3:]), default=None)
        game.update(depth7_windows=rows, depth=7 if rows else 0, rewinds=len(rows),
                    timed_rewinds=len(rows), replayed=7*len(rows),
                    depth7_call_ns=dict(summary(r[2] for r in rows), with_forward=sum(r[1] for r in rows)),
                    depth7_replay_ns=summary(sum(r[3:]) for r in rows),
                    depth7_phases_ns=[summary(r[i] for r in rows) for i in range(3, 11)],
                    depth7_worst_phases_ns=worst[3:] if worst else None)
        return game

    def test_window_boundaries_and_pooled_ranks(self):
        self.windows(0, [(20, 17_000_000), (21, 10), (26, 20), (27, 11_999_999), (60, 12_000_000)])
        self.windows(1, [(27, 10_500_000)])
        result = ref.review(self.data, self.trace, self.recording, self.revision, 60, 20)
        self.assertEqual(result["fight_from"], 20)
        ranges = result["depth7_replay_ranges_ns"]
        self.assertEqual(ranges["before"]["sum"], 17_000_000)
        self.assertEqual(ranges["crossing"]["sum"], 30)
        self.assertEqual(ranges["from_fight"], dict(samples=3, misses_12ms=1, sum=34_499_999,
                         p50=11_999_999, p95=12_000_000, p99=12_000_000, max=12_000_000))
        self.assertFalse(result["gameplay_accepted"])

    def test_no_full_rewinds_in_range(self):
        self.windows(0, [(11, 12_000_000)])
        game = self.windows(1, [])
        result = self.review()["depth7_replay_ranges_ns"]
        self.assertEqual(result["crossing"]["misses_12ms"], 1)
        self.assertEqual(result["from_fight"]["samples"], 0)
        self.assertIsNone(result["from_fight"]["max"])
        del game["depth7_windows"]
        with self.assertRaisesRegex(RuntimeError, "window coverage"):
            self.review()

    def test_bad_window_rows(self):
        self.windows(1, [])
        for index, value in ((0, 6), (0, True), (0, 60), (0, 61), (1, 0), (1, True),
                             (2, 1), (2, 11_000_001), (3, -1), (4, 1.0), (10, 2)):
            with self.subTest(index=index, value=value):
                game = self.windows(0, [(10, 9_000_000)])
                game["depth7_windows"][0][index] = value
                with self.assertRaises(RuntimeError):
                    self.review()
        for head in (9, 10):
            self.windows(0, [(10, 10), (head, 20)])
            with self.assertRaisesRegex(RuntimeError, "replay range"):
                self.review()
        game = self.windows(0, [(15, 20)])
        for invalid in (None, [], [[15, 1, 3]], [game["depth7_windows"][0] + [0]]):
            game["depth7_windows"] = invalid
            with self.assertRaisesRegex(RuntimeError, "window"):
                self.review()

    def test_reject_phase_swap_and_false_forward(self):
        self.windows(1, [])
        game = self.windows(0, [(10, 20), (60, 10)])
        game["depth7_call_ns"]["with_forward"] = 2
        with self.assertRaisesRegex(RuntimeError, "timing summaries"):
            self.review()
        game["depth7_call_ns"]["with_forward"] = 1
        row = game["depth7_windows"][0]
        row[3], row[4] = row[4], row[3]
        with self.assertRaisesRegex(RuntimeError, "timing summaries"):
            self.review()

    def test_window_modes_cannot_mix(self):
        baseline = self.pair(True, 0)
        self.windows(0, [])
        self.windows(1, [])
        with self.assertRaisesRegex(RuntimeError, "window coverage"):
            ref.title_pair.compare(baseline, self.data["peers"])

    def modes(self):
        self.windows(0, [(11, 10), (12, 12_000_000), (20, 11_999_999), (21, 20)])
        self.windows(1, [(20, 17_000_000)])
        arms = {name: deepcopy(self.data) for name in compare_combat.MODES}
        for peer in arms["baseline"]["peers"]:
            peer["games"][0].update(early_inputs=False, early_polls=0, samples=0)
        arms["worker"]["overlap_input"] = True
        for peer in arms["worker"]["peers"]:
            peer["games"][0].update(early_polls=59, revisions=59, overlap_input=True)
        return arms

    def combat(self, arms, end=20):
        return compare_combat.compare(arms, self.trace, self.recording, self.revision, 60, 5, end)

    def test_bounded_combat(self):
        result = self.combat(self.modes())
        self.assertFalse(result["gameplay_accepted"])
        for mode in result["modes"].values():
            self.assertEqual(mode["per_slot"], [2, 1])
            self.assertEqual(mode["excluded"], 2)
            self.assertEqual(mode["steps"]["samples"], 21)
            self.assertEqual(mode["replay"]["p50"], 12_000_000)
            self.assertEqual(mode["misses_through"], [1]*7 + [2])

    def test_stressed_combat_requires_observed_faults_on_every_slot(self):
        arms = self.modes()

        def stressed():
            return compare_combat.compare(arms, self.trace, self.recording, self.revision,
                                          60, 5, 20, stress=True)

        with self.assertRaises(RuntimeError):
            stressed()
        for arm in arms.values():
            arm["stress"] = True
            for slot, peer in enumerate(arm["peers"]):
                peer["games"][0].update(dropped=slot+1, reordered=slot+2)
        with self.assertRaises(RuntimeError):
            self.combat(arms)
        result = stressed()
        self.assertTrue(result["stress"])
        self.assertFalse(result["gameplay_accepted"])
        for mode in result["modes"].values():
            self.assertEqual(mode["whole_run"]["faults_by_slot"],
                             [dict(dropped=1, reordered=2), dict(dropped=2, reordered=3)])
        for arm in arms.values():
            for peer in arm["peers"]:
                game = peer["games"][0]
                for key in ("dropped", "reordered"):
                    value, game[key] = game[key], 0
                    with self.assertRaisesRegex(RuntimeError, "missing per-peer"):
                        stressed()
                    game[key] = value

    def test_combat_requires_matching_arms_and_bounds(self):
        for end in (11, 61, 20.0):
            with self.assertRaises(RuntimeError):
                self.combat(self.modes(), end)
        arms = self.modes()
        del arms["serial"]
        with self.assertRaises(RuntimeError):
            self.combat(arms)
        arms = self.modes()
        arms["serial"], arms["worker"] = arms["worker"], arms["serial"]
        with self.assertRaises(RuntimeError):
            self.combat(arms)
        arms = self.modes()
        for peer in arms["worker"]["peers"]:
            peer["games"][0].update(pad_blocks=299, tv_blocks=299)
        with self.assertRaises(RuntimeError):
            self.combat(arms)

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
