"""Attribute seven-step spikes on a completed local verify.py trial.
Run after verify.py. Never changes the original trial or grants acceptance.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import subprocess
import sys

from verify import DEPTH, FIXTURE, PROBE_START, Failed, benchmark_environment, compare, read_trace, validate_timings

SPLIT = ["restore", *(f"step_{i + 1}" for i in range(DEPTH))]
FIELDS = ["frame", "capture", "predict_7", "predict_hash", *SPLIT, "replay_hash",
          "confirm_restore", "confirm_step", "confirm_hash", "thread_cycles", "changed"]
LIMIT = 12_000_000
PARTIAL = "partial-title-diagnostic"
MARKER = "diagnostic incomplete base title"
DIAGNOSTIC = "Short preview input probe only. No match or performance approval."


def baseline(folder, frames, *, partial=False):
    source = json.loads((folder / "result.json").read_text(encoding="utf-8"))
    if not isinstance(source, dict) or not isinstance(source.get("headless"), dict):
        raise Failed("invalid trial metadata")
    start, count = source["first_confirmed"], source["confirmed"]
    meta = source["headless"]
    ticks = int(meta["start_time"])
    if (source["scope"] == PARTIAL) != partial:
        raise Failed("--probe-base-files is required exclusively for partial-title-diagnostic trials")
    if (type(count) is not int or type(start) is not int or not 1 <= count <= 100000
            or not 0 <= start <= 100000000 - count - DEPTH + 1 or not 0 <= ticks < 2**64
            or source["scope"] not in ("synthetic", "external-unverified", PARTIAL)
            or source["straight_processes"] != 2 or source["straight_rows_each"] != count + DEPTH - 1
            or source["last_confirmed"] != start + count - 1 or source["depth"] != DEPTH
            or source["replayed_endpoints"] != count or source["predicted_steps"] != DEPTH * count
            or source["differences"] != 0 or not 0 < source["changed_draws"] <= count):
        raise Failed("incomplete trial")
    stats = source["load_plus_seven_ms"]
    validate_timings(stats, count)
    if ("all_windows_under_12_ms" in source
            and source["all_windows_under_12_ms"] is not (stats["at_or_over_12"] == 0)):
        raise Failed("inconsistent timing verdict")
    n = count if frames is None else frames
    if not 1 <= n <= count:
        raise Failed("profile length outside verified interval")
    end = start + count + DEPTH - 1
    if partial and (not PROBE_START <= start < end <= 3161 or source.get("task7_accepted") is not False
                    or source.get("diagnostic") != DIAGNOSTIC):
        raise Failed("partial title data requires an unapproved short preview probe")
    paths = [folder / f"straight-{i}.txt" for i in range(2)]
    if paths[0].samefile(paths[1]):
        raise Failed("both references point to a single file")
    first, second = [read_trace(path, start, end, ticks, partial=partial) for path in paths]
    compare(first, second)
    if first[0] != meta or (source["scope"] != "synthetic" and meta["revision"] == "unknown"):
        raise Failed("reference metadata differs from trial")
    header = f"{start} {n} {ticks} {meta['script']} {meta['start_memory']}\n"
    if partial:
        header = MARKER + "\n" + header
    data = header + "".join(" ".join(row) + "\n" for row in first[1][:n + DEPTH - 1])
    return source, n, data.encode("ascii")


def parse(text, start, n, *, partial=False):
    lines = text.splitlines()
    if partial:
        if not lines or lines.pop(0) != MARKER:
            raise Failed("missing partial title profiler marker")
    if len(lines) != n + 2 or lines[0] != "s4 replay profile 1" or lines[-1] != "complete":
        raise Failed("truncated or extra profiler output")
    rows = []
    for f, line in enumerate(lines[1:-1], start):
        tokens = line.split(" ")
        if len(tokens) != len(FIELDS) or not all(re.fullmatch(r"[0-9]{1,20}", c) for c in tokens):
            raise Failed(f"malformed profile row at frame {f}")
        row = dict(zip(FIELDS, map(int, tokens)))
        # A missing interval can turn a real miss into a sub-12 ms row.
        # The optional cycle counter and the separate hash probes may be zero.
        for phase in SPLIT:
            if row[phase] == 0:
                raise Failed(f"unmeasured {phase} at frame {f}")
        row["steps_7"] = sum(row[k] for k in SPLIT[1:])
        row["load_plus_seven"] = row["restore"] + row["steps_7"]
        if (row["frame"] != f or row["changed"] not in (0, 1)
                or max(row.values()) >= 2**64):
            raise Failed(f"invalid timing or sequence at frame {f}")
        rows.append(row)
    if not any(r["changed"] for r in rows):
        raise Failed("no prediction changed the drawing")
    return rows


def distribution(values, ms=False):
    ordered = sorted(values)
    n = len(ordered)
    def quantile(p):
        value = ordered[(n * p + 99) // 100 - 1]
        return value / 1e6 if ms else value
    result = dict(samples=n, p50=quantile(50), p95=quantile(95), p99=quantile(99), max=quantile(100))
    if ms:
        result["at_or_over_12"] = sum(t >= LIMIT for t in ordered)
    return result


def first_crossing(row):
    elapsed = 0
    for phase in SPLIT:
        elapsed += row[phase]
        if elapsed >= LIMIT:
            return phase
    return "within"


def split_budget(rows):
    # Pair each restore with its seven measured steps. Attribution uses
    # integer nanoseconds, including for an exact 10x simulation projection.
    crossings = dict.fromkeys([*SPLIT, "within"], 0)
    projected_misses = 0
    for row in rows:
        crossings[first_crossing(row)] += 1
        projected_misses += 10 * row["restore"] + row["steps_7"] >= 10 * LIMIT
    return dict(samples=len(rows), limit_ns=LIMIT, first_crossing=crossings,
                at_or_over_12=len(rows) - crossings["within"],
                projected_misses_at_10x_steps=projected_misses)


def summarize(source, rows):
    changed = sum(r["changed"] for r in rows)
    # Even a prefix must leave enough rows to reach the original count.
    if not changed <= source["changed_draws"] <= changed + source["confirmed"] - len(rows):
        raise Failed("different divergent-prediction count from original trial")
    slow = [r for r in rows if r["load_plus_seven"] >= LIMIT]
    def largest(r):
        return max(SPLIT, key=r.get)
    def cycles(group):
        samples = [r["thread_cycles"] for r in group if r["thread_cycles"]]
        return distribution(samples) if samples else None
    def detail(r):
        part = largest(r)
        return dict(frame=r["frame"], load_plus_seven_ms=r["load_plus_seven"] / 1e6,
                    split_ns={key: r[key] for key in SPLIT}, first_crossing=first_crossing(r),
                    required_savings_ns=max(0, r["load_plus_seven"] - LIMIT + 1),
                    largest_part=part, largest_ms=r[part] / 1e6, thread_cycles=r["thread_cycles"] or None)
    ordered = sorted(rows, key=lambda r: r["load_plus_seven"], reverse=True)
    revision = source["headless"]["revision"]
    return dict(scope=source["scope"], kind="instrumented diagnostic", task7_accepted=False,
                heap_index=source["heap_index"],
                reference_revision=revision if re.fullmatch("[a-fA-F0-9]{7,64}", revision) else None,
                reference_confirmed=source["confirmed"],
                first_frame=rows[0]["frame"], last_frame=rows[-1]["frame"], depth=DEPTH,
                confirmed=len(rows), replayed_endpoints=len(rows), changed_draws=changed, differences=0,
                budget=split_budget(rows),
                timing_ms={key: distribution((r[key] for r in rows), ms=True)
                           for key in [*FIELDS[1:-2], "steps_7", "load_plus_seven"]},
                thread_cycles=dict(all=cycles(rows), at_or_over_12ms=cycles(slow),
                                   under_12ms=cycles([r for r in rows if r["load_plus_seven"] < LIMIT])),
                largest_part_at_or_over_12ms=dict(Counter(largest(r) for r in slow)),
                slowest=[detail(r) for r in ordered[:5]])


def run(args):
    trial = args.trial
    partial = args.probe_base_files is not None
    if partial and not args.archive:
        raise Failed("partial title profiling requires --archive with the update parent")
    source, n, data = baseline(trial, args.frames, partial=partial)
    env = benchmark_environment(diagnostic=source["scope"] == "synthetic" or source.get("diagnostic") == DIAGNOSTIC)
    if source.get("heap_index") is not (env.get("S4_HEAP_INDEX") == "1"):
        raise Failed("heap_index missing or inconsistent. Re-run verify.py with the same S4_HEAP_INDEX setting.")
    if source["scope"] == "synthetic":
        if any((args.bin_dir, args.image, args.archive)):
            raise Failed("external inputs require an external trial")
        binary, image = FIXTURE / "out", FIXTURE / "gen/image.bin"
        script = args.script or trial / "fixture-input.txt"
    else:
        binary, image, script = args.bin_dir, args.image, args.script
        if not all((binary, image, script)):
            raise Failed("external trial requires --bin-dir, --image and --script")
    ext = ".exe" if sys.platform == "win32" else ""
    command = [binary / ("profile_replay" + ext), image, script]
    if args.archive:
        command.append(args.archive)
    if partial:
        with script.open(encoding="ascii") as f:
            if f.readline().rstrip("\n") != "# s4 preview probe only":
                raise Failed("partial title profiling requires the generated probe-input.txt")
        command.extend(["--probe-base-files", args.probe_base_files])
    if args.report and args.report.exists():
        raise Failed("choose a fresh report path")
    child = subprocess.run(command, input=data, capture_output=True, timeout=args.timeout, env=env)
    if child.returncode:
        match = re.search(rb"(?m)^FAIL frame=[0-9]+ phase=profile field=[a-z-]+\r?$", child.stderr)
        reason = " " + match.group().decode("ascii").strip() if match else ""
        raise Failed(f"native profile exited {child.returncode}{reason}")
    rows = parse(child.stdout.decode("ascii"), source["first_confirmed"], n, partial=partial)
    result = summarize(source, rows)
    if partial or source.get("diagnostic") == DIAGNOSTIC:
        result["diagnostic"] = DIAGNOSTIC
    text = json.dumps(result, indent=2, allow_nan=False)
    if args.report:
        with args.report.open("x", encoding="utf-8") as out:
            out.write(text + "\n")
    print(text)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--trial", type=Path, required=True, help="completed verify.py evidence folder")
    ap.add_argument("--frames", type=int, help="prefix starting at the original first confirmation")
    ap.add_argument("--report", type=Path, help="new aggregate JSON path")
    ap.add_argument("--timeout", type=int, default=7200)
    ap.add_argument("--probe-base-files", type=Path,
                    help="private loose archive directory only for a completed partial preview diagnostic")
    for name in ("image", "script", "bin-dir", "archive"):
        ap.add_argument("--" + name, type=Path)
    args = ap.parse_args()
    if args.timeout <= 0:
        ap.error("timeout must be positive")
    try:
        run(args)
    except Failed as exc:
        sys.exit(f"Profile incomplete. {exc}")
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as exc:
        sys.exit(f"Profile incomplete. Check local inputs and binaries ({type(exc).__name__}).")


if __name__ == "__main__":
    main()
