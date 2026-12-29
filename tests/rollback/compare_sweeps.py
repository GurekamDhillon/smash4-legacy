# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare four matched sweeps in A1 B1 B2 A2 order against one straight run."""
import argparse
import json
from pathlib import Path
import re
import sys

from correction_cost import LIMIT_NS, analyze_sweep, ranked_ms, require


def bottlenecks(rows):
    """Project only the simulation work. Every fixed cost stays with its own trial."""
    def project(row):
        restore, steps = row[4], row[6]
        # Integer arithmetic keeps exactly 12 ms on the failing side of the gate.
        return 10*restore + steps >= 10*LIMIT_NS, 10*(row[8]-steps) + steps >= 10*LIMIT_NS
    worst = max(rows, key=lambda row: row[4] + row[6])
    misses, checked = zip(*(project(row) for row in rows))
    return dict(restore_alone_misses=sum(r[4] >= LIMIT_NS for r in rows),
                projected_misses_at_10x=sum(misses), checked_misses_at_10x=sum(checked),
                worst=dict(frame=worst[0], port=worst[1], trial=worst[2], restore_ns=worst[4],
                           steps_ns=worst[6], capture_ns=worst[5], hash_ns=worst[7],
                           checked_ns=worst[8], full_ns=worst[9]))


def ranked_cycles(values):
    ordered = sorted(values)
    def rank(p):
        return ordered[(len(ordered)*p - 1)//100]
    return dict(samples=len(values), p50=rank(50), p95=rank(95), p99=rank(99), max=rank(100))


def compare(logs, reference, first, stride, repeats, *, allow_cross_revision=False, step_cycles=False):
    require(allow_cross_revision, "ABBA requires --allow-cross-revision")
    require(len(logs) == 4, "expected four sweeps in A B B A order")
    reports, runs, timings = [], [], set()
    for lines in logs:
        report = analyze_sweep(lines, reference, first, 3, stride, repeats,
                               allow_cross_revision=allow_cross_revision)
        if step_cycles:
            require(lines[0] == logs[0][0] and all(
                    line.removesuffix(" prediction=held").endswith(" slices=0 ns steps=7 restore-cycles=1")
                    for line in lines if line.startswith("correction diagnostic ")),
                    "expected identical build headers and step counters without slice profiling")
            require(report["instrumented"] and report.get("seven_step_cycles", {}).get("samples") == report["samples"]
                    and report.get("restore_cycles", {}).get("samples") == report["samples"],
                    "missing thread cycles")
        else:
            require(not report["instrumented"], "profiling changes the measured workload")
        require(report["revision_identified"] and all(
            re.fullmatch(r"[0-9a-fA-F]{7,40}(?:[-_.][\w.-]+)?", report[key])
            for key in ("revision", "reference_revision")), "unidentified revision")
        # analyze_sweep has validated every cost row, reference and prediction.
        rows = [tuple(map(int, line.split()[1:])) for line in lines if line.startswith("cost ")]
        if step_cycles:
            counters = [tuple(map(int, line.split()[1:])) for line in lines if line.startswith("steps ")]
            require([r[:3] for r in rows] == [c[:3] for c in counters], "mismatched step keys")
            # Last eight counters are the seven simulations followed by the restore.
            rows = [r + c[-8:] for r, c in zip(rows, counters)]
        if reports:
            require(report["mode"] == reports[0]["mode"], "mixed digest modes")
            require([r[:4] for r in rows] == [r[:4] for r in runs[0]],
                    "trial keys or input responsiveness differ")
        signature = tuple(r[4:10] for r in rows)
        require(signature not in timings, "duplicate sweep timings")
        timings.add(signature)
        reports.append(report)
        runs.append(rows)

    a, b, second_b, second_a = [r["revision"] for r in reports]
    require(a == second_a and b == second_b and a.casefold() != b.casefold(),
            "expected two distinct revisions in A B B A order")
    # Each trial has the same frame, port, repetition and changed flag.
    pairs = list(zip(runs[0] + runs[3], runs[1] + runs[2]))
    responsive = [pair for pair in pairs if pair[0][3]]

    def summarize(selected):
        result = {}
        if selected:
            result["budget"] = {name: bottlenecks(rows) for name, rows in zip(("A", "B"), zip(*selected))}
            measures = [("load_plus_seven_ms", lambda r: r[4] + r[6]),
                        ("restore_ms", lambda r: r[4]), ("capture_ms", lambda r: r[5]),
                        ("steps_ms", lambda r: r[6]), ("hash_ms", lambda r: r[7]),
                        ("seven_ms", lambda r: r[8]), ("full_ms", lambda r: r[9])]
            if step_cycles:
                measures.extend([("seven_step_cycles", lambda r: sum(r[-8:-1])),
                                 ("restore_cycles", lambda r: r[-1]),
                                 ("load_plus_seven_cycles", lambda r: sum(r[-8:]))])
                measures.extend((f"step_{i+1}_cycles", lambda r, i=i: r[i-8]) for i in range(7))
            for name, measure in measures:
                left, right = zip(*[(measure(x), measure(y)) for x, y in selected])
                wins = sum(x < y for x, y in zip(left, right))
                losses = sum(x > y for x, y in zip(left, right))
                # The two orders cover the same input keys. A win that reverses
                # with run order is weak evidence on a busy machine.
                mid = len(selected)//2
                def direction(i):
                    return (left[i] > right[i]) - (left[i] < right[i])
                outcomes = [direction(i) * direction(i+mid) for i in range(mid)]
                rank = ranked_cycles if name.endswith("_cycles") else ranked_ms
                result[name] = dict(A=rank(left), B=rank(right), A_wins=wins, B_wins=losses,
                                    ties=len(selected)-wins-losses,
                                    A_wins_both=sum(x==1 and direction(i)<0 for i,x in enumerate(outcomes)),
                                    B_wins_both=sum(x==1 and direction(i)>0 for i,x in enumerate(outcomes)),
                                    split=outcomes.count(-1), either_tied=outcomes.count(0))
        return result

    return dict(diagnostic_only=True, instrumented=step_cycles, partial=reports[0]["partial"], mode=reports[0]["mode"],
                reference_revision=reports[0]["reference_revision"], A=a, B=b,
                first=first, stride=stride, repeats=repeats, pairs=len(pairs),
                inert_pairs=len(pairs)-len(responsive), responsive_pairs=len(responsive),
                compared_points=sum(r["compared_points"] for r in reports),
                pooled=summarize(pairs), responsive=summarize(responsive))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--allow-cross-revision", action="store_true", required=True)
    parser.add_argument("--step-cycles", action="store_true", help="require complete counters for all four profiled runs")
    parser.add_argument("logs", nargs=4, type=Path, metavar="LOG")
    parser.add_argument("reference", type=Path)
    for name in ("first", "stride", "repeats"):
        parser.add_argument(name, type=int)
    args = parser.parse_args()
    try:
        print(json.dumps(compare([p.read_text().splitlines() for p in args.logs],
                                 args.reference.read_text().splitlines(), args.first, args.stride,
                                 args.repeats, allow_cross_revision=args.allow_cross_revision,
                                 step_cycles=args.step_cycles)))
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
