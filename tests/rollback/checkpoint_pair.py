"""Start two peers after an identical local route, compare to a third linear engine.

The only shared script ends before the first network tick. Delay is simulated
in whole ticks on UDP loopback. This diagnostic cannot accept a release gate.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import re
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from peers import EXT, POLICIES, match, policy_args
from verify import Failed, benchmark_environment, read_trace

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
        self.newest_delivered = [-1, -1]
        self.pending = {}
        self.totals = [dict(commits=0, samples=0, acks=0, lost_commits=0,
                            scheduled_duplicate_commits=0, jittered_commits=0,
                            delivered_commits=0, delivered_samples=0, delivered_acks=0,
                            duplicated_commits=0, reordered_commits=0)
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
            totals["scheduled_duplicate_commits"] += int(len(delays) == 2)
            totals["jittered_commits"] += int(jitter != 0)
            if delays:
                self.pending[source,tick] = (data, delays, 0)
        if kind != SAMPLE:
            # Exact bytes and delivery schedule of every COMMIT and ACK,
            # including drops. Keep the packets themselves out of reports.
            self.control.update(tick.to_bytes(4, "big") + bytes([source, len(delays), *delays]))
            self.control.update(len(data).to_bytes(2, "big") + data)
        return delays

    def delivered(self, tick, source, data, sent_tick, copy_index):
        """Called after loopback receipt. Unsent tail packets never count."""
        kind = data[0]
        totals = self.totals[source]
        if kind == COMMIT:
            key = (source, sent_tick)
            expected = self.pending.get(key)
            if expected is None:
                raise Failed("unscheduled commit delivery")
            original, delays, index = expected
            if data != original or copy_index != index or tick != sent_tick + delays[index]:
                raise Failed("wrong commit, delivery time or duplicate order")
            if index + 1 == len(delays):
                del self.pending[key]
            else:
                self.pending[key] = (original, delays, index + 1)
            totals["delivered_commits"] += 1
            if copy_index:
                totals["duplicated_commits"] += 1
            else:
                # An older original arriving after a newer original, not
                # merely a duplicate following a subsequent send.
                totals["reordered_commits"] += int(sent_tick < self.newest_delivered[source])
                self.newest_delivered[source] = max(self.newest_delivered[source], sent_tick)
        elif kind == ACK:
            totals["delivered_acks"] += 1
        elif kind == SAMPLE:
            totals["delivered_samples"] += 1
        else:
            raise Failed("unexpected delivered packet")

    def validate(self, early, frames):
        for counts in self.totals:
            if counts["commits"] < frames or counts["samples"] != (frames - 1 if early else 0):
                raise Failed("incomplete input schedule")
            if not counts["delivered_commits"] or (early and not counts["delivered_samples"]):
                raise Failed("missing directional deliveries")
            if self.impaired and (counts["lost_commits"] < 2 or not counts["duplicated_commits"]
                                  or not counts["jittered_commits"] or not counts["reordered_commits"]):
                raise Failed("missing directional fault coverage")


def verify_timing(peer):
    groups = peer["correction_ticks"]
    if not isinstance(groups, list):
        raise Failed("invalid timing groups")
    previous = (0, 0)
    count = replayed = 0
    for g in groups:
        keys = {"replay_depth", "forward_steps", "samples", "p50_ns", "p95_ns",
                "p99_ns", "max_ns", "at_or_over_12_ms"}
        if not isinstance(g, dict) or set(g) != keys or any(type(n) is not int for n in g.values()):
            raise Failed("invalid timing fields")
        depth, advance, n = g["replay_depth"], g["forward_steps"], g["samples"]
        if not (1 <= depth <= 7 and advance in (0, 1) and previous < (depth, advance)
                and n > 0 and 0 <= g["at_or_over_12_ms"] <= n
                and 0 < g["p50_ns"] <= g["p95_ns"] <= g["p99_ns"] <= g["max_ns"] < 2**63):
            raise Failed("invalid timing range")
        for rank, field in ((50, "p50_ns"), (95, "p95_ns"), (99, "p99_ns"), (100, "max_ns")):
            missed = (n * rank + 99) // 100 > n - g["at_or_over_12_ms"]
            if missed != (g[field] >= 12_000_000):
                raise Failed("timing threshold mismatch")
        previous = depth, advance
        count += n
        replayed += depth * n
    if (count, replayed, previous[0]) != (peer["rewinds"], peer["replayed"], peer["deepest"]):
        raise Failed("incomplete timing groups")


def verify_pair(runs, frames):
    if len(runs) != 2 or runs[0]["early"] is not False or runs[1]["early"] is not True:
        raise Failed("expected OFF and ON runs")
    if type(runs[0].get("heap_index")) is not bool or runs[1].get("heap_index") is not runs[0]["heap_index"]:
        raise Failed("missing or mixed heap_index settings between checkpoint arms")
    if any(runs[0][key] != runs[1][key] for key in ("one_way_ms", "scheduled_ticks", "control_schedule")):
        raise Failed("authoritative packet bytes or schedule changed between arms")
    for run in runs:
        if run["differences"] or len(run["peers"]) != 2 or len(run["directions"]) != 2:
            raise Failed("incomplete or differing peers")
        if sum(d[k] for d in run["directions"] for k in
               ("delivered_commits", "delivered_acks", "delivered_samples")) != run["loopback_datagrams"]:
            raise Failed("directional counts differ from loopback receipts")
        for slot, peer in enumerate(run["peers"]):
            incoming = run["directions"][1-slot]
            if (incoming["delivered_commits"] != peer["commits_received"] or
                    incoming["delivered_acks"] != peer["acks_received"]):
                raise Failed(f"peer {slot} packet counts differ from loopback receipts")
            if run["faults"] and (not incoming["duplicated_commits"] or not incoming["reordered_commits"]):
                raise Failed(f"peer {slot} missing observed duplicate or reorder")
            if "correction_ticks" in peer:
                verify_timing(peer)
            if any(type(n) is not int or n < 0 for k, n in peer.items() if k != "correction_ticks"):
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
        for key in ("duplicated_commits", "reordered_commits"):
            if runs[0]["directions"][slot][key] != runs[1]["directions"][slot][key]:
                raise Failed(f"direction {slot} observed different {key}")
        off, on = [r["peers"][slot] for r in runs]
        for key in ("commits_received", "acks_received", "tv_blocks", "gamepad_blocks",
                    "last_row_tick", "max_ticks_without_row", "max_rows_in_tick"):
            if off[key] != on[key]:
                raise Failed(f"peer {slot} changed {key} under identical committed input")
    keys = ("rewinds", "replayed", "stalls", "predicted", "early_used", "max_ticks_without_row")
    return {k: sum(p[k] for p in runs[1]["peers"]) - sum(p[k] for p in runs[0]["peers"])
            for k in keys}


def matrix(paths, expected, bins, image, checkpoint, *, initial=None, save=None, policy=None,
           time_corrections=False, old_drift=False, env=None):
    if env is None:
        env = benchmark_environment(diagnostic=True)
    if old_drift and policy is None:
        raise Failed("old-drift comparison needs its own result arm")
    switch = "--coalesce-old-drift" if old_drift else "--coalesce-late-stick"
    runs, comparisons = [], []
    for delays in SCENARIOS:
        pair = []
        for arm in range(2 if policy is None else 3):
            early = arm > 0
            schedule = Schedule(delays)
            options = [*checkpoint, switch] if arm == 2 else checkpoint
            run = match(paths, expected, min(delays), early, False, bins=bins, image=image,
                        checkpoint=options, scheduler=schedule, initial=initial,
                        time_corrections=time_corrections, env=env)
            if run.get("heap_index") is not (env.get("S4_HEAP_INDEX") == "1"):
                raise Failed("checkpoint heap_index disagrees with reference")
            schedule.validate(early, len(expected))
            run.pop("held_two_extra_ticks")  # specific to peers.py's original injector
            run.update(one_way_ms=delays, scheduled_ticks=schedule.ticks, faults=schedule.impaired,
                       directions=schedule.totals, control_schedule=schedule.control.hexdigest())
            pair.append(run)
            label = ("off", "immediate", POLICIES[switch])[arm]
            print(f"Checked {delays} ms one way, {label}, 2 x {len(expected)} rows", flush=True)
        delta = verify_pair(pair[:2], len(expected))
        if policy is not None:
            other = verify_pair([pair[0], pair[2]], len(expected))
            for peers in zip(*(arm["peers"] for arm in pair)):
                for key in ("first_predictions", "repeat_matches"):
                    if len({p[key] for p in peers}) != 1:
                        raise Failed(f"prediction baseline changed between arms: {key}")
                for key in ("first_early", "prediction_matches", "rescued", "introduced", "both_missed"):
                    if peers[1][key] != peers[2][key]:
                        raise Failed(f"late stick policy changed first guesses: {key}")
            name = "old_drift" if old_drift else "coalesced"
            if old_drift and pair[2].get("late_stick") != POLICIES[switch]:
                raise Failed("missing old-drift trial identity")
            policy.append({"run": pair[2], f"{name}_minus_off": other,
                           f"{name}_minus_immediate": {k: other[k] - delta[k] for k in delta}})
        comparisons.append({"one_way_ms": delays, "on_minus_off": delta})
        runs.extend(pair[:2])
        if save:
            save(runs, comparisons)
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


def progress_note(report):
    """Summarize only the paired partial-title diagnostic. No log strings leave the host."""
    if report.get("heap_index") is not False:
        raise Failed("progress requires a default heap_index checkpoint receipt")
    if (report.get("complete") is not True or report.get("task10_accepted") is not False or
            report.get("scope") != "partial-title checkpoint diagnostic, Python UDP loopback relay, simulated delay" or
            report.get("late_stick") != "immediate" or
            "old_drift_comparison" in report or "stick_comparison" in report):
        raise Failed("expected a finished partial-title comparison")
    revision = report["reference"]["revision"]
    frames, origin = report["frames"], report["origin"]
    runs, comparisons = report["runs"], report["comparisons"]
    if (not re.fullmatch("[0-9a-f]{40}", revision) or type(frames) is not int or not 24 <= frames <= 10000 or
            type(origin) is not int or not 1 <= origin <= 1000000 or
            report["reference"]["from"] != str(origin - 1) or report["reference"]["frames"] != str(origin + frames) or
            len(runs) != 2 * len(SCENARIOS) or len(comparisons) != len(SCENARIOS)):
        raise Failed("inconsistent checkpoint manifest")
    extra, stalls = [], [0, 0]
    for i, delays in enumerate(SCENARIOS):
        pair = runs[2*i:2*i+2]
        for run in pair:
            if run.get("heap_index") is not False:
                raise Failed("unqualified heap_index in baseline matrix")
            if run.get("late_stick", "immediate") != "immediate":
                raise Failed("experimental policy in baseline matrix")
            schedule = Schedule(delays)
            if (tuple(run["one_way_ms"]) != delays or tuple(run["scheduled_ticks"]) != schedule.ticks or
                    run["faults"] is not schedule.impaired or not re.fullmatch("[0-9a-f]{64}", run["control_schedule"])):
                raise Failed("wrong comparison schedule")
            # verify_pair validates timing groups separately. The progress
            # message consumes only the original numeric counters.
            counters = [{k: v for k, v in peer.items() if k != "correction_ticks"}
                        for peer in run["peers"]]
            for counts in [*counters, *run["directions"]]:
                if any(type(n) is not int or not 0 <= n < 10**8 for n in counts.values()):
                    raise Failed("invalid numeric receipt")
            schedule.totals = run["directions"]
            schedule.validate(run["early"], frames)
        delta = verify_pair(pair, frames)
        if tuple(comparisons[i]["one_way_ms"]) != delays or delta != comparisons[i]["on_minus_off"]:
            raise Failed("comparison does not match directional receipts")
        extra.append(delta["replayed"])
        for arm, run in enumerate(pair):
            stalls[arm] += sum(p["stalls"] for p in run["peers"])
    stalls_note = (f"Both settings saw {stalls[0]} stalls." if stalls[0] == stalls[1]
                   else f"Stalls went from {stalls[0]} to {stalls[1]}.")
    total = sum(extra)
    change = (f"{abs(total)} {'more' if total > 0 else 'fewer'} frames" if total else "the same number of frames")
    return (revision, f"All {2*frames*len(runs):,} confirmed rows matched across 12 partial-title runs. "
            f"With early inputs the peers replayed {change} in total. {stalls_note} "
            f"Replay differences at 0, 40, 80 and 120 ms one way were {', '.join(map(str, extra[:4]))}. "
            f"At 40/120 and 120/40 ms with jitter, loss, duplicates and reordering they were {extra[4]} and {extra[5]}. "
            "One-PC UDP relay with scripted samples. Two-PC timing and full matches remain open.")


def record_progress(report, path):
    """Update a single active estimate. Only called on the host after fresh comparisons."""
    revision, note = progress_note(report)
    before = path.read_bytes()
    tracker = json.loads(before)
    key = "live-subframe"
    result = tracker["results"][key]
    if result.get("state") != "active":
        raise Failed("cannot replace a closed, blocked or unstarted check")
    if result.get("revision") == revision and result.get("note") == note:
        return False
    now = datetime.now(timezone.utc).isoformat(timespec="milliseconds").replace("+00:00", "Z")
    if now <= tracker["updated"]:
        raise Failed("tracker is newer than the local clock")
    tracker["updated"] = now
    tracker["results"][key] = dict(state="active", milestone="partial", revision=revision, at=now,
                                   proof="tests/rollback/checkpoint_pair.py", note=note)
    tracker["events"].append(dict(id=key, at=now, source=revision, author="Hero",
                                  name="Early inputs compared across six partial-title links", note=note))
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as target:
        target.write((json.dumps(tracker, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))
    staged = Path(target.name)
    try:
        if path.read_bytes() != before:
            raise Failed("tracker changed during the run")
        staged.replace(path)
    finally:
        staged.unlink(missing_ok=True)
    return True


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
    ap.add_argument("--time-corrections", action="store_true",
                    help="measure each peer's full correction tick by replay depth and forward step")
    policy_args(ap)
    ap.add_argument("--compare", action="store_true", help="also repeat 80 ms without samples and with faults")
    ap.add_argument("--matrix", action="store_true",
                    help="paired OFF/ON on all four delays plus asymmetric jitter, burst loss and reordering")
    ap.add_argument("--record-progress", action="store_true",
                    help="host only, record a completed partial matrix in the local tracker for review")
    comparisons = ap.add_mutually_exclusive_group()
    comparisons.add_argument("--compare-stick", action="store_true",
                    help="add a third arm for late left-stick coalescing on each matrix link")
    comparisons.add_argument("--compare-old-drift", action="store_true",
                             help="compare strict late drift against off and immediate")
    args = ap.parse_args()
    if (args.compare_stick or args.compare_old_drift) and (not args.matrix or args.record_progress):
        ap.error("policy comparisons need --matrix and a private diagnostic report")
    if args.record_progress and not (args.matrix and args.partial_archives):
        ap.error("--record-progress requires --matrix and --partial-archives")
    if args.partial_archives and not args.game:
        ap.error("archive diagnostics require --game")
    if not 1 <= args.origin <= 1000000 or not 24 <= args.frames <= 10000:
        ap.error("use origin 1..1000000 and 24..10000 frames")
    if args.matrix and (args.no_early or args.compare or args.stick_flag or args.ms):
        ap.error("--matrix selects its own delays and both default prediction arms")
    args.ms = args.ms or [80]
    if any(ms not in DELAYS for ms in args.ms):
        ap.error("use 0/40/80/120 ms one-way")
    if args.compare and (args.no_early or 80 not in args.ms):
        ap.error("--compare requires 80 ms and samples")
    if args.stick_flag and (args.no_early or args.compare):
        ap.error("test the experimental arm separately with early samples on")
    if args.report.exists() or (args.matrix and any(
            args.report.with_suffix(f".pair-{i}.partial.json").exists()
            for i in range(1, len(SCENARIOS) + 1))):
        ap.error("use a new report path without existing partial receipts")
    partial = bool(args.partial_archives)
    # Private diagnostics may use the experimental heap. Progress must
    # come from the default allocator, including the reference process.
    env = benchmark_environment(diagnostic=not args.record_progress)
    if args.record_progress:
        root = Path(__file__).resolve().parents[2]
        ledger = root / "tracker/public/verified.json"
        starting_report = ledger.read_bytes()
        def head():
            return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
        revision = head()
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        paths, prefix, both = split(folder, args.script, args.origin, args.frames)
        log = folder / "reference.txt"
        end = args.origin + args.frames
        cmd = [args.bins / ("headless" + EXT), "--image", args.image, "--script", both,
               "--frames", str(end), "--from", str(args.origin - 1), "--log", log]
        checkpoint = ["--from-checkpoint", prefix, str(args.origin)]
        if args.game:
            checkpoint.append(args.game)
            cmd.extend(["--game", args.game])
        if partial:
            checkpoint.append(args.partial_archives)
            cmd.extend(["--probe-update-only", "--probe-base-files", args.partial_archives])
        if args.stick_flag:
            checkpoint.append(args.stick_flag)
        subprocess.run(cmd, check=True, timeout=900, stdin=subprocess.DEVNULL, env=env,
                       creationflags=(subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS)
                       if sys.platform == "win32" else 0)
        meta, rows = read_trace(log, args.origin - 1, end, 0, partial=partial)
        if meta["revision"] == "unknown" or meta["build"] == "unknown":
            raise Failed("configure a revision and build identity before comparing checkpoints")
        initial = [meta["revision"], *meta["build"].split(), *rows[0]]
        expected = rows[1:]
        print(f"Reference ready at {args.origin}, {len(expected)} consecutive swaps", flush=True)
        runs, comparisons = [], []
        cases = [] if args.matrix else [(ms, not args.no_early, False) for ms in args.ms]
        scope = "partial-title" if partial else ("external" if args.game else "synthetic")
        header = {"scope": scope + " checkpoint diagnostic, Python UDP loopback relay, simulated delay",
                  "heap_index": env.get("S4_HEAP_INDEX") == "1",
                  "late_stick": POLICIES.get(args.stick_flag, "immediate"),
                  "task10_accepted": False, "reference": meta, "checkpoint": rows[0],
                  "origin": args.origin, "frames": args.frames}
        if args.matrix:
            policy = [] if args.compare_stick or args.compare_old_drift else None
            if policy is not None:
                header["old_drift_comparison" if args.compare_old_drift else "stick_comparison"] = policy
            def snapshot(checked, deltas):
                # Immutable partial receipts never occupy the final report path.
                path = args.report.with_suffix(f".pair-{len(deltas)}.partial.json")
                with path.open("x", encoding="utf-8") as out:
                    json.dump(dict(header, complete=False, runs=checked, comparisons=deltas), out, indent=2)
            runs, comparisons = matrix(paths, expected, args.bins, args.image, checkpoint,
                                       initial=initial, save=snapshot, policy=policy, old_drift=args.compare_old_drift,
                                       time_corrections=args.time_corrections, env=env)
        if args.compare:
            cases.extend([(80, False, False), (80, True, True)])
        for ms, early, faults in cases:
            run = match(paths, expected, ms, early, faults, bins=args.bins, image=args.image,
                        checkpoint=checkpoint, initial=initial, time_corrections=args.time_corrections, env=env)
            if args.time_corrections:
                for peer in run["peers"]:
                    verify_timing(peer)
            runs.append(run)
            print(f"PASS {ms} ms one way, early={early}, faults={faults}, "
                  f"2 x {args.frames} confirmed, zero differing rows", flush=True)
        report = dict(header, complete=True, runs=runs)
        if args.matrix:
            report.update(comparisons=comparisons)
        with args.report.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, indent=2)
            stream.write("\n")
        if args.record_progress:
            if meta["revision"] != revision or head() != revision or ledger.read_bytes() != starting_report:
                raise Failed("kept private report only because the build, ledger or checkout changed")
            record_progress(report, ledger)


if __name__ == "__main__":
    try:
        main()
    except (OSError, Failed, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Checkpoint verification incomplete: {exc}")
