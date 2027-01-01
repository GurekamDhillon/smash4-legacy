"""Summarize diagnostic logs against a straight headless reference.

A driver compiled with S4_PROFILE_SLICES accepts --step-profile --slice-steps.
The additional columns on slices and bucket rows are seven (calls, ns) pairs.
The window prints up to 40 buckets, or 512 with the cap=512 marker. A step's
bucket rank follows that list, not the ranking within the individual step.
Per-start slice_steps summaries omit raw addresses. Timings cover fiber
execution through yield and may include host preemption, not self time.
"""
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
    return _analyze(lines, reference, first, windows, stride, repeats,
                    allow_cross_revision=allow_cross_revision)[0]


def _add_profile(summary, step_rows):
    def distribution(data):
        # Zero is reserved for an unavailable thread counter.
        ordered = sorted(x for x in data if x)
        size = len(ordered)
        def rank(p):
            return ordered[(size*p - 1)//100] if size else None
        return dict(samples=size,p50=rank(50),p95=rank(95),p99=rank(99),max=rank(100))
    by_step = []
    for i in range(7):
        (frame,port,trial),wall,cycles,_,_,_ = max(step_rows,key=lambda row: row[1][i])
        by_step.append(dict(step=i+1,wall_ns=distribution(row[1][i] for row in step_rows),
                            thread_cycles=distribution(row[2][i] for row in step_rows),
                            worst=dict(frame=frame+i, start=frame, port=port, trial=trial,
                                       ns=wall[i],thread_cycles=cycles[i] or None)))
    summary["step_profile"] = by_step
    # Attribute the first crossing in each responsive trial, never by adding
    # percentiles. Capture, verification and the following tick are separate.
    crossings = [0] * 8
    within = 0
    misses = [0] * 8
    speedups = []
    for _, wall, _, _, restore, changed in step_rows:
        if not changed:
            continue
        # An optimistic bound using matched measurements, not a proposal to
        # skip simulation. Charge the actual restore even for seven free steps.
        remainder = sum(wall)
        if restore < LIMIT_NS:
            speedups.append(remainder / (LIMIT_NS - restore))
        misses[0] += restore + remainder >= LIMIT_NS
        for n, debit in enumerate(sorted(wall, reverse=True), 1):
            remainder -= debit
            misses[n] += restore + remainder >= LIMIT_NS
        elapsed = 0
        for i, ns in enumerate([restore, *wall]):
            elapsed += ns
            if elapsed >= LIMIT_NS:
                crossings[i] += 1
                break
        else:
            within += 1
    summary["responsive_first_12ms_crossing"] = dict(
        restore=crossings[0], steps=crossings[1:], within=within)
    summary["responsive_12ms_budget"] = dict(
        trials=sum(crossings) + within,
        misses_if_largest_steps_free=misses,
        restore_alone_misses=crossings[0],
        median_step_cost_over_remaining_budget=median(speedups) if speedups else None)
    # Sum the seven samples of each individual correction. A missing
    # counter anywhere in a trial makes its total unknown, not cheaper.
    summary["seven_step_cycles"] = distribution(sum(row[2]) for row in step_rows if all(row[2]))
    if any(row[3] is not None for row in step_rows):
        require(all(row[3] is not None for row in step_rows), "mixed restore cycle formats")
        summary["restore_cycles"] = distribution(row[3] for row in step_rows)
        summary["load_plus_seven_cycles"] = distribution(
            row[3] + sum(row[2]) for row in step_rows if row[3] and all(row[2]))
        (start,port,trial),_,_,cycles,ns,_ = max(step_rows,key=lambda row: row[4])
        summary["worst_restore"] = dict(start=start,port=port,trial=trial,ns=ns,thread_cycles=cycles or None)


def _analyze(lines, reference, first, windows, stride, repeats, *, allow_cross_revision, straight_reference=False):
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
    footer = 1 if straight_reference else 2
    if straight_reference:
        require(not partial and not allow_cross_revision and reference[1] != "revision unknown"
                and re.fullmatch(r"build .+", reference[2]) and re.fullmatch(r"platform .+", reference[3]),
                "invalid straight reference")
    else:
        require(re.fullmatch(r"restores \d+ different 0", reference[-2]), "reference restore failure")
    start = re.fullmatch(r"from (\d+)", reference[7])
    end = re.fullmatch(r"frames (\d+)", reference[8])
    require(start and end and reference[9] == "system_functions_missing 0", "invalid reference settings")
    lo, hi = int(start[1]), int(end[1])
    require(hi - lo == len(reference)-11-footer and lo <= frames[0] and frames[-1] < hi, "reference range")
    for n, row in enumerate(reference[11:-footer], lo):
        require(ROW.fullmatch(row) and row.startswith(f"{n} "), f"invalid reference frame {n}")
    require(bool(lines and lines[0] == PARTIAL) == partial, "diagnostic title mismatch")
    if partial:
        lines = lines[1:]
    require(len(lines) >= 2 and lines[-1] == "complete diagnostic only", "incomplete diagnostic")
    match = re.fullmatch(r"correction diagnostic revision=([\w.-]+) mode=(FULL|VERIFY|CACHED|WATCH|WATCH_VERIFY) slices=([01]) ns( steps=7(?: restore-cycles=1)?)?( slice-steps=7(?: cap=512)?)?( prediction=held)?",
                         lines[0])
    require(match, "unknown diagnostic header")
    revision, mode, slices, profile, by_step, held = match.groups()
    require(not by_step or (slices == "1" and profile), "slice steps require both profiles")
    # The suffix carries seven (calls, nanoseconds) pairs. Keep raw scheduler
    # keys local. In JSON each row follows that window's printed bucket rank.
    phase_rows = []
    suffix = r"(?: [0-9]{1,20}){14}" if by_step else ""

    def phases(words, counts):
        if not by_step:
            return
        pairs = list(zip(words[::2], words[1::2]))
        require(len(pairs) == 7 and tuple(map(sum, zip(*pairs))) == tuple(counts)
                and all(n or not t for n, t in pairs), "inconsistent per-step slice row")
        phase_rows.append(pairs)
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
    bucket_keys = set()
    step_rows = []
    pending = None
    for line in lines[1:-1]:
        if pending:
            has_restore = profile.endswith(" restore-cycles=1")
            pattern = r"steps(?: [0-9]{1,20})" + ("{18}" if has_restore else "{17}")
            require(re.fullmatch(pattern,line), "missing seven-step record")
            tick, player, attempt, *fields = map(int,line.split()[1:])
            require((tick,player,attempt) == pending, "wrong step trial")
            restore_cycles = fields.pop() if has_restore else None
            require(restore_cycles is None or restore_cycles < 2**64, "invalid restore cycles")
            wall, cycles = fields[:7], fields[7:]
            require(min(wall) > 0 and sum(wall) == values["steps"][-1] and max(cycles) < 2**64,
                    "inconsistent step costs")
            step_rows.append((pending,wall,cycles,restore_cycles,values["restore"][-1],changed))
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
        elif re.fullmatch(r"slices \d+ \d+" + suffix, line) and slices == "1" and totals is None:
            totals = list(map(int, line.split()[1:3]))
            phases(list(map(int, line.split()[3:])), totals)
        elif re.fullmatch(r"bucket \d+ [0-9A-F]{8} [0-9A-F]{8} \d+ \d+" + suffix, line) and totals:
            _, thread, entry, lr, count, ns, *rest = line.split()
            phases(list(map(int, rest)), (int(count), int(ns)))
            key = (int(thread), entry, lr)
            calls, elapsed = int(count), int(ns)
            require(key[0] < 2**32 and key not in bucket_keys and 0 < calls < 2**64
                    and elapsed < 2**64 and (not buckets or elapsed <= buckets[-1][1]),
                    "invalid or unordered slice bucket")
            bucket_keys.add(key)
            buckets.append((calls, elapsed))
        else:
            raise ValueError("unexpected diagnostic row")
    require(not pending, "missing seven-step record")
    require(samples == expected and refs == frames, "missing or unordered correction measurements")
    require((slices == "1") == bool(totals), "missing slice counters")
    if totals:
        cap = 512 if by_step == " slice-steps=7 cap=512" else 40
        # summary() prints every distinct key up to the cap in elapsed order.
        # Only at that cap may unreported calls remain. Each omitted bucket
        # contains at least one call and cannot exceed the last printed time.
        missing = totals[0] - sum(n for n, _ in buckets)
        remainder = totals[1] - sum(t for _, t in buckets)
        require(totals[0] == sum(values["switches"]) and 0 < totals[1] <= sum(values["steps"])
                and max(totals) < 2**64 and 0 < len(buckets) <= cap and missing >= 0
                and (missing == 0 or len(buckets) == cap)
                and 0 <= remainder <= missing * buckets[-1][1], "inconsistent slice counters")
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
        _add_profile(summary, step_rows)
    # Same nearest-rank rule as profile_replay.py. Pair fields before sorting:
    # seven also includes six captures, seven hashes and timer overhead.
    summary["load_plus_seven_ms"] = ranked_ms(r+s for r, s in zip(values["restore"], values["steps"]))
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
    if by_step:
        result = []
        for i, (calls, elapsed) in enumerate(phase_rows[0]):
            wall = sum(row[1][i] for row in step_rows)
            visible = [row[i] for row in phase_rows[1:]]
            omitted = calls - sum(n for n, _ in visible)
            tail = elapsed - sum(t for _, t in visible)
            require(elapsed <= wall and omitted >= 0 and 0 <= tail <= omitted * buckets[-1][1],
                    "inconsistent per-step slice totals")
            result.append(dict(step=i+1, wall_ns=wall, calls=calls, slice_ns=elapsed,
                               omitted_calls=omitted, omitted_ns=tail,
                               buckets=[dict(rank=j+1, calls=n, ns=t) for j, (n,t) in enumerate(visible)]))
        summary["slice_steps"] = result
    return summary, values, step_rows, totals


def ranked_ms(times):
    ordered = sorted(times)
    n = len(ordered)

    def rank(p):
        return ordered[(n*p - 1)//100] / 1_000_000

    return dict(samples=n, min=ordered[0]/1_000_000, p50=rank(50), p95=rank(95),
                p99=rank(99), max=rank(100), at_or_over_12=sum(x >= LIMIT_NS for x in ordered))


def _hot_frames(step_rows):
    """Rank responsive corrections by recurring cost, keeping overlapping starts separate."""
    require(step_rows, "hot frames require a seven-step profile")
    grouped = {}
    for (start, port, _), wall, cycles, _, restore, changed in step_rows:
        if changed:
            grouped.setdefault(start, []).append((port, wall, cycles, restore + sum(wall)))
    frames = []
    for start, trials in grouped.items():
        mid = (len(trials)-1)//2
        ports = sorted({row[0] for row in trials})
        for i in range(7):
            times = sorted(row[1][i] for row in trials)
            counters = sorted(row[2][i] for row in trials)
            # Pair the step with its own correction. A zero cycle reading
            # means we cannot rank this step across all responsive samples.
            frames.append(dict(start=start, step=i+1, frame=start+i, samples=len(trials),
                               ports=ports, wall_p50_ns=times[mid],
                               thread_cycles_p50=counters[mid] if counters[0] else None,
                               misses_avoided_if_free=sum(total-wall[i] < LIMIT_NS <= total
                                                          for _, wall, _, total in trials)))
    return sorted(frames, key=lambda row: (-row["wall_p50_ns"], row["start"], row["step"]))


def _compare_frames(step_rows, target, control):
    """Compare two ticks of the same correction, separately for each prediction window."""
    require(step_rows, "frame comparison requires a seven-step profile")
    require(target != control, "choose two different frames")
    groups = {}
    for (start, port, _), wall, cycles, _, restore, changed in step_rows:
        i, j = target-start, control-start
        if 0 <= i < 7 and 0 <= j < 7:
            group = groups.setdefault(start, [])
            if changed:
                group.append((port, wall[i], wall[j], cycles[i], cycles[j], restore + sum(wall)))
    require(groups, "no seven-step window contains both frames")

    def paired(values):
        # Compare within each trial before aggregation. Zero cycles mean the
        # counter was unavailable. Keep the wall sample in that case.
        pairs = [(x, y) for x, y in values if x and y]
        return dict(samples=len(pairs), higher=sum(x > y for x, y in pairs),
                    median_delta=median(x-y for x, y in pairs) if pairs else None,
                    median_ratio=median(x/y for x, y in pairs) if pairs else None)

    result = []
    for start, rows in groups.items():
        result.append(dict(start=start, target=target, control=control,
                           ports=sorted({row[0] for row in rows}),
                           wall_ns=paired((r[1], r[2]) for r in rows),
                           thread_cycles=paired((r[3], r[4]) for r in rows),
                           misses_avoided_at_control_cost=sum(
                               total-x+y < LIMIT_NS <= total for _, x, y, _, _, total in rows)))
    return result


def analyze_sweep(lines, reference, first, windows, stride, repeats, *, allow_cross_revision=False,
                  straight_reference=False, hot_frames=False, compare_frames=()):
    """Check six complete diagnostics, preserving their independent predictions and warmups."""
    require(windows == 3 and first >= 0 and stride >= 23 and first + 2*stride + 8 <= 100000000
            and 1 <= repeats <= 1000 and 6*repeats <= 10000, "invalid match sweep range")
    require(len(lines) >= 2 and lines[-1] == "complete match sweep diagnostic only", "incomplete match sweep")
    header_match = re.fullmatch(r"match sweep ([12]) ([0-9A-F]{16}) ([0-9A-F]{16})(?: build (.+))?", lines[0])
    require(header_match, "incomplete match sweep")
    version, memory, script, build = header_match.groups()
    require((version == "2") == bool(build), "invalid sweep build header")
    origin = int(bool(reference and reference[0] == PARTIAL))
    if straight_reference:
        require(build and not build.strip().casefold().startswith("unknown") and build.strip()
                and reference[origin+2:origin+3] == [f"build {build}"],
                "missing or mismatched sweep build")
    require(reference[origin+4:origin+7] == [f"start_memory {memory}", f"script {script}", "start_time 0"],
            "sweep start state or input script mismatch")
    cursor = 1
    starts = (first, first+7, first+10, first+15, first+stride, first+2*stride)
    details = []
    phases = {key: [] for key in FIELDS[:6]}
    step_rows = []
    slice_ns = 0
    header = None
    for start in starts:
        end = lines.index("complete diagnostic only", cursor) + 1
        block = lines[cursor:end]
        cursor = end
        report, values, rows, totals = _analyze(block, reference, start, 1, stride, repeats,
                                               allow_cross_revision=allow_cross_revision,
                                               straight_reference=straight_reference)
        step_rows.extend(rows)
        if totals:
            slice_ns += totals[1]
        offset = int(report["partial"])
        expected = "held" if start == first+10 else "opposite_x"
        require(report["prediction"] == expected, "wrong sweep prediction")
        common = block[offset].removesuffix(" prediction=held")
        if header is None:
            header = common
        require(common == header, "mixed sweep headers")
        # Reference rows precede all trials. Slice totals, if present, come last.
        require(all(row.startswith("reference ") for row in block[offset+1:offset+9]),
                "misplaced sweep reference")
        if "slice_wall_percent" in report:
            tail = offset + 9 + 2*repeats*(2 if "step_profile" in report else 1)
            require(block[tail].startswith("slices "), "misplaced sweep slices")
        details.append(dict(start=start, **report))
        for key in phases:
            phases[key].extend(values[key])
    require(cursor == len(lines)-1, "extra sweep rows")
    summary = {key: details[0][key] for key in ("revision", "reference_revision", "cross_revision",
                                               "revision_identified", "mode", "instrumented", "partial")}
    for key in ("samples", "changed", "inert", "compared_points", "corrected_points"):
        summary[key] = sum(row[key] for row in details)
    # Pool raw trials, never window percentiles or rounded phase medians.
    summary["load_plus_seven_ms"] = ranked_ms(r+s for r, s in zip(phases["restore"], phases["steps"]))
    summary["phase_ms"] = {key: ranked_ms(values) for key, values in phases.items()}
    if step_rows:
        _add_profile(summary, step_rows)
    if hot_frames:
        summary["hot_frames"] = _hot_frames(step_rows)
    if compare_frames:
        summary["frame_comparisons"] = [row for target, control in compare_frames
                                        for row in _compare_frames(step_rows, target, control)]
    if slice_ns:
        summary["slice_wall_percent"] = round(100*slice_ns/sum(phases["steps"]),2)
    if straight_reference:
        summary["reference_kind"] = "straight-no-restores"
        summary["build"] = build
    summary["by_start"] = details
    return summary


def verified_straight(path):
    """Only the pair and receipt produced by verify.py on the full route."""
    import json
    import verify
    require(path.name == "straight-0.txt", "expected verifier trace")
    receipt = json.loads(path.with_name("result.json").read_text("utf-8"))
    n, start = receipt["confirmed"], receipt["first_confirmed"]
    require(type(n) is int and 1 <= n <= 100000 and type(start) is int and
            0 <= start <= 100000000-n-verify.DEPTH+1, "invalid verifier range")
    end = start+n+verify.DEPTH-1
    counts = ("straight_processes", "straight_rows_each", "last_confirmed", "depth", "replayed_endpoints",
              "predicted_steps", "differences", "changed_draws")
    require(all(type(receipt[k]) is int for k in counts), "invalid verifier counts")
    require(receipt["scope"] == "external-unverified" and receipt["archive_supplied"] is True and
            receipt.get("heap_index") is False and
            receipt["task7_accepted"] is False and "diagnostic" not in receipt and
            receipt["straight_processes"] == 2 and receipt["straight_rows_each"] == end-start and
            receipt["last_confirmed"] == start+n-1 and receipt["depth"] == verify.DEPTH and
            receipt["replayed_endpoints"] == n and receipt["predicted_steps"] == n*verify.DEPTH and
            receipt["differences"] == 0 and 0 < receipt["changed_draws"] <= n, "invalid verifier receipt")
    other = path.with_name("straight-1.txt")
    require(not path.samefile(other), "missing independent trace")
    try:
        verify.validate_timings(receipt["load_plus_seven_ms"],n)
        require(receipt["all_windows_under_12_ms"] is (receipt["load_plus_seven_ms"]["at_or_over_12"] == 0),
                "timing status mismatch")
        first = verify.read_trace(path,start,end,0)
        require(first[0] == receipt["headless"] and first[0]["system_functions_missing"] == "0"
                and not first[0]["revision"].casefold().startswith("unknown"), "verifier metadata mismatch")
        verify.compare(first,verify.read_trace(other,start,end,0))
    except verify.Failed as exc:
        raise ValueError("invalid verifier trace pair") from exc
    # Use only the exact parsed rows; no extra read, fabricated footer or restore count.
    meta, rows = first
    return ["s4 frame log 1", *(key+" "+meta[key] for key in verify.HEADERS),
            " ".join(verify.FIELDS), *(" ".join(row) for row in rows), "complete"]


if __name__ == "__main__":
    import json
    parser = argparse.ArgumentParser(allow_abbrev=False, description=__doc__)
    parser.add_argument("--match-sweep", action="store_true", help="check all six match sweep windows")
    parser.add_argument("--hot-frames", action="store_true",
                        help="rank responsive steps by median wall time in a profiled match sweep")
    parser.add_argument("--compare-frames", nargs=2, type=int, action="append", metavar=("TARGET", "CONTROL"),
                        help="pair two frames within each responsive sweep trial (repeatable)")
    parser.add_argument("--straight-reference", action="store_true",
                        help="same-revision sweep with verify.py's two straight traces and receipt")
    parser.add_argument("--allow-cross-revision", action="store_true",
                        help="compare different revisions explicitly and label the result")
    for key in ("log", "reference"):
        parser.add_argument(key, type=Path)
    for key in ("first", "windows", "stride", "repeats"):
        parser.add_argument(key, type=int)
    args = parser.parse_args()
    try:
        reader = analyze_sweep if args.match_sweep else analyze
        if args.straight_reference and (not args.match_sweep or args.allow_cross_revision):
            parser.error("--straight-reference requires a same-revision --match-sweep")
        reference = verified_straight(args.reference) if args.straight_reference else args.reference.read_text().splitlines()
        options = {"straight_reference":True} if args.straight_reference else {}
        if args.hot_frames:
            if not args.match_sweep:
                parser.error("--hot-frames requires --match-sweep")
            options["hot_frames"] = True
        if args.compare_frames:
            if not args.match_sweep:
                parser.error("--compare-frames requires --match-sweep")
            options["compare_frames"] = args.compare_frames
        print(json.dumps(reader(args.log.read_text().splitlines(), reference,
                                args.first, args.windows, args.stride, args.repeats,
                                allow_cross_revision=args.allow_cross_revision, **options)))
    except (ValueError, OSError, KeyError, TypeError) as exc:
        if args.straight_reference:
            parser.exit(1, "Invalid local straight reference, verifier receipt or sweep.\n")
        print(str(exc),file=sys.stderr)
        sys.exit(1)
