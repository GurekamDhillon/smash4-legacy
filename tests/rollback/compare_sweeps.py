# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare four unprofiled match sweeps in A1 B1 B2 A2 order against one straight run."""
import argparse
import json
from pathlib import Path
import re
import sys

from correction_cost import analyze_sweep, ranked_ms, require


def compare(logs, reference, first, stride, repeats, *, allow_cross_revision=False):
    require(allow_cross_revision, "ABBA requires --allow-cross-revision")
    require(len(logs) == 4, "expected four sweeps in A B B A order")
    reports, runs, timings = [], [], set()
    for lines in logs:
        report = analyze_sweep(lines, reference, first, 3, stride, repeats,
                               allow_cross_revision=allow_cross_revision)
        require(not report["instrumented"], "profiling changes the measured workload")
        require(report["revision_identified"] and all(
            re.fullmatch(r"[0-9a-fA-F]{7,40}(?:[-_.][\w.-]+)?", report[key])
            for key in ("revision", "reference_revision")), "unidentified revision")
        # analyze_sweep has validated every cost row, reference and prediction.
        rows = [tuple(map(int, line.split()[1:])) for line in lines if line.startswith("cost ")]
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
            for name, measure in (("load_plus_seven_ms", lambda r: r[4] + r[6]),
                                  ("steps_ms", lambda r: r[6]), ("seven_ms", lambda r: r[8])):
                left, right = zip(*[(measure(x), measure(y)) for x, y in selected])
                wins = sum(x < y for x, y in zip(left, right))
                losses = sum(x > y for x, y in zip(left, right))
                result[name] = dict(A=ranked_ms(left), B=ranked_ms(right), A_wins=wins, B_wins=losses,
                                    ties=len(selected)-wins-losses)
        return result

    return dict(diagnostic_only=True, partial=reports[0]["partial"], mode=reports[0]["mode"],
                reference_revision=reports[0]["reference_revision"], A=a, B=b,
                first=first, stride=stride, repeats=repeats, pairs=len(pairs),
                inert_pairs=len(pairs)-len(responsive), responsive_pairs=len(responsive),
                compared_points=sum(r["compared_points"] for r in reports),
                pooled=summarize(pairs), responsive=summarize(responsive))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--allow-cross-revision", action="store_true", required=True)
    parser.add_argument("logs", nargs=4, type=Path, metavar="LOG")
    parser.add_argument("reference", type=Path)
    for name in ("first", "stride", "repeats"):
        parser.add_argument(name, type=int)
    args = parser.parse_args()
    try:
        print(json.dumps(compare([p.read_text().splitlines() for p in args.logs],
                                 args.reference.read_text().splitlines(), args.first, args.stride,
                                 args.repeats, allow_cross_revision=args.allow_cross_revision)))
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
