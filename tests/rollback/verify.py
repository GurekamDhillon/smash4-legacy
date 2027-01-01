"""Verify two independent headless runs, then force one seven-frame rewind per confirmation.

The default invocation uses ONLY the synthetic driver fixture. It never approves Task 7.
Build the headless and rollback_trial targets together first. See README.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

import argparse
from contextlib import nullcontext
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / "build" / "driver-fixture"
DEPTH = 7
# 17b258d tools/native-preview/GamePad-Pro.txt, normalized script records.
PREVIEW_ID = "7d3fb53d4891841bf070fd0825c0394b6177c31bc526bb6a0a0fb86825ed843b"
PROBE_START = 3000
PROBE_COUNT = 120
FIELDS = ("frame", "pictures", "memory", "threads", "drawn", "heard")
HEADERS = ("revision", "build", "platform", "start_memory", "script", "start_time",
           "from", "frames", "system_functions_missing")
ROW = re.compile(r"(0|[1-9][0-9]*) (0|[1-9][0-9]*)(?: [0-9A-F]{16}){4}")
COUNTS = re.compile(r"confirmed=(\d+) depth=(\d+) endpoints=(\d+) predicted=(\d+) divergent_draws=(\d+) differences=0")
TIMING = re.compile(r"load_plus_seven_ms n=(\d+) p50=(\d+\.\d+) p95=(\d+\.\d+) p99=(\d+\.\d+) max=(\d+\.\d+) at_or_over_12=(\d+)")


class Failed(Exception):
    pass


def benchmark_environment(*, diagnostic=False):
    """Snapshot the exact child environment. The runtime opts in only on literal 1."""
    env = os.environ.copy()
    if env.get("S4_HEAP_INDEX") == "1" and not diagnostic:
        raise Failed("S4_HEAP_INDEX=1 is experimental. Unset it before running a rollback benchmark.")
    return env


def preview_records(script):
    """Identify the reviewed two-minute preview even with CRLF or comments."""
    rows = [" ".join(line.partition("#")[0].split())
            for line in script.read_text(encoding="utf-8-sig").splitlines()]
    rows = [line for line in rows if line]
    if hashlib.sha256("\n".join(rows).encode()).hexdigest() == PREVIEW_ID:
        return rows
    return None


def probe_script(rows, start, end):
    """Keep selection and GO intact. Replace the pause sequence with a short input probe."""
    if not PROBE_START <= start < end <= 3161:
        raise Failed("preview probe must fit frames 3000 through 3160 including six lookahead ticks")
    lines = [rows[0]] + [line for line in rows[1:] if int(line.split()[0]) < PROBE_START]
    for frame in range(PROBE_START, end):
        phase = (frame - PROBE_START) % 48
        stick = 75 if phase < 12 else -55 if 24 <= phase < 32 else 0
        for player, pad, x in ((1, "gamepad", stick), (2, "pro", -stick)):
            button = "a" if 12 + player <= phase < 16 + player else "none"
            lines.append(f"{frame} {player} {pad} {button} {x} 0 0 0 0 0")
    return "# s4 preview probe only\n" + "\n".join(lines) + "\n"


def fixture_script(end: int) -> str:
    lines = ["s4 input script 1", "0 1 gamecube none 0 0 0 0 0 0", "0 2 pro none 0 0 0 0 0 0"]
    for f in range(13, end, 19):
        a, b = ("a" if f % 3 else "none"), ("b" if f % 5 else "none")
        lines.append(f"{f} 1 gamecube {a} {(f * 17) % 151 - 75} 0 0 0 0 0")
        lines.append(f"{f} 2 pro {b} {(f * 37) % 157 - 78} 0 0 0 0 0")
    return "\n".join(lines) + "\n"


def read_trace(path: Path, start: int, end: int, ticks: int, *, partial=False, boot_until=None,
               legacy_landing_pilot=False):
    """Reject two identical truncations, skipped rows, stalls and extra output."""
    if type(legacy_landing_pilot) is not bool or (legacy_landing_pilot and partial):
        raise Failed("invalid Legacy landing trace mode")
    if boot_until is not None and (partial or start != 0 or not 0 <= boot_until < end - 1):
        raise Failed("invalid boot interval")
    with path.open("r", encoding="ascii") as log:
        def line():
            return log.readline().rstrip("\n")

        if partial and line() != "diagnostic incomplete base title":
            raise Failed("missing partial title marker")
        if legacy_landing_pilot:
            # Default X on both seats emits no button override. Any extra
            # diagnostic, reordered marker or different window must fail.
            if (line() != "diagnostic Legacy landing jump windows 0 0" or
                    line() != "diagnostic Legacy automatic landing requested"):
                raise Failed("wrong Legacy landing pilot markers")
        if line() != "s4 frame log 1":
            raise Failed("wrong trace version")
        meta = {}
        for name in HEADERS:
            key, space, value = line().partition(" ")
            if not space or key != name or not value:
                raise Failed(f"invalid trace metadata {name}")
            meta[key] = value
        for key in ("start_memory", "script"):
            if not re.fullmatch("[0-9A-F]{16}", meta[key]):
                raise Failed(f"malformed {key}")
        for key, want in (("from", start), ("frames", end), ("start_time", ticks)):
            if meta[key] != str(want):
                raise Failed(f"wrong {key}")
        if not meta["system_functions_missing"].isdigit() or line() != " ".join(FIELDS):
            raise Failed("invalid trace columns")
        rows = []
        for f in range(start, end):
            text = line()
            if not ROW.fullmatch(text):
                raise Failed(f"bad or missing row at frame {f}")
            row = text.split()
            if int(row[0]) != f:
                raise Failed(f"frame sequence broke at {f}")
            if rows:
                delta = int(row[1]) - int(rows[-1][1])
                if boot_until is not None and f <= boot_until:
                    if delta < 0:
                        raise Failed(f"display count decreased at frame {f}")
                elif delta != 1:
                    raise Failed(f"expected one display swap at frame {f}")
            rows.append(row)
        if line() != "complete" or log.read(1):
            raise Failed("missing footer or extra data")
    return meta, rows


def compare(first, second):
    meta, rows = first
    other, repeated = second
    for key in HEADERS:
        if meta[key] != other[key]:
            raise Failed(f"different {key} between processes")
    if len(rows) != len(repeated):
        raise Failed("trace lengths differ")
    for a, b in zip(rows, repeated):
        if a != b:
            changed = [k for k, x, y in zip(FIELDS, a, b) if x != y]
            raise Failed(f"first disagreement at frame {a[0]} in {', '.join(changed)}")


def validate_timings(stats, n):
    """Check the native nearest-rank summary against the exact threshold count."""
    over = stats["at_or_over_12"]
    if (type(stats["samples"]) is not int or stats["samples"] != n
            or type(over) is not int or not 0 <= over <= n):
        raise Failed("invalid timing sample counts")
    previous_rank, previous = 0, 0
    for p, key in ((50, "p50"), (95, "p95"), (99, "p99"), (100, "max")):
        rank = (n * p + 99) // 100
        value = stats[key]
        if (type(value) not in (int, float) or not 0 < value <= sys.float_info.max
                or value < previous or (rank == previous_rank and value != previous)):
            raise Failed(f"invalid timing percentile {key}")
        # Native output rounds to five decimals. Either side of the boundary
        # can print 12.00000, so the unrounded count decides exact ties.
        if value != 12 and (value > 12) != (rank > n - over):
            raise Failed(f"timing threshold count contradicts {key}")
        previous_rank, previous = rank, value


def parse_trial(output, n):
    lines = output.splitlines()
    if len(lines) != 2:
        raise Failed("trial did not finish cleanly")
    counts, timing = COUNTS.fullmatch(lines[0]), TIMING.fullmatch(lines[1])
    if not counts or not timing:
        raise Failed("trial output incomplete")
    done, depth, endpoints, guessed, changed = map(int, counts.groups())
    if (done, depth, endpoints, guessed) != (n, DEPTH, n, n * DEPTH) or not 0 < changed <= n:
        raise Failed("incomplete window or inert prediction")
    times = list(map(float, timing.groups()[1:5]))
    over = int(timing[6])
    stats = dict(zip(("p50", "p95", "p99", "max"), times),
                 samples=int(timing[1]), at_or_over_12=over)
    validate_timings(stats, n)
    return {"confirmed": done, "depth": depth, "replayed_endpoints": endpoints,
            "predicted_steps": guessed, "changed_draws": changed, "differences": 0,
            "load_plus_seven_ms": stats, "all_windows_under_12_ms": over == 0}


def run(args, folder):
    end = args.start + args.frames + DEPTH - 1
    synthetic = args.image is None
    env = benchmark_environment(diagnostic=synthetic or args.preview_probe)
    if getattr(args, "evidence", None):
        folder.mkdir(parents=True, exist_ok=False)
    image = args.image or FIXTURE / "gen/image.bin"
    binary = args.bin_dir or FIXTURE / "out"
    ext = ".exe" if sys.platform == "win32" else ""
    script = args.script
    if script is None:
        script = folder / "fixture-input.txt"
        script.write_text(fixture_script(end), encoding="ascii")
    elif not synthetic:
        with script.open(encoding="utf-8-sig") as f:
            if f.readline().strip() == "# s4 preview probe only":
                raise Failed("generated probe is for profiling. Re-run --preview-probe with GamePad-Pro.txt")
        rows = preview_records(script)
        if args.preview_probe:
            if rows is None:
                raise Failed("preview probe requires the reviewed GamePad-Pro.txt from 17b258d")
            script = folder / "probe-input.txt"
            script.write_text(probe_script(rows, args.start, end), encoding="ascii")
        elif rows and end > 3190:
            raise Failed("preview pauses at 3190. Use --preview-probe or supply a longer playable route")
    partial = args.probe_base_files is not None
    archive = ["--game", args.archive] if args.archive else []
    trial_files = [args.archive] if args.archive else []
    if partial:
        if not args.preview_probe or not args.archive or synthetic:
            raise Failed("partial title data is restricted to the short preview probe")
        archive.extend(["--probe-update-only", "--probe-base-files", args.probe_base_files])
        trial_files.extend(["--probe-base-files", args.probe_base_files])
    traces = [folder / f"straight-{i}.txt" for i in range(2)]

    def launch(label, command):
        print(f"Running {label}", file=sys.stderr, flush=True)
        with (folder / (label + ".log")).open("w", encoding="utf-8") as err:
            result = subprocess.run(command, stderr=err, stdout=subprocess.PIPE, env=env,
                                    text=True, timeout=args.timeout, check=False)
        if result.returncode:
            # Only surface structured diagnostics. The external program's own
            # messages may include private data and stay in the local folder.
            reason = ""
            for line in (folder / (label + ".log")).read_text("utf-8", errors="replace").splitlines():
                if re.fullmatch(r"FAIL frame=\d+ phase=[\w-]+ field=[\w-]+", line):
                    reason = " " + line
                    break
            raise Failed(f"{label} exited {result.returncode}{reason}")
        return result.stdout

    parsed = []
    for i, log in enumerate(traces):
        launch(f"straight-{i}", [binary / ("headless" + ext), "--image", image,
                                  "--script", script, "--frames", str(end), "--from", str(args.start),
                                  "--time", str(args.ticks), "--log", log, *archive])
        parsed.append(read_trace(log, args.start, end, args.ticks, partial=partial))
    compare(*parsed)
    meta = parsed[0][0]
    if not synthetic and meta["revision"] == "unknown":
        raise Failed("rebuild external target with S4_REVISION set")
    output = launch("rollback", [binary / ("rollback_trial" + ext), image, script, traces[0], *trial_files])
    scope = "synthetic" if synthetic else "external-unverified"
    report = {"scope": "partial-title-diagnostic" if partial else scope,
              "heap_index": env.get("S4_HEAP_INDEX") == "1",
              "archive_supplied": bool(args.archive), "task7_accepted": False,
              "platform": platform.platform(), "headless": meta,
              "straight_processes": 2, "straight_rows_each": end - args.start,
              "first_confirmed": args.start, "last_confirmed": args.start + args.frames - 1,
              **parse_trial(output, args.frames)}
    if args.preview_probe:
        report["diagnostic"] = "Short preview input probe only. No match or performance approval."
    text = json.dumps(report, indent=2, allow_nan=False)
    (folder / "result.json").write_text(text + "\n", encoding="utf-8")
    print(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=int, help="confirmations excluding lookahead (10000, preview 120)")
    parser.add_argument("--from-frame", dest="start", type=int, help="first confirmation (32, preview 3000)")
    parser.add_argument("--preview-probe", action="store_true",
                        help="short external diagnostic using the 17b258d GamePad-Pro route")
    parser.add_argument("--time", dest="ticks", type=int, default=0)
    parser.add_argument("--timeout", type=int, default=7200, help="seconds per independent process")
    parser.add_argument("--script", type=Path)
    parser.add_argument("--image", type=Path)
    parser.add_argument("--archive", type=Path)
    parser.add_argument("--probe-base-files", type=Path,
                        help="private loose archive directory, only for --preview-probe with an update parent")
    parser.add_argument("--bin-dir", type=Path)
    parser.add_argument("--evidence", type=Path, help="new private directory, otherwise temporary")
    args = parser.parse_args()
    if args.probe_base_files and not args.preview_probe:
        parser.error("--probe-base-files is restricted to --preview-probe")
    if args.preview_probe and not (args.image and args.archive and args.evidence):
        parser.error("preview probe requires an external image, archive and fresh evidence directory")
    if args.frames is None:
        args.frames = PROBE_COUNT if args.preview_probe else 10000
    if args.start is None:
        args.start = PROBE_START if args.preview_probe else 32
    if not (1 <= args.frames <= 100000 and 0 <= args.start <= 100000000 - args.frames - DEPTH + 1
            and 0 <= args.ticks < 2**64 and args.timeout > 0):
        parser.error("invalid range or timeout")
    if args.image and not (args.script and args.bin_dir):
        parser.error("external image requires an explicit script and binary directory")
    if args.bin_dir and not args.image:
        parser.error("external binaries require a matching external image and script")
    if args.archive and not args.image:
        parser.error("external archive requires an external image")
    try:
        with (nullcontext(args.evidence) if args.evidence else tempfile.TemporaryDirectory()) as folder:
            run(args, Path(folder))
    except (Failed, OSError, ValueError, subprocess.SubprocessError) as exc:
        print(f"Verification incomplete: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
