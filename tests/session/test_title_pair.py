"""Test title delay receipts and argument forwarding without sockets or subprocesses."""
# SPDX-License-Identifier: GPL-3.0-or-later
import asyncio
import contextlib
import io
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import AsyncMock, patch

import title_pair as pair


def reports(delay, full_ticks=False):
    result = []
    for slot in range(2):
        game = dict(number=1, frames=60, commits=60, confirmed=60, acknowledged=60,
                    checksums=1, agreement=True, presented=0, early_inputs=not full_ticks,
                    swaps=55, tv_blocks=300, pad_blocks=300,
                    early_polls=0 if full_ticks else 59-slot, revisions=0,
                    samples=0 if full_ticks else 1, early=0, first_early=0,
                    speculative=2, overlap_input=False, revised_changes=0, final_changes=0,
                    first_predictions=2, rescued=0, introduced=0, rewinds=1, replayed=2,
                    dropped=0, reordered=0, delay_ms=delay, delayed_queued=12 if delay else 0,
                    delayed_delivered=10 if delay else 0, delayed_peak=3+slot if delay else 0,
                    transcript="a"*64, controls_digest="b"*64, state_digest="c"*64,
                    output_digest="d"*64)
        empty = dict(samples=0, misses_12ms=0, sum=0, p50=None, p95=None, p99=None, max=None)
        game["depth7_worst_phases_ns"] = None
        game.update(depth=2, timed_rewinds=1, depth7_call_ns=dict(empty, with_forward=0),
                    depth7_replay_ns=empty.copy(), depth7_phases_ns=[empty.copy() for _ in range(8)])
        result.append(dict(slot=slot, status="headless-title", profile="vanilla", input="script",
                           playable=False, games=[game]))
    return result


class TitleDelay(unittest.TestCase):
    def test_legacy_pilot_only_on_a_matched_scripted_direct_pair(self):
        peers = reports(0)
        for peer in peers:
            peer.update(profile="legacy", transport="direct", source_revision="a" * 40,
                        legacy_landing_pilot=True)

        def validate(**options):
            return pair.validate(peers, 60, "headless-title", legacy_landing_pilot=True, **options)

        self.assertEqual(len(validate()), 2)
        with self.assertRaises(RuntimeError):
            pair.validate(peers, 60, "headless-title")
        with self.assertRaises(RuntimeError):
            validate(stress=True)
        for slot, peer in enumerate(peers):
            for field, invalid in (("legacy_landing_pilot", False), ("legacy_landing_pilot", 1),
                                   ("profile", "vanilla"), ("transport", "loopback"),
                                   ("input", "xinput"), ("playable", True),
                                   ("source_revision", "0" * 40), ("source_revision", "a" * 39),
                                   ("source_revision", "b" * 40), ("legacy_dash", True)):
                with self.subTest(slot=slot, field=field, value=invalid), patch.dict(peer, {field: invalid}):
                    with self.assertRaises(RuntimeError):
                        validate()
            for field in ("source_revision", "profile", "legacy_landing_pilot"):
                with patch.dict(peer):
                    del peer[field]
                    with self.assertRaises(RuntimeError):
                        validate()
            with patch.dict(peer["games"][0], legacy_landing_pilot=True), self.assertRaises(RuntimeError):
                validate()

    def test_vanilla_rejects_any_pilot_marker(self):
        for slot in (0, 1):
            peers = reports(0)
            for record in (peers[slot], peers[slot]["games"][0]):
                for value in (None, 0, False, True, 1, "true"):
                    with patch.dict(record, legacy_landing_pilot=value), self.assertRaises(RuntimeError):
                        pair.validate(peers, 60, "headless-title")

    def test_overlap_receive_service(self):
        for delay in pair.DELAYS:
            early = reports(delay)
            polls = 0 if delay else 118
            for peer in early:
                peer["games"][0].update(overlap_input=True, early_polls=59, revisions=59)

            def validate():
                pair.validate(early, 60, "headless-title", delay_ms=delay, overlap=True)

            validate()  # Historical pair without receiver counters.
            g = early[0]["games"][0]
            g["overlap_receive_polls"] = polls
            with self.assertRaisesRegex(RuntimeError, "inconsistent overlap"):
                validate()
            early[1]["games"][0]["overlap_receive_polls"] = polls
            validate()
            for v in (False, float(polls), None, 118 - polls, polls + 1):
                with self.subTest(delay=delay, v=v), patch.dict(g, {"overlap_receive_polls": v}), \
                        self.assertRaisesRegex(RuntimeError, "invalid overlap"):
                    validate()
        baseline = reports(0)
        baseline[0]["games"][0]["overlap_receive_polls"] = 0
        with self.assertRaisesRegex(RuntimeError, "invalid overlap"):
            pair.validate(baseline, 60, "headless-title")

    def test_recovered_cadence(self):
        for delay in pair.DELAYS:
            early = reports(delay)
            polls = 0 if delay else 118
            for peer in early:
                peer["games"][0].update(
                    gesture_probe=True, overlap_input=True, early_polls=59, revisions=59,
                    revised_changes=3, final_changes=3, samples=4, probe_rebases=5,
                    probe_worker_polls=polls, sample_lead=dict(
                        earlier=2, same_poll=0, clock_errors=0, max_us=10200,
                        gestures=0, first_target=0, press_us=0, turn_us=0))

            def validate():
                pair.validate(early, 60, "headless-title", delay_ms=delay,
                              overlap=True, gesture=True)
            validate()
            g = early[0]["games"][0]
            with patch.dict(g, {"overlap_receive_polls": polls}), self.assertRaisesRegex(
                    RuntimeError, "invalid overlap"):
                validate()
            for k, v in (("probe_rebases", -1), ("probe_rebases", True),
                         ("probe_rebases", 2**31), ("probe_worker_polls", False),
                         ("probe_worker_polls", 118 - polls)):
                with self.subTest(k=k, v=v, delay=delay), patch.dict(g, {k: v}), self.assertRaises(RuntimeError):
                    validate()
            for key in ("probe_rebases", "probe_worker_polls"):
                del g[key]
                with self.assertRaises(RuntimeError):
                    validate()
        ordinary = reports(0)
        for r in ordinary:
            r["games"][0].update(probe_rebases=0, probe_worker_polls=118)
        with self.assertRaises(RuntimeError):
            pair.validate(ordinary, 60, "headless-title")

    def test_gesture_probe(self):
        import title_reference
        baseline = reports(0, True)
        early = reports(0)
        for r in early:
            g = r["games"][0]
            g.update(gesture_probe=True, overlap_input=True, early_polls=59, revisions=59,
                     revised_changes=3, final_changes=3, samples=62,
                     sample_lead=dict(earlier=4, same_poll=2, clock_errors=0, max_us=10000,
                                      gestures=2, first_target=4, press_us=9000, turn_us=4100))
        comp = pair.compare(baseline, early, overlap=True, gesture=True)
        receipt = dict(baseline=baseline, peers=early, comparison=comp, stress=False,
                       overlap_input=True, gesture_probe=True, delay_ms=0)
        self.assertEqual(2, len(list(title_reference.checked_runs(receipt, 60))))
        with self.assertRaises(RuntimeError):
            pair.validate(early, 60, "headless-title", overlap=True)
        g = early[0]["games"][0]
        for obj, key, bad in [(g, "gesture_probe", False), (g, "final_changes", 2),
                              (g, "samples", 63), (g, "revised_changes", 4),
                              (g["sample_lead"], "first_target", 6),
                              (g["sample_lead"], "first_target", 42),
                              (g["sample_lead"], "same_poll", 56), (g["sample_lead"], "gestures", 4)]:
            with self.subTest(key=key, bad=bad):
                before = obj[key]
                obj[key] = bad
                with self.assertRaises(RuntimeError):
                    list(title_reference.checked_runs(receipt, 60))
                obj[key] = before
        # A valid negative result must remain reviewable.
        g["sample_lead"].update(gestures=0, first_target=0, press_us=0, turn_us=0)
        pair.validate(early, 60, "headless-title", overlap=True, gesture=True)
        g.pop("sample_lead")
        with self.assertRaises(RuntimeError):
            pair.validate(early, 60, "headless-title", overlap=True, gesture=True)

    def test_gesture_switches(self):
        for flags in [[], ["--overlap-input", "--stress"], ["--overlap-input", "--delay-matrix"],
                      ["--overlap-input", "--full-ticks"]]:
            with self.subTest(flags=flags), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                pair.main(["--bin-dir", ".", "--game", ".", "--image", ".", "--recording", ".",
                           "--frames", "60", "--gesture-probe", *flags])
        with patch.object(pair, "run", new_callable=AsyncMock, return_value=[]) as run, \
             contextlib.redirect_stdout(io.StringIO()):
            pair.main(["--bin-dir", ".", "--game", ".", "--image", ".", "--left", "P1",
                       "--right", "P2", "--frames", "60", "--gesture-probe", "--overlap-input"])
            for cmd in run.call_args.args[0]:
                self.assertEqual(cmd.count("--gesture-probe"), 1)
                self.assertIn("--loopback", cmd)

    def test_sample_lead_receipts(self):
        data = reports(0)
        lead = dict(earlier=1, same_poll=0, clock_errors=0, max_us=4000,
                    gestures=0, first_target=0, press_us=0, turn_us=0)
        game = data[0]["games"][0]
        game["sample_lead"] = lead
        with self.assertRaisesRegex(RuntimeError, "sample lead coverage"):
            pair.validate(data, 60, "headless-title")
        data[1]["games"][0]["sample_lead"] = dict(lead, earlier=0, same_poll=1, max_us=0)
        pair.validate(data, 60, "headless-title")
        for bad in [None, dict(lead, earlier=True), dict(lead, same_poll=1), dict(lead, clock_errors=1),
                    dict(lead, max_us=0), dict(lead, max_us=2**64), dict(lead, turn_us=1)]:
            game["sample_lead"] = bad
            with self.assertRaisesRegex(RuntimeError, "sample lead"):
                pair.validate(data, 60, "headless-title")
        game["samples"] = 2
        witness = dict(lead, gestures=1, first_target=2, press_us=10000, turn_us=4000)
        game["sample_lead"] = witness
        pair.validate_sample_lead(game, script=False)
        with self.assertRaisesRegex(RuntimeError, "sample lead gesture"):
            pair.validate(data, 60, "headless-title")
        for patch in [dict(turn_us=0), dict(max_us=9000), dict(turn_us=4001), dict(first_target=1), dict(first_target=61),
                      dict(press_us=4000), dict(gestures=2), dict(turn_us=-1)]:
            game["sample_lead"] = dict(witness, **patch)
            with self.assertRaisesRegex(RuntimeError, "sample lead"):
                pair.validate_sample_lead(game, script=False)

    def test_refuse_silent_timing_fallback(self):
        pair.check_tracking(b"startup complete", 1)
        with self.assertRaisesRegex(RuntimeError, "slot 1 lost page tracking"):
            pair.check_tracking(b"startup\nGuest write tracking unavailable, using full memory scans.\n", 1)

    def test_failure_only_returns_known_labels(self):
        reason = b"Peer simulation stopped. Timed out waiting for confirmed frames."
        self.assertEqual(pair.peer_failure(0, 6, b"private\n" + reason + b"\r\n"),
                         "slot 0 exited with 6 (confirmed frame timeout)")
        self.assertEqual(pair.peer_failure(1, 6, reason + b" private"), "slot 1 exited with 6")

    def test_only_bounded_numeric_stop_fields(self):
        fields = (b"S4_STOP local=1151 remote=1150 confirmed=1149 simulated=1151 "
                  b"rewind=0 mismatch=0 gone=1 stream=1 audio=1 rejected=1 peak=256")
        self.assertIn("rejected=1 peak=256", pair.peer_failure(1, 6, fields))
        for bad in (fields+b" private", fields.replace(b"gone=1", b"gone=2"),
                    fields.replace(b"rewind=0", b"rewind=8"), fields+b"1234"):
            self.assertEqual(pair.peer_failure(1, 6, bad), "slot 1 exited with 6")

    def test_retry_pacing_only_on_delayed_links(self):
        for delay, count in ((0, 1), (120, -1), (120, True), (120, 2.5)):
            data = reports(delay)
            data[0]["games"][0]["paced_stalls"] = count
            with self.assertRaisesRegex(RuntimeError, "paced stall"):
                pair.validate(data, 60, "headless-title", delay_ms=delay)
        data = reports(120)
        data[1]["games"][0]["paced_stalls"] = 80
        pair.validate(data, 60, "headless-title", delay_ms=120)

    args = ["--bin-dir", ".", "--image", "img", "--game", "root", "--left", "p1",
            "--right", "p2", "--frames", "60"]

    def test_one_recording_all_delays(self):
        seen = []
        def run(cmds, frames):
            delay = pair.command_delay(cmds[0])
            full = "--full-ticks" in cmds[0]
            paths = [cmd[cmd.index("--script")+1] for cmd in cmds]
            self.assertEqual(paths[0].read_text().splitlines()[1:],
                             ["0 1 pro a 0 0 0 0 0 0", "40 1 pro none 0 0 0 0 0 0"])
            self.assertEqual(paths[1].read_text().splitlines()[1:],
                             ["0 2 gamepad b 0 0 0 0 0 0", "41 2 gamepad none 0 0 0 0 0 0"])
            seen.append((delay, full, paths))
            return reports(delay, full)
        with TemporaryDirectory() as folder, patch.object(pair,"local_ports",return_value=(1,2)), \
                patch.object(pair,"run",side_effect=run), contextlib.redirect_stdout(io.StringIO()) as out:
            src = Path(folder)/"in.txt"
            src.write_text("s4 input script 1\n0 1 pro a 0 0 0 0 0 0\n0 2 gamepad b 0 0 0 0 0 0\n"
                           "40 1 pro x 0 0 0 0 0 0\n40 +01 pro none 0 0 0 0 0 0 # final\n"
                           "41 2 gamepad none 0 0 0 0 0 0\n60 2 none none 0 0 0 0 0 0\n")
            pair.main(self.args[:6]+["--recording",str(src),"--frames","60","--delay-matrix"])
            self.assertEqual([(d,f) for d,f,_ in seen], [(d,f) for d in pair.DELAYS for f in (True,False)])
            self.assertTrue(all(not p.exists() for _,_,paths in seen for p in paths))
            data = json.loads(out.getvalue())
            self.assertFalse(data["gameplay_accepted"])
            self.assertEqual([row["delay_ms"] for row in data["runs"]],list(pair.DELAYS))
            self.assertIsNone(data["runs"][0]["comparison"]["full_ticks"]["depth7"]["worst_replay_ns"])
            for row in data["runs"]:
                arm = row["comparison"]["early_inputs"]
                self.assertEqual((arm["early_polls"], arm["samples"], arm["early"]), (117, 2, 0))
                self.assertIsNone(arm["depth7"]["worst_replay_ns"])

    def test_require_exchange_in_each_direction_at_each_delay(self):
        for delay in pair.DELAYS:
            for slot in (0, 1):
                for key in ("early_polls", "samples"):
                    def incomplete(full, ms):
                        data = reports(ms, full)
                        if not full and delay == ms:
                            data[slot]["games"][0][key] = 0
                        return data
                    with self.subTest(delay=delay, slot=slot, key=key), \
                            self.assertRaisesRegex(RuntimeError, f"slot {slot} at {delay} ms"):
                        pair.delay_matrix(incomplete)

    def test_held_pads_allow_one_run_but_do_not_exercise_early_exchange(self):
        quiet = reports(40)
        for report in quiet:
            report["games"][0]["samples"] = 0
        pair.validate(quiet, 60, "headless-title", delay_ms=40)
        with self.assertRaisesRegex(RuntimeError, "no early samples"):
            pair.compare(reports(40, True), quiet)
        quiet[1]["games"][0]["early"] = 1
        with self.assertRaisesRegex(RuntimeError, "without a received sample"):
            pair.validate(quiet, 60, "headless-title", delay_ms=40)

    def test_scripted_poll_limits_and_mode(self):
        for changes in (dict(early_polls=60), dict(early_polls=True), dict(revisions=1), dict(samples=True)):
            data = reports(0)
            data[0]["games"][0].update(changes)
            with self.subTest(changes=changes), self.assertRaises(RuntimeError):
                pair.validate(data, 60, "headless-title")
        with self.assertRaisesRegex(RuntimeError, "incorrect early input mode"):
            pair.compare(reports(0), reports(0))
        data = reports(0, True)
        data[1]["games"][0]["samples"] = 1
        with self.assertRaisesRegex(RuntimeError, "unexpected early traffic"):
            pair.compare(data, reports(0))

    def test_scripted_prediction_and_fault_bounds(self):
        for changes in (dict(early=3), dict(speculative=1), dict(speculative=63),
                        dict(revised_changes=1), dict(final_changes=True),
                        dict(overlap_input=True), dict(reordered=1)):
            data = reports(0)
            data[0]["games"][0].update(changes)
            with self.subTest(changes=changes), self.assertRaises(RuntimeError):
                pair.validate(data, 60, "headless-title")
        with self.assertRaisesRegex(RuntimeError, "same stress mode"):
            asyncio.run(pair.run([["--loopback"], ["--loopback","--stress"]], 60))
        with self.assertRaisesRegex(RuntimeError, "fault or delay"):
            pair.validate(reports(40), 60, "headless-title", delay_ms=40, stress=True)

    def test_bad_recordings(self):
        with TemporaryDirectory() as folder:
            src = Path(folder)/"in.txt"
            for bad in ("1 2 pro b", "0 2 gamepad b", "0 2 none none", "0 3 pro b",
                        "0 2 pro bogus", "0 2 pro b 101", "0 2 pro b 0 0 0 0 0 0\n2 1 none none"):
                src.write_text("s4 input script 1\n0 1 gamepad a 0 0 0 0 0 0\n"+bad+" 0 0 0 0 0 0\n")
                with self.subTest(bad=bad), self.assertRaises(RuntimeError):
                    pair.split_recording(src,60,Path(folder))

    def test_agreement_inside_arms_can_hide_a_delay_regression(self):
        def diverge(full, delay):
            data = reports(delay, full)
            if delay == 80:
                for report in data:
                    report["games"][0]["state_digest"] = "1"*64
            return data
        with self.assertRaisesRegex(RuntimeError, "80 ms changed state_digest"):
            pair.delay_matrix(diverge)

    def test_impossible_prediction_and_replay_counts(self):
        for changes in (dict(rescued=-1,introduced=1),dict(first_early=True),
                        dict(depth=4),dict(depth=0,rewinds=0),dict(depth=1,replayed=2)):
            data = reports(0)
            data[0]["games"][0].update(changes)
            with self.subTest(changes=changes), self.assertRaises(RuntimeError):
                pair.validate(data,60,"headless-title")

    def test_seven_excludes_the_forward_step_and_counts_a_tie_as_a_miss(self):
        def single(ns):
            return dict(samples=1, sum=ns, misses_12ms=int(ns >= 12_000_000), p50=ns, p95=ns, p99=ns, max=ns)
        game = reports(0)[0]["games"][0]
        game.update(depth=7, replayed=7, depth7_call_ns=dict(single(15_000_000), with_forward=1),
                    depth7_replay_ns=single(12_000_000), depth7_worst_phases_ns=[1_500_000]*8,
                    depth7_phases_ns=[single(1_500_000) for _ in range(8)])
        pair.validate_timing(game)
        for change in (dict(depth7_replay_ns=single(11_999_999)),
                       dict(depth7_replay_ns=single(12_000_001)), dict(timed_rewinds=0),
                       dict(rewinds=2,timed_rewinds=2,replayed=14),
                       dict(depth7_call_ns=dict(game["depth7_call_ns"],p50=14_000_000)),
                       dict(depth7_replay_ns=dict(single(12_000_000), misses_12ms=0)),
                       dict(depth7_phases_ns=game["depth7_phases_ns"][:-1]),
                       dict(depth7_call_ns=dict(single(11_999_999), with_forward=1))):
            with self.subTest(change=change), self.assertRaises(RuntimeError):
                pair.validate_timing(dict(game, **change))

    def test_seven_disjoint_slow_steps_and_impossible_totals(self):
        def row(lo, hi):
            return dict(samples=2, sum=lo+hi, misses_12ms=int(lo >= 12_000_000) + int(hi >= 12_000_000),
                        p50=lo, p95=hi, p99=hi, max=hi)
        game = reports(0)[0]["games"][0]
        # Two corrections. In the first, restore takes 5 ms. In the second,
        # step one takes 5 ms. Both totals hit 12 ms although the summed
        # medians are only 8 ms and the summed maxima are 16 ms.
        game.update(depth=7, rewinds=2, replayed=14, timed_rewinds=2,
                    depth7_call_ns=dict(row(13_000_000, 16_000_000), with_forward=1),
                    depth7_replay_ns=row(12_000_000, 12_000_000),
                    depth7_worst_phases_ns=[5_000_000] + [1_000_000]*7,
                    depth7_phases_ns=[row(1_000_000, 5_000_000) for _ in range(2)] +
                                     [row(1_000_000, 1_000_000) for _ in range(6)])
        pair.validate_timing(game)
        for ns in (11_999_999, 12_000_001):
            with self.subTest(ns=ns), self.assertRaisesRegex(RuntimeError, "replay time"):
                pair.validate_timing(dict(game, depth7_replay_ns=row(ns, ns)))
        for bad in (None, [5_000_000]*2 + [1_000_000]*6, [1_000_000]*6 + [5_000_000, 1_000_000],
                    [3_000_000]*2 + [1_000_000]*6):
            with self.subTest(bad=bad), self.assertRaisesRegex(RuntimeError, "worst correction"):
                pair.validate_timing(dict(game, depth7_worst_phases_ns=bad))
        for bad in (True, 23_999_999, 24_000_001):
            with self.subTest(bad=bad), self.assertRaisesRegex(RuntimeError, "timing"):
                pair.validate_timing(dict(game, depth7_replay_ns=dict(game["depth7_replay_ns"], sum=bad)))

    def test_comparison_keeps_the_slowest_seats_actual_phase_breakdown(self):
        full, early = reports(0, True), reports(0)
        def sample(ns):
            return dict(samples=1, sum=ns, misses_12ms=int(ns >= 12_000_000),
                        p50=ns, p95=ns, p99=ns, max=ns)
        for seat, first in enumerate([8_000_000, 9_000_000]):
            phases = [first] + [500_000]*7
            game = early[seat]["games"][0]
            game.update(depth=7, replayed=7, depth7_call_ns=dict(sample(17_000_000-seat), with_forward=1),
                        depth7_replay_ns=sample(sum(phases)), depth7_worst_phases_ns=phases,
                        depth7_phases_ns=list(map(sample, phases)))
        result = pair.compare(full, early)
        fields = result["early_inputs"]["depth7"]
        self.assertEqual(fields["worst_slot"], 1)
        self.assertEqual(fields["worst_phases_ns"], [9_000_000] + [500_000]*7)
        self.assertEqual(fields["replay_misses"], 1)
        self.assertIsNone(result["full_ticks"]["depth7"]["worst_slot"])
        self.assertIsNone(result["full_ticks"]["depth7"]["worst_phases_ns"])
        early[0]["games"][0].update({k: v for k, v in early[1]["games"][0].items()
                                    if k.startswith("depth7_")})
        self.assertEqual(pair.compare(full, early)["early_inputs"]["depth7"]["worst_slot"], 0)

    def test_unreported_phase_needs_a_slot_and_a_feasible_total(self):
        # Five observations, with two slots below the median and one above.
        ranks = {3: 7, 5: 20}
        self.assertTrue(pair.can_contain(ranks, 5, 35, 8))
        self.assertFalse(pair.can_contain(ranks, 5, 35, 9))
        self.assertFalse(pair.can_contain(ranks, 5, 35, True))
        # Once both slow slots are accounted for, a third slow value cannot fit.
        ranks = {3: 7, 4: 12_000_000, 5: 12_000_010}
        self.assertFalse(pair.can_contain(ranks, 3, 24_000_024, 12_000_005))
        self.assertTrue(pair.can_contain(ranks, 3, 24_000_024, 4))

    def test_timing_bounds_split_unreported_ranks_at_the_deadline(self):
        # Seven samples. Ranks 1-3 precede the median, rank 5 is the
        # last on-time sample, rank 6 must miss, and rank 7 is known.
        ranks = {4: 10_000_000, 7: 15_000_000}
        self.assertEqual(pair.timing_sum_bounds(ranks, 5), (47_000_000, 81_999_999))
        self.assertEqual(pair.timing_sum_bounds({4: 12_000_000, 7: 12_000_000}, 0),
                         (84_000_000, 84_000_000))
        self.assertEqual(pair.timing_sum_bounds({4: 0, 7: 0}, 7), (0, 0))

    def test_overlap_never_changes_full_tick_commands(self):
        early = reports(40)
        for report in early:
            report["games"][0].update(overlap_input=True, early_polls=59, revisions=59)
        output = io.StringIO()
        with patch.object(pair, "local_ports", return_value=(1, 2)), \
                patch.object(pair, "run", side_effect=[reports(40, True), early]) as run, \
                contextlib.redirect_stdout(output):
            pair.main(self.args + ["--delay-ms", "40", "--compare", "--overlap-input"])
        self.assertTrue(json.loads(output.getvalue())["overlap_input"])
        for index, call in enumerate(run.await_args_list):
            for cmd in call.args[0]:
                self.assertEqual("--full-ticks" in cmd, index == 0)
                self.assertEqual("--overlap-input" in cmd, index == 1)
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            pair.main(self.args + ["--overlap-input", "--full-ticks"])
        with self.assertRaisesRegex(RuntimeError, "incompatible capture modes"):
            asyncio.run(pair.run([["--loopback"], ["--loopback", "--overlap-input"]], 60))

    def test_compare_runs_both_directions_with_identical_latency(self):
        for delay in (0, 40, 80, 120):
            output = io.StringIO()
            with self.subTest(delay=delay), patch.object(pair, "local_ports", return_value=(1, 2)), \
                    patch.object(pair, "run", side_effect=[reports(delay, True), reports(delay)]) as run, \
                    contextlib.redirect_stdout(output):
                pair.main(self.args + ["--delay-ms", str(delay), "--compare"])
                self.assertEqual(run.await_count, 2)
                for index, call in enumerate(run.await_args_list):
                    cmds, frames = call.args
                    self.assertEqual((len(cmds), frames), (2, 60))
                    for cmd in cmds:
                        self.assertEqual(pair.command_delay(cmd), delay)
                        self.assertEqual("--full-ticks" in cmd, index == 0)
                        self.assertNotIn("--stress", cmd)
                data = json.loads(output.getvalue())
                self.assertFalse(data["gameplay_accepted"])
                self.assertEqual(data["delay_ms"], delay)
                for mode in ("full_ticks", "early_inputs"):
                    arm = data["comparison"][mode]
                    self.assertEqual(arm["delay_ms"], delay)
                    self.assertEqual(arm["delayed_queued"], 24 if delay else 0)
                    self.assertEqual(arm["delayed_delivered"], 20 if delay else 0)
                    self.assertEqual(arm["delayed_peak"], 4 if delay else 0)

    def test_reject_bad_flags_before_opening_sockets(self):
        with patch.object(pair, "local_ports") as ports, contextlib.redirect_stderr(io.StringIO()):
            for extra in (["--delay-ms", "90"], ["--stress", "--delay-ms", "40"],
                          ["--recording","also"], ["--delay-matrix","--delay-ms","0"],
                          ["--delay-matrix","--stress"], ["--delay-matrix","--full-ticks"]):
                with self.assertRaises(SystemExit):
                    pair.main(self.args + extra)
            ports.assert_not_called()
        self.assertEqual(pair.command_delay(["--stress", "--delay-ms", "0"]), 0)

    def test_reject_bad_command_pair_before_startup(self):
        with patch.object(asyncio, "create_subprocess_exec", new_callable=AsyncMock) as start:
            for other in ([], ["--delay-ms"], ["--delay-ms", "80"],
                          ["--delay-ms", "40", "--stress"], ["--delay-ms", "40"]*2):
                with self.assertRaises(RuntimeError):
                    asyncio.run(pair.run([["--loopback", "--delay-ms", "40"], ["--loopback"]+other], 60))
            start.assert_not_awaited()

    def test_check_each_inbound_queue_and_arm(self):
        normal = reports(80)
        pair.validate(normal, 60, "headless-title", delay_ms=80)
        for changes in (dict(delay_ms=40), dict(delayed_queued=True), dict(delayed_delivered=-1),
                        dict(delayed_delivered=13), dict(delayed_delivered=0),
                        dict(delayed_peak=1), dict(delayed_peak=13), dict(delayed_peak=2.0),
                        dict(delayed_queued=320, delayed_delivered=319, delayed_peak=257),
                        dict(reordered=1), dict(dropped=1)):
            bad = reports(80)
            bad[1]["games"][0].update(changes)
            with self.subTest(changes=changes), self.assertRaises(RuntimeError):
                pair.validate(bad, 60, "headless-title", delay_ms=80)
        with self.assertRaises(RuntimeError):
            pair.compare(reports(40, True), normal)
        for field in ("delay_ms", "delayed_queued", "delayed_delivered", "delayed_peak"):
            base = reports(0)
            del base[0]["games"][0][field]
            with self.assertRaises(RuntimeError):
                pair.validate(base, 60, "headless-title")
        base = reports(0)
        base[0]["games"][0]["delayed_queued"] = 1
        with self.assertRaises(RuntimeError):
            pair.validate(base, 60, "headless-title")

    def test_confirmed_output_per_seat_including_silent_and_multi_swap(self):
        for swaps, blocks in ((0, 0), (123, 8*60)):
            data = reports(0)
            for report in data:
                report["games"][0].update(swaps=swaps, tv_blocks=blocks, pad_blocks=blocks)
            pair.validate(data, 60, "headless-title")
        for seat in (0, 1):
            data = reports(0)
            data[seat]["slot"] = bool(seat)
            with self.assertRaisesRegex(RuntimeError, "incorrect peer"):
                pair.validate(data, 60, "headless-title")
            for changes in (dict(swaps=54), dict(swaps=True), dict(swaps=2**32),
                            dict(tv_blocks=301), dict(pad_blocks=-1), dict(presented=False),
                            dict(tv_blocks=299, pad_blocks=299), dict(checksums=True),
                            dict(confirmed=60.0), dict(number=True)):
                data = reports(0)
                data[seat]["games"][0].update(changes)
                with self.subTest(seat=seat, changes=changes), self.assertRaises(RuntimeError):
                    pair.validate(data, 60, "headless-title")
        for changes in (dict(swaps=-1), dict(tv_blocks=481, pad_blocks=481),
                        dict(tv_blocks=300.0, pad_blocks=300.0), dict(tv_blocks=20)):
            data = reports(0)
            for report in data:
                report["games"][0].update(changes)
            with self.subTest(changes=changes), self.assertRaises(RuntimeError):
                pair.validate(data, 60, "headless-title")
        for field in ("swaps", "tv_blocks", "pad_blocks"):
            data = reports(0)
            del data[0]["games"][0][field]
            with self.subTest(field=field), self.assertRaises(RuntimeError):
                pair.validate(data, 60, "headless-title")

    def test_matching_seats_can_hide_mode_and_delay_output_drift(self):
        early = reports(0)
        for report in early:
            report["games"][0]["swaps"] += 1
        with self.assertRaisesRegex(RuntimeError, "swaps"):
            pair.compare(reports(0, True), early)

        def divergent(full, delay):
            data = reports(delay, full)
            if delay == 120:
                for report in data:
                    report["games"][0].update(tv_blocks=301, pad_blocks=301)
            return data
        with self.assertRaisesRegex(RuntimeError, "120 ms changed tv_blocks"):
            pair.delay_matrix(divergent)

    def test_received_hints_need_remote_reads_and_inbound_deliveries(self):
        for receiver in (0, 1):
            data = reports(40)
            sender = data[1-receiver]["games"][0]
            incoming = data[receiver]["games"][0]
            sender["early_polls"] = 3
            incoming["samples"] = 3
            pair.validate(data, 60, "headless-title", delay_ms=40)
            incoming["samples"] = 4
            with self.assertRaisesRegex(RuntimeError, f"slot {receiver}.*polls"):
                pair.validate(data, 60, "headless-title", delay_ms=40)
            sender["early_polls"] = 15
            incoming["samples"] = incoming["delayed_delivered"]
            with self.assertRaisesRegex(RuntimeError, f"slot {receiver}.*deliveries"):
                pair.validate(data, 60, "headless-title", delay_ms=40)


if __name__ == "__main__":
    unittest.main()
