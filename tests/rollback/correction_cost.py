"""Summarize correction_cost diagnostic logs against a straight headless reference."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import itertools
from pathlib import Path
import re
from statistics import median
import sys

FIELDS = ("restore", "capture", "steps", "hash", "seven", "full", "loaded", "saved", "switches")
PARTIAL = "diagnostic incomplete base title"
ROW = re.compile(r"\d+ \d+(?: [0-9A-F]{16}){4}")
LIMIT_NS = 12_000_000


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def analyze(lines, reference, first, windows, stride, repeats, *, allow_cross_revision=False):
    require(windows > 0 and repeats > 0 and first >= 0 and stride >= 8 and
            windows * repeats <= 10000, "invalid diagnostic range")
    starts = range(first, first + windows * stride, stride)
    frames = [f + i for f in starts for i in range(8)]
    expected = list(itertools.product(starts, range(1, repeats + 1), (1, 2)))
    partial = bool(reference and reference[0] == PARTIAL)
    if partial:
        reference = reference[1:]
    require(len(reference) >= 13 and reference[0] == "s4 frame log 1" and
            reference[10] == "frame pictures memory threads drawn heard" and reference[-1] == "complete",
            "incomplete reference")
    require(re.fullmatch(r"restores \d+ different 0", reference[-2]), "reference restore failure")
    start = re.fullmatch(r"from (\d+)", reference[7])
    end = re.fullmatch(r"frames (\d+)", reference[8])
    require(start and end and reference[9] == "system_functions_missing 0", "invalid reference settings")
    lo, hi = int(start[1]), int(end[1])
    require(hi - lo == len(reference)-13 and lo <= frames[0] and frames[-1] < hi, "reference range")
    for n, row in enumerate(reference[11:-2], lo):
        require(ROW.fullmatch(row) and row.startswith(f"{n} "), f"invalid reference frame {n}")
    require(bool(lines and lines[0] == PARTIAL) == partial, "diagnostic title mismatch")
    if partial:
        lines = lines[1:]
    require(len(lines) >= 2 and lines[-1] == "complete diagnostic only", "incomplete diagnostic")
    match = re.fullmatch(r"correction diagnostic revision=([\w.-]+) mode=(FULL|VERIFY|CACHED|WATCH|WATCH_VERIFY) slices=([01]) ns( steps=7)?( prediction=held)?",
                         lines[0])
    require(match, "unknown diagnostic header")
    revision, mode, slices, profile, held = match.groups()
    require(not held or first > 0, "held prediction requires a preceding tick")
    source = re.fullmatch(r"revision ([\w.-]+)", reference[1])
    require(source, "missing reference revision")
    reference_revision = source[1]
    require(revision == reference_revision or allow_cross_revision,
            "diagnostic and reference revisions differ (use --allow-cross-revision for a comparison)")
    samples, refs, responses = [], [], 0
    corrections = []
    values = {key: [] for key in FIELDS}
    totals = None
    buckets = []
    step_rows = []
    pending = None
    for line in lines[1:-1]:
        if pending:
            require(re.fullmatch(r"steps(?: [0-9]{1,20}){17}",line), "missing seven-step record")
            tick, player, attempt, *fields = map(int,line.split()[1:])
            require((tick,player,attempt) == pending, "wrong step trial")
            wall, cycles = fields[:7], fields[7:]
            require(min(wall) > 0 and sum(wall) == values["steps"][-1] and max(cycles) < 2**64,
                    "inconsistent step costs")
            step_rows.append((pending,wall,cycles))
            pending = None
        elif line.startswith("reference "):
            row = line[10:]
            require(len(refs) < len(frames), "extra reference")
            f = frames[len(refs)]
            require(reference[11 + f - lo] == row, f"different straight frame {f}")
            refs.append(f)
        elif re.fullmatch(r"cost(?: [0-9]{1,20}){13}", line):
            f, port, trial, changed, *nums = map(int, line.split()[1:])
            restore, capture, steps, hashing, seven, full = nums[:6]
            require(changed in (0,1) and max(nums) < 2**64 and min(restore, capture, steps, hashing) > 0 and
                    restore + capture + steps + hashing <= seven < full,
                    "inconsistent correction metrics")
            responses += changed
            if changed:
                corrections.append((restore + steps, f, port, trial, restore, steps, capture, hashing, seven, full))
            samples.append((f,trial,port))
            if profile:
                pending = (f,port,trial)
            for name, value in zip(FIELDS, nums):
                values[name].append(value)
        elif re.fullmatch(r"slices \d+ \d+", line) and slices == "1" and totals is None:
            totals = [int(x) for x in line.split()[1:]]
        elif re.fullmatch(r"bucket \d+ [0-9A-F]{8} [0-9A-F]{8} \d+ \d+", line) and totals:
            buckets.append(tuple(map(int, line.split()[-2:])))
        else:
            raise ValueError("unexpected diagnostic row")
    require(not pending, "missing seven-step record")
    require(samples == expected and refs == frames, "missing or unordered correction measurements")
    require((slices == "1") == bool(totals), "missing slice counters")
    if totals:
        require(totals[0] == sum(values["switches"]) and 0 < totals[1] <= sum(values["steps"])
                and 0 < len(buckets) <= 40 and sum(n for n, _ in buckets) <= totals[0]
                and sum(t for _, t in buckets) <= totals[1], "inconsistent slice counters")
    # A deliberately wrong stick can leave the game unchanged (menus, hitlag).
    # Preserve those timings but distinguish an inert replay from a correction.
    summary = dict(revision=revision, reference_revision=reference_revision,
                   prediction="held" if held else "opposite_x",
                   cross_revision=revision != reference_revision,
                   revision_identified="unknown" not in (revision, reference_revision),
                   mode=mode, instrumented=bool(totals or profile), partial=partial, samples=len(samples),
                   changed=responses, inert=len(samples)-responses, reference_frames=len(frames),
                   compared_points=len(samples)*8, corrected_points=responses*8)
    if profile:
        def distribution(data):
            # Zero is reserved for an unavailable thread counter.
            ordered = sorted(x for x in data if x)
            size = len(ordered)
            def rank(p):
                return ordered[(size*p - 1)//100] if size else None
            return dict(samples=size,p50=rank(50),p95=rank(95),p99=rank(99),max=rank(100))
        by_step = []
        for i in range(7):
            (frame,port,trial),wall,cycles = max(step_rows,key=lambda row: row[1][i])
            by_step.append(dict(step=i+1,wall_ns=distribution(row[1][i] for row in step_rows),
                                thread_cycles=distribution(row[2][i] for row in step_rows),
                                worst=dict(frame=frame+i, start=frame, port=port, trial=trial,
                                           ns=wall[i],thread_cycles=cycles[i] or None)))
        summary["step_profile"] = by_step
    # Same nearest-rank rule as profile_replay.py. Pair fields before sorting:
    # seven also includes six captures, seven hashes and timer overhead.
    ordered = sorted(r + s for r, s in zip(values["restore"], values["steps"]))
    n = len(ordered)
    def quantile(p):
        return ordered[(n*p + 99)//100 - 1] / 1_000_000
    summary["load_plus_seven_ms"] = dict(
        samples=n, min=ordered[0]/1_000_000, p50=quantile(50), p95=quantile(95),
        p99=quantile(99), max=ordered[-1]/1_000_000,
        at_or_over_12=sum(ns >= LIMIT_NS for ns in ordered))
    # Keep the individual stage costs of the same trial together. An inert
    # prediction or a fast port must not disguise slow responsive corrections.
    summary["responsive_by_port"] = {}
    for port in (1, 2):
        rows = sorted(row for row in corrections if row[2] == port)
        if not rows:
            continue
        def sample(row):
            total, frame, _, trial, restore, steps, capture, hashing, seven, full = row
            return dict(frame=frame, trial=trial, load_plus_seven_ns=total,
                        restore_ns=restore, steps_ns=steps, capture_ns=capture,
                        hash_ns=hashing, seven_ns=seven, full_ns=full)
        summary["responsive_by_port"][str(port)] = dict(
            samples=len(rows), distinct_starts=len({row[1] for row in rows}),
            at_or_over_12=sum(row[0] >= LIMIT_NS for row in rows),
            steps_alone_at_or_over_12=sum(row[5] >= LIMIT_NS for row in rows),
            p50=sample(rows[(len(rows)-1)//2]), worst=sample(rows[-1]))
    for key in ("seven", "full"):
        summary[key + "_at_or_over_12_ms"] = sum(ns >= LIMIT_NS for ns in values[key])
    for name, numbers in values.items():
        scale = 1_000_000 if name in FIELDS[:6] else 1
        summary[name + ("_ms" if scale > 1 else "")] = [round(x/scale,4) for x in (min(numbers),median(numbers),max(numbers))]
    if totals:
        summary["slice_wall_percent"] = round(100*totals[1]/sum(values["steps"]),2)
        summary["top_slice_percent"] = [round(100*t/totals[1],2) for _,t in buckets[:5]]
    return summary


if __name__ == "__main__":
    import json
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--allow-cross-revision", action="store_true",
                        help="compare different revisions explicitly and label the result")
    for key in ("log", "reference"):
        parser.add_argument(key, type=Path)
    for key in ("first", "windows", "stride", "repeats"):
        parser.add_argument(key, type=int)
    args = parser.parse_args()
    try:
        print(json.dumps(analyze(args.log.read_text().splitlines(), args.reference.read_text().splitlines(),
                                 args.first, args.windows, args.stride, args.repeats,
                                 allow_cross_revision=args.allow_cross_revision)))
    except (ValueError, OSError) as exc:
        print(str(exc),file=sys.stderr)
        sys.exit(1)
