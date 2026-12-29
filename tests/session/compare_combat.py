"""Recheck three scripted peer pairs against one uninterrupted reference."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path

from direct_session import check
import title_pair as pair
import title_reference as ref

MODES = ("baseline", "serial", "worker")


def profile(windows):
    """Raw interval sums only. These steps include driver and output checks."""
    dist = pair.timing_distribution
    return dict(
        replay=dist(sum(r[3:]) for r in windows),
        restore=dist(r[3] for r in windows),
        seven=dist(sum(r[4:]) for r in windows),
        steps=dist(ns for r in windows for ns in r[4:]),
        # Number of observations whose cumulative cost is already over budget
        # after restore, then after each of the seven steps.
        misses_through=[sum(sum(r[3:4+i]) >= pair.DEADLINE_NS for r in windows)
                        for i in range(8)])


def compare(receipts, trace, recording, revision, frames, fight, end, *, stress=False):
    check(type(stress) is bool, "invalid stress setting")
    check(type(fight) is int and type(end) is int and type(frames) is int and
          0 < fight <= end - 7 and end <= frames, "invalid combat interval")
    check(isinstance(receipts, dict) and receipts.keys() == set(MODES), "expected all three modes")
    modes = {}
    for mode in MODES:
        receipt = receipts[mode]
        check(isinstance(receipt, dict) and "peers" in receipt and
              not {"runs", "baseline", "comparison"}.intersection(receipt),
              "expected an individual pair")
        report = ref.review(receipt, trace, recording, revision, frames, fight)
        check(report["stress"] is stress and report["early_inputs"] == (mode != "baseline")
              and report.get("overlap_input", False) == (mode == "worker"), "incorrect capture mode")
        check("depth7_replay_ranges_ns" in report, "need frame locations")
        if mode == "baseline":
            delay = report["delay_ms"]
        else:
            check(delay == report["delay_ms"], "different delays")
            pair.compare(receipts["baseline"]["peers"], receipt["peers"],
                         stress=stress, overlap=mode == "worker")
        games = [p["games"][0] for p in receipt["peers"]]
        # An exclusive head identifies the seven completed ticks [head-7, head).
        seats = [[r for r in game["depth7_windows"] if fight + 7 <= r[0] <= end]
                 for game in games]
        rows = seats[0] + seats[1]
        result = profile(rows)
        result["per_slot"] = [len(s) for s in seats]
        result["excluded"] = sum(len(g["depth7_windows"]) for g in games) - len(rows)
        result["whole_run"] = {k: sum(g[k] for g in games)
                               for k in ("rewinds", "replayed", "rescued", "introduced")}
        if stress:
            # FaultLink reports totals for the entire run, including loading.
            # Do not attribute those counters to the combat interval alone.
            check(delay == 0 and all(g["dropped"] and g["reordered"] for g in games),
                  "missing per-peer loss or reordering")
            result["whole_run"]["faults_by_slot"] = [
                {k: g[k] for k in ("dropped", "reordered")} for g in games]
        modes[mode] = result
    return dict(scope="headless loopback", frames=frames, delay_ms=delay, fight=fight,
                end=end, reference_revision=revision, modes=modes, gameplay_accepted=False,
                **({"stress": True} if stress else {}))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for name in (*MODES, "trace", "recording"):
        ap.add_argument("--"+name, required=True, type=Path)
    ap.add_argument("--revision", required=True)
    ap.add_argument("--stress", action="store_true",
                    help="Require recorded loss and reordering on both peers in every pair")
    for name in ("frames", "fight", "end"):
        ap.add_argument("--"+name, required=True, type=int)
    a = ap.parse_args()
    try:
        receipts = {mode: json.loads(getattr(a, mode).read_bytes()) for mode in MODES}
        print(json.dumps(compare(receipts, a.trace, a.recording, a.revision,
                                 a.frames, a.fight, a.end, stress=a.stress), allow_nan=False, indent=2))
    except (OSError, ValueError, KeyError, IndexError, TypeError, OverflowError,
            RuntimeError, ref.verify.Failed):
        ap.exit(1, "Incomplete or inconsistent local combat evidence. Check each pair separately.\n")


if __name__ == "__main__":
    main()
