"""Start two peers after an identical local route, compare to a third linear engine.

The only shared script ends before the first network tick. Delay is simulated
in whole ticks on UDP loopback. This diagnostic cannot accept a release gate.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from peers import EXT, match
from verify import Failed, read_trace

DELAYS = (0, 40, 80, 120)
SCENARIOS = [(ms, ms) for ms in DELAYS] + [(40, 120), (120, 40)]
COMMIT, ACK, SAMPLE = 0x10, 0x11, 0x14


class Schedule:
    """Directional faults depend on send tick, never on optional packet count."""
    def __init__(self, delays):
        self.ms = delays
        self.ticks = tuple((ms * 60 + 1000) // 1001 for ms in delays)
        self.impaired = delays[0] != delays[1]
        self.control = hashlib.sha256()
        self.last_due = [-1, -1]
        self.totals = [dict(commits=0, samples=0, acks=0, lost_commits=0,
                            duplicated_commits=0, jittered_commits=0, reordered_commits=0)
                       for _ in delays]

    def __call__(self, tick, source, data):
        kind = data[0]
        if kind not in (COMMIT, ACK, SAMPLE):
            raise Failed("unexpected checkpoint packet")
        totals = self.totals[source]
        totals[{COMMIT: "commits", ACK: "acks", SAMPLE: "samples"}[kind]] += 1
        lag = self.ticks[source]
        phase = (tick + 3 * source) % 19
        jitter = (3 if phase == 4 else int(phase in (1, 12))) if self.impaired else 0
        if self.impaired and phase in (7, 8):
            delays = ()
        elif self.impaired and phase == 14:
            delays = (lag, lag + 1)
        else:
            delays = (lag + jitter,)
        if kind == COMMIT:
            totals["lost_commits"] += int(not delays)
            totals["duplicated_commits"] += int(len(delays) == 2)
            totals["jittered_commits"] += int(jitter != 0)
            if delays:
                due = tick + delays[0]
                totals["reordered_commits"] += int(due < self.last_due[source])
                self.last_due[source] = max(self.last_due[source], due)
        if kind != SAMPLE:
            # Exact bytes and delivery schedule of every COMMIT and ACK,
            # including drops. Keep the packets themselves out of reports.
            self.control.update(tick.to_bytes(4, "big") + bytes([source, len(delays), *delays]))
            self.control.update(len(data).to_bytes(2, "big") + data)
        return delays

    def validate(self, early, frames):
        for counts in self.totals:
            if counts["commits"] < frames or counts["samples"] != (frames - 1 if early else 0):
                raise Failed("incomplete input schedule")
            if self.impaired and (counts["lost_commits"] < 2 or not counts["duplicated_commits"]
                                  or not counts["jittered_commits"] or not counts["reordered_commits"]):
                raise Failed("missing directional fault coverage")


def verify_pair(runs, frames):
    if len(runs) != 2 or runs[0]["early"] is not False or runs[1]["early"] is not True:
        raise Failed("expected OFF and ON runs")
    if any(runs[0][key] != runs[1][key] for key in ("one_way_ms", "scheduled_ticks", "control_schedule")):
        raise Failed("authoritative packet bytes or schedule changed between arms")
    for run in runs:
        if run["differences"] or len(run["peers"]) != 2:
            raise Failed("incomplete or differing peers")
        for slot, peer in enumerate(run["peers"]):
            if any(type(n) is not int or n < 0 for n in peer.values()):
                raise Failed(f"peer {slot} invalid counters")
            if any(peer[k] != frames for k in ("confirmed", "ack", "confirmed_rows")):
                raise Failed(f"peer {slot} missing confirmed rows or acknowledgements")
            if (not peer["rewinds"] <= peer["replayed"] <= 7 * peer["rewinds"] or
                    peer["samples_exact"] > peer["samples_judged"] or
                    peer["early_used"] > peer["predicted"]):
                raise Failed(f"peer {slot} inconsistent replay or hint counts")
            if (peer["last_row_tick"] < frames - 1 or not 1 <= peer["max_rows_in_tick"] <= frames or
                    not 0 <= peer["max_ticks_without_row"] <= peer["last_row_tick"]):
                raise Failed(f"peer {slot} inconsistent confirmation cadence")
            if run["scheduled_ticks"][1-slot] > 7 and not peer["stalls"]:
                raise Failed(f"peer {slot} did not stall at the horizon")
    for slot in (0, 1):
        off, on = [r["peers"][slot] for r in runs]
        for key in ("commits_received", "acks_received", "tv_blocks", "gamepad_blocks",
                    "last_row_tick", "max_ticks_without_row", "max_rows_in_tick"):
            if off[key] != on[key]:
                raise Failed(f"peer {slot} changed {key} under identical committed input")
    keys = ("rewinds", "replayed", "stalls", "predicted", "early_used", "max_ticks_without_row")
    return {k: sum(p[k] for p in runs[1]["peers"]) - sum(p[k] for p in runs[0]["peers"])
            for k in keys}


def matrix(paths, expected, bins, image, checkpoint):
    runs, comparisons = [], []
    for delays in SCENARIOS:
        pair = []
        for early in (False, True):
            schedule = Schedule(delays)
            run = match(paths, expected, min(delays), early, False, bins=bins, image=image,
                        checkpoint=checkpoint, scheduler=schedule)
            schedule.validate(early, len(expected))
            run.pop("held_two_extra_ticks")  # specific to peers.py's original injector
            run.update(one_way_ms=delays, scheduled_ticks=schedule.ticks, faults=schedule.impaired,
                       directions=schedule.totals, control_schedule=schedule.control.hexdigest())
            pair.append(run)
            print(f"Checked {delays} ms one way, early={early}, 2 x {len(expected)} rows", flush=True)
        delta = verify_pair(pair, len(expected))
        comparisons.append({"one_way_ms": delays, "on_minus_off": delta})
        runs.extend(pair)
    return runs, comparisons


def split(folder, route, origin, frames):
    header = "s4 input script 1"
    lines = route.read_text(encoding="ascii").splitlines()
    if not lines or lines[0] != header:
        raise Failed("bad route header")
    prefix, own, kinds = [header], [[header], [header]], {}
    for line in lines[1:]:
        words = line.split("#", 1)[0].split()
        if not words:
            continue
        if len(words) != 10 or words[1] not in ("1", "2"):
            raise Failed("expected a two-player route")
        if int(words[0]) < origin:
            prefix.append(" ".join(words))
            kinds[int(words[1])] = words[2]
    if len(kinds) != 2 or "none" in kinds.values():
        raise Failed("both pads must be connected before networking starts")
    both = prefix.copy()
    # Replace all future route rows. Exercise different input edges on each
    # pad and compare independent corrected outputs, without ever pressing Start.
    for tick in range(frames):
        for slot in range(2):
            if tick % (3 + slot):
                continue
            index = tick // (3 + slot)
            button = ("none", "a", "none", "b")[index % 4]
            x = (85, 0, -85, 0)[index % 4] * (1 if slot == 0 else -1)
            pad = f"{slot + 1} {kinds[slot + 1]} {button} {x} 0 0 0 0 0"
            own[slot].append(f"{tick} {pad}")
            both.append(f"{origin + tick} {pad}")
    paths = [folder / name for name in ("left.txt", "right.txt", "prefix.txt", "linear.txt")]
    for path, rows in zip(paths, [*own, prefix, both]):
        path.write_text("\n".join(rows) + "\n", encoding="ascii")
    return paths[:2], paths[2], paths[3]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for key in ("bins", "image", "script", "report"):
        ap.add_argument("--" + key, required=True, type=Path)
    ap.add_argument("--origin", required=True, type=int)
    ap.add_argument("--frames", type=int, default=36)
    ap.add_argument("--game", type=Path)
    ap.add_argument("--partial-archives", type=Path)
    ap.add_argument("--ms", type=int, nargs="+")
    ap.add_argument("--no-early", action="store_true")
    ap.add_argument("--coalesce-late-stick", action="store_true",
                    help="experimental replay policy, never changes authoritative corrections")
    ap.add_argument("--compare", action="store_true", help="also repeat 80 ms without samples and with faults")
    ap.add_argument("--matrix", action="store_true",
                    help="paired OFF/ON on all four delays plus asymmetric jitter, burst loss and reordering")
    args = ap.parse_args()
    if args.partial_archives and not args.game:
        ap.error("archive diagnostics require --game")
    if not 1 <= args.origin <= 1000000 or not 24 <= args.frames <= 10000:
        ap.error("use origin 1..1000000 and 24..10000 frames")
    if args.matrix and (args.no_early or args.compare or args.coalesce_late_stick or args.ms):
        ap.error("--matrix selects its own delays and both default prediction arms")
    args.ms = args.ms or [80]
    if any(ms not in DELAYS for ms in args.ms):
        ap.error("use 0/40/80/120 ms one-way")
    if args.compare and (args.no_early or 80 not in args.ms):
        ap.error("--compare requires 80 ms and samples")
    if args.coalesce_late_stick and (args.no_early or args.compare):
        ap.error("test the experimental arm separately with early samples on")
    if args.report.exists():
        ap.error("use a new report path")
    partial = bool(args.partial_archives)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        paths, prefix, both = split(folder, args.script, args.origin, args.frames)
        log = folder / "reference.txt"
        end = args.origin + args.frames
        cmd = [args.bins / ("headless" + EXT), "--image", args.image, "--script", both,
               "--frames", str(end), "--from", str(args.origin), "--log", log]
        checkpoint = ["--from-checkpoint", prefix, str(args.origin)]
        if args.game:
            checkpoint.append(args.game)
            cmd.extend(["--game", args.game])
        if partial:
            checkpoint.append(args.partial_archives)
            cmd.extend(["--probe-update-only", "--probe-base-files", args.partial_archives])
        if args.coalesce_late_stick:
            checkpoint.append("--coalesce-late-stick")
        subprocess.run(cmd, check=True, timeout=900)
        meta, expected = read_trace(log, args.origin, end, 0, partial=partial)
        print(f"Reference ready at {args.origin}, {len(expected)} consecutive swaps", flush=True)
        runs, comparisons = [], []
        cases = [] if args.matrix else [(ms, not args.no_early, False) for ms in args.ms]
        if args.matrix:
            runs, comparisons = matrix(paths, expected, args.bins, args.image, checkpoint)
        if args.compare:
            cases.extend([(80, False, False), (80, True, True)])
        for ms, early, faults in cases:
            run = match(paths, expected, ms, early, faults, bins=args.bins, image=args.image,
                        checkpoint=checkpoint)
            runs.append(run)
            print(f"PASS {ms} ms one way, early={early}, faults={faults}, "
                  f"2 x {args.frames} confirmed, zero differing rows", flush=True)
        scope = "partial-title" if partial else ("external" if args.game else "synthetic")
        report = {"scope": scope + " checkpoint diagnostic, UDP loopback, simulated delay",
                  "late_stick": "coalesce" if args.coalesce_late_stick else "immediate",
                  "task10_accepted": False, "reference": meta, "runs": runs}
        if args.matrix:
            report.update(origin=args.origin, frames=args.frames, comparisons=comparisons)
        with args.report.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, indent=2)
            stream.write("\n")


if __name__ == "__main__":
    try:
        main()
    except (OSError, Failed, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Checkpoint verification incomplete: {exc}")
