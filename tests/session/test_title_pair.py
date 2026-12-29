"""Test title delay receipts and argument forwarding without sockets or subprocesses."""
# SPDX-License-Identifier: GPL-3.0-or-later
import asyncio
import contextlib
import io
import json
import unittest
from unittest.mock import AsyncMock, patch

import title_pair as pair


def reports(delay, full_ticks=False):
    result = []
    for slot in range(2):
        game = dict(number=1, frames=60, commits=60, confirmed=60, acknowledged=60,
                    checksums=1, agreement=True, presented=0, early_inputs=not full_ticks,
                    early_polls=0, revisions=0, samples=0, early=0, first_early=0,
                    first_predictions=2, rescued=0, introduced=0, rewinds=1, replayed=2,
                    dropped=0, reordered=0, delay_ms=delay, delayed_queued=12 if delay else 0,
                    delayed_delivered=10 if delay else 0, delayed_peak=3+slot if delay else 0,
                    transcript="a"*64, controls_digest="b"*64, state_digest="c"*64,
                    output_digest="d"*64)
        empty = dict(samples=0, misses_12ms=0, p50=None, p95=None, p99=None, max=None)
        game.update(depth=2, timed_rewinds=1, depth7_call_ns=dict(empty, with_forward=0),
                    depth7_replay_ns=empty.copy(), depth7_phases_ns=[empty.copy() for _ in range(8)])
        result.append(dict(slot=slot, status="headless-title", profile="vanilla", input="script",
                           playable=False, games=[game]))
    return result


class TitleDelay(unittest.TestCase):
    args = ["--bin-dir", ".", "--image", "img", "--game", "root", "--left", "p1",
            "--right", "p2", "--frames", "60"]

    def test_seven_excludes_the_forward_step_and_counts_a_tie_as_a_miss(self):
        def single(ns):
            return dict(samples=1, misses_12ms=int(ns >= 12_000_000), p50=ns, p95=ns, p99=ns, max=ns)
        game = reports(0)[0]["games"][0]
        game.update(depth=7, replayed=7, depth7_call_ns=dict(single(15_000_000), with_forward=1),
                    depth7_replay_ns=single(12_000_000),
                    depth7_phases_ns=[single(1_500_000) for _ in range(8)])
        pair.validate_timing(game)
        for change in (dict(depth7_replay_ns=single(12_000_001)), dict(timed_rewinds=0),
                       dict(depth7_replay_ns=dict(single(12_000_000), misses_12ms=0)),
                       dict(depth7_phases_ns=game["depth7_phases_ns"][:-1]),
                       dict(depth7_call_ns=dict(single(11_999_999), with_forward=1))):
            with self.subTest(change=change), self.assertRaises(RuntimeError):
                pair.validate_timing(dict(game, **change))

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
            for extra in (["--delay-ms", "90"], ["--stress", "--delay-ms", "40"]):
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


if __name__ == "__main__":
    unittest.main()
