"""Offline checkpoint scheduler and transcript verification. No peers or sockets."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import MagicMock, patch

import checkpoint_pair as cp
import peers


def exercise(schedule, early, frames=36, omit=None):
    queue = []
    def send(tick, slot, data):
        for index, delay in enumerate(schedule(tick, slot, data)):
            queue.append((tick+delay,slot,data,tick,index))
    for tick in range(frames):
        for slot in (0, 1):
            send(tick, slot, bytes([cp.COMMIT, tick]))
            if early and tick+1 < frames:
                send(tick, slot, bytes([cp.SAMPLE, tick+1]))
            send(tick, slot, bytes([cp.ACK, tick]))
    for row in sorted(queue,key=lambda row: row[0]):
        if omit is None or not omit(*row):
            schedule.delivered(*row)
    schedule.validate(early, frames)
    return len(queue)


class Schedules(unittest.TestCase):
    def test_policy_flags(self):
        strict = "--coalesce-old-drift"
        loose = "--coalesce-late-stick"
        self.assertEqual(peers.split_policy([strict], True), ([], [strict]))
        self.assertEqual(peers.split_policy(["prefix", loose], True), (["prefix"], [loose]))
        for flags in ([strict, loose], [loose, strict], [strict, strict], [strict, "prefix"]):
            with self.assertRaises(cp.Failed):
                peers.split_policy(flags, True)
        with self.assertRaises(cp.Failed):
            peers.split_policy([strict], False)
        base = ["cp", "--bins", "b", "--image", "i", "--script", "s", "--report", "r", "--origin", "30"]
        for flags in ([strict, loose], [strict, "--no-early"], [strict, "--matrix"],
                      ["--compare-old-drift"], ["--matrix", "--compare-old-drift", "--record-progress"],
                      ["--matrix", "--compare-stick", "--compare-old-drift"]):
            with patch("sys.argv", base+flags), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as err:
                cp.main()
            self.assertEqual(err.exception.code, 2)

    def test_standalone_policy(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "peers.json"
            argv = ["peers", "--coalesce-old-drift", "--report", str(path), "--time-corrections"]
            with patch("sys.argv", argv), patch.object(peers, "scripts", return_value=([], {}, [])), \
                    patch.object(peers, "match", return_value={"scheduled_ticks": 5}) as run, \
                    contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(peers.main(), 0)
            self.assertEqual(json.loads(path.read_text())["late_stick"], "coalesce-old-drift")
            self.assertEqual(run.call_count, 6)
            for call in run.call_args_list:
                self.assertTrue(call.kwargs["time_corrections"])
                self.assertEqual(call.kwargs["checkpoint"], ["--coalesce-old-drift"] if call.args[3] else [])

    def test_old_drift_identity(self):
        ack = ["P", "coalesce-old-drift"]
        with patch.object(peers, "read", side_effect=[ack, ack]):
            peers.verify_old_drift([0, 1])
        for wrong in (["P","coalesce"], ["S","00"], [*ack,"extra"]):
            with patch.object(peers, "read", side_effect=[ack,wrong]), self.assertRaises(cp.Failed):
                peers.verify_old_drift([0, 1])

    def test_first_guess_not_replays(self):
        stats = dict(predicted=15, first_predictions=8, first_early=4, early_used=10,
                     prediction_matches=5, repeat_matches=4, rescued=2, introduced=1, both_missed=2)
        peers.validate_predictions(stats,8,True)
        for k in stats:
            with self.assertRaises(cp.Failed):
                peers.validate_predictions({**stats,k:-1},8,True)
        for k,v in (("prediction_matches",4),("repeat_matches",3),("first_predictions",9),
                    ("first_early",2),("early_used",3),("early_used",16),("predicted",7)):
            with self.assertRaises(cp.Failed):
                peers.validate_predictions({**stats,k:v},8,True)
        with self.assertRaises(cp.Failed):
            peers.validate_predictions(stats,8,False)
        with self.assertRaises(cp.Failed):
            peers.validate_predictions({**stats,"both_missed":6,"prediction_matches":1,"repeat_matches":0},8,True)

    def test_faults_must_arrive_in_both_directions(self):
        for source in (0,1):
            for fault in ("duplicate","reorder"):
                schedule = cp.Schedule((40,120))
                def omit(tick, slot, data, sent, index):
                    return slot == source and data[0] == cp.COMMIT and (
                        bool(index) if fault == "duplicate" else (sent + 3*slot)%19 == 4)
                with self.assertRaisesRegex(cp.Failed, "directional fault coverage"):
                    exercise(schedule,False,omit=omit)
                self.assertGreater(schedule.totals[source]["scheduled_duplicate_commits"],0)
                field = "duplicated_commits" if fault == "duplicate" else "reordered_commits"
                self.assertEqual(schedule.totals[source][field],0)
                self.assertGreater(schedule.totals[1-source][field],0)

    def test_duplicate_requires_prior_matching_original(self):
        s = cp.Schedule((40,120))
        packet = bytes([cp.COMMIT,14])
        self.assertEqual(s(14,0,packet), (3,4))
        with self.assertRaises(cp.Failed):
            s.delivered(18,0,packet,14,1)
        s.delivered(17,0,packet,14,0)
        with self.assertRaises(cp.Failed):
            s.delivered(18,0,packet+b"!",14,1)
        self.assertEqual(s.totals[0]["duplicated_commits"],0)
        s.delivered(18,0,packet,14,1)
        self.assertEqual(s.totals[0]["duplicated_commits"],1)
        self.assertEqual(s.totals[0]["reordered_commits"],0)
        with self.assertRaises(cp.Failed):
            s.delivered(18,0,packet,14,1)

    def test_directions(self):
        for ms in cp.SCENARIOS:
            off, on = cp.Schedule(ms), cp.Schedule(ms)
            exercise(off, False)
            exercise(on, True)
            self.assertEqual(off.control.digest(), on.control.digest())
            for before, after in zip(off.totals, on.totals):
                self.assertEqual(before["samples"], 0)
                self.assertEqual(after["samples"], 35)
                self.assertEqual(before["lost_commits"] > 0, ms[0] != ms[1])
            on(37, 1, b"\x11")
            self.assertNotEqual(off.control.digest(), on.control.digest())

    def test_deterministic_burst_and_overtake(self):
        for source in (0, 1):
            scheduler = cp.Schedule((40, 120))
            start = 4 - source*3
            deliveries = [scheduler(t, source, b"\x10") for t in range(start, start+11)]
            self.assertGreater(deliveries[0][0], deliveries[1][0]+1)
            self.assertEqual(deliveries[3:5], [(), ()])
            self.assertEqual(len(deliveries[-1]), 2)
            self.assertEqual(min(d[0] for d in deliveries if d), (3,8)[source])
            with self.assertRaises(cp.Failed):
                scheduler.validate(True, 36)

    def test_single_route(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            route = folder / "route.txt"
            route.write_text("s4 input script 1\n0 1 gamecube none 0 0 0 0 0 0\n"
                             "0 2 pro none 0 0 0 0 0 0\n10 1 gamecube plus 0 0 0 0 0 0\n")
            own, prefix, both = cp.split(folder, route, 10, 36)
            self.assertNotIn("plus", both.read_text())
            self.assertEqual(len(prefix.read_text().splitlines()), 3)
            for i, path in enumerate(own):
                rows = [row.split() for row in path.read_text().splitlines()[1:]]
                self.assertEqual([int(r[0]) for r in rows], list(range(0,36,3+i)))
                self.assertTrue(all(int(r[1]) == i+1 for r in rows))

    @patch.dict(os.environ, S4_HEAP_INDEX="0")
    def test_matrix(self):
        expected = [None]*36
        paths = ["left", "right"]
        def fake(inputs, reference, ms, early, faults, *, scheduler, **kwargs):
            self.assertIs(paths, inputs)
            self.assertIs(expected, reference)
            self.assertFalse(faults)
            self.assertEqual(ms, min(scheduler.ms))
            receipts = exercise(scheduler, early)
            results = [dict(confirmed=36, ack=36, confirmed_rows=36, max_rows_in_tick=1,
                            max_ticks_without_row=8, last_row_tick=43, rewinds=2,
                            replayed=5-int(early), stalls=1, predicted=10, early_used=int(early),
                            first_predictions=10, repeat_matches=7, first_early=int(early),
                            prediction_matches=7, rescued=0, introduced=0, both_missed=3,
                            samples_exact=0, samples_judged=int(early),
                            commits_received=d["delivered_commits"], acks_received=d["delivered_acks"],
                            tv_blocks=200,gamepad_blocks=200)
                       for d in reversed(scheduler.totals)]
            return dict(early=early, differences=0, peers=results, held_two_extra_ticks=0,
                        heap_index=kwargs["env"].get("S4_HEAP_INDEX") == "1",
                        loopback_datagrams=receipts)
        with patch.object(cp,"match",side_effect=fake), contextlib.redirect_stdout(io.StringIO()):
            runs, comparisons = cp.matrix(paths, expected, None, None, [])
        self.assertEqual((len(runs),len(comparisons)), (12,6))
        with patch.object(cp,"match",side_effect=fake), contextlib.redirect_stdout(io.StringIO()):
            indexed, _ = cp.matrix(paths, expected, None, None, [], env={"S4_HEAP_INDEX": "1"})
        self.assertTrue(all(run["heap_index"] is True for run in indexed))
        with self.assertRaisesRegex(cp.Failed, "heap_index"):
            cp.verify_pair([runs[0], indexed[1]], 36)
        for marker in ({}, {"heap_index": 0}):
            arm = {k:v for k,v in runs[1].items() if k != "heap_index"}
            with self.assertRaisesRegex(cp.Failed, "heap_index"):
                cp.verify_pair([runs[0], {**arm, **marker}], 36)
        policy=[]
        with patch.object(cp,"match",side_effect=fake) as call, contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(cp.matrix(paths,expected,None,None,[],policy=policy),(runs,comparisons))
            self.assertEqual([args.kwargs["checkpoint"] for args in call.call_args_list],
                             [[],[],["--coalesce-late-stick"]]*6)
        strict = []
        def acknowledged(*args, **kwargs):
            run = fake(*args, **kwargs)
            if "--coalesce-old-drift" in kwargs["checkpoint"]:
                run["late_stick"] = "coalesce-old-drift"
            return run
        with patch.object(cp,"match",side_effect=acknowledged) as call, contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(cp.matrix(paths,expected,None,None,[],policy=strict,old_drift=True),(runs,comparisons))
            self.assertEqual([args.kwargs["checkpoint"] for args in call.call_args_list],
                             [[],[],["--coalesce-old-drift"]]*6)
        self.assertEqual(len(strict),6)
        self.assertTrue(all(d["old_drift_minus_immediate"]["replayed"]==0 for d in strict))
        with patch.object(cp,"match",side_effect=fake), contextlib.redirect_stdout(io.StringIO()), self.assertRaises(cp.Failed):
            cp.matrix(paths,expected,None,None,[],policy=[],old_drift=True)
        self.assertEqual(len(policy),6)
        self.assertTrue(all(d["coalesced_minus_immediate"]["replayed"]==0 for d in policy))
        self.assertTrue(all(c["on_minus_off"]["replayed"] == -2 for c in comparisons))
        report = dict(complete=True, task10_accepted=False, origin=3000, frames=36, heap_index=False,
                      scope="partial-title checkpoint diagnostic, Python UDP loopback relay, simulated delay",
                      late_stick="immediate", reference={"revision":"a"*40,"from":"2999","frames":"3036",
                                                       "script":"private","build":"private"},
                      runs=runs, comparisons=comparisons)
        for extra in (dict(heap_index=True, runs=indexed), dict(heap_index=0), dict(runs=indexed)):
            with self.assertRaisesRegex(cp.Failed, "heap_index"):
                cp.progress_note({**report, **extra})
        for extra in (dict(old_drift_comparison=strict), dict(stick_comparison=policy),
                      dict(late_stick="coalesce-old-drift"), dict(runs=[runs[0],strict[0]["run"],*runs[2:]])):
            with self.assertRaises(cp.Failed):
                cp.progress_note({**report,**extra})
        timed = copy.deepcopy(report)
        for run in timed["runs"]:
            for peer in run["peers"]:
                peer["deepest"] = peer["replayed"] - 1
                rows = [(0, 1, 0, 150), (1, peer["deepest"], 1, 12000000)]
                peer["correction_ticks"] = peers.correction_summary(rows, peer)
        self.assertEqual(cp.progress_note(timed), cp.progress_note(report))
        timed["runs"][0]["peers"][0]["correction_ticks"].pop()
        with self.assertRaises(cp.Failed):
            cp.progress_note(timed)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "verified.json"
            tracker = dict(updated="2020-01-01T00:00:00.000Z", events=[],
                           results={"live-subframe":{"state":"active","milestone":"integration"}})
            path.write_text(json.dumps(tracker))
            self.assertTrue(cp.record_progress(report, path))
            before = path.read_bytes()
            self.assertFalse(cp.record_progress(report, path))
            self.assertNotIn(b"private", before)
            tracker = json.loads(before)
            result = tracker["results"]["live-subframe"]
            self.assertIn("864 confirmed rows",result["note"])
            self.assertEqual((result["state"],result["milestone"]),("active","partial"))
            for bad in [dict(complete=False), dict(task10_accepted=True), dict(runs=runs[2:]),
                        dict(scope="synthetic"), dict(comparisons=comparisons[::-1])]:
                with self.assertRaises(cp.Failed):
                    cp.record_progress({**report,**bad}, path)
            self.assertEqual(before, path.read_bytes())
            result["state"] = "pass"
            path.write_text(json.dumps(tracker))
            with self.assertRaises(cp.Failed):
                cp.record_progress(report,path)
        for slot in (0,1):
            for key in ("duplicated_commits","reordered_commits","delivered_acks","delivered_commits"):
                pair = copy.deepcopy(runs[-2:])
                pair[1]["directions"][slot][key] = 0
                with self.assertRaises(cp.Failed):
                    cp.verify_pair(pair,36)
        for slot in (0,1):
            for key in ("ack","confirmed","confirmed_rows","max_rows_in_tick","last_row_tick"):
                pair = copy.deepcopy(runs[:2])
                pair[1]["peers"][slot][key] = 0
                with self.assertRaises(cp.Failed):
                    cp.verify_pair(pair,36)
        pair = copy.deepcopy(runs[:2])
        pair[0]["control_schedule"] = "unexpected"
        with self.assertRaises(cp.Failed):
            cp.verify_pair(pair,36)
        for key,value in (("commits_received", 20), ("replayed", 1), ("samples_exact", 2),
                          ("max_ticks_without_row", 6), ("stalls", -1)):
            pair = copy.deepcopy(runs[:2])
            pair[1]["peers"][1][key] = value
            with self.assertRaises(cp.Failed):
                cp.verify_pair(pair,36)

    def test_row_gaps_and_duplicates(self):
        rows = [["100","1","a","b","c","d"],["101","2","e","f","g","h"]]
        def trial(fault_slot=-1, wrong_row=""):
            def peer(slot):
                p = MagicMock()
                p.poll.return_value = p.wait.return_value = 0
                second = wrong_row if slot == fault_slot else "101 2 e f g h"
                p.stdout = io.StringIO("S 10\nA 0\nS 10\nH 100 1 a b c d\nH "+second+
                                       "\nA 2\nS 10\nD 2 2 0 0 0 0 0 0 0 0 2 1 10 10 0 0 0 0 0 0 0\n")
                return p
            sock = MagicMock()
            sock.__enter__.return_value = sock
            sock.send.return_value = 1
            sock.recv.return_value = b"\x10"
            with patch.object(peers.socket,"socket",return_value=sock), \
                    patch.object(peers.subprocess,"Popen",side_effect=[peer(0),peer(1)]) as launched, \
                    patch.object(peers.threading,"Timer"):
                schedule = cp.Schedule((0,0))
                env = {"S4_HEAP_INDEX": "1"}
                result = peers.match(["a","b"],rows,0,False,False,scheduler=schedule,env=env)
                self.assertEqual([call.kwargs["env"] for call in launched.call_args_list], [env, env])
                self.assertIs(result["heap_index"], True)
                self.assertEqual([d["delivered_commits"] for d in schedule.totals], [2,2])
                return result
        for p in trial()["peers"]:
            self.assertEqual(p["max_rows_in_tick"], 2)
            self.assertEqual(p["max_ticks_without_row"], 1)
            self.assertEqual(p["confirmed_rows"], 2)
        for slot in (0,1):
            for text in ("100 1 a b c d", "102 2 e f g h", "101 2 e f g X"):
                with self.assertRaises(cp.Failed):
                    trial(slot,text)


if __name__ == "__main__":
    unittest.main()
