"""Report headless throughput for the continuous match route used in tests/gfx.

Run python tools/match_pacing.py <run directory>. Screen changes use the
headless visual signature. They do not measure distinct displayed frames.
Use --verify for runs captured with --draw-from-to. It checks the draw
record, both screen streams and timer breakdown before printing rates.
Use --extended for the long rematch script through fighter selection.
Slow runs remain valid measurements, including every missed deadline.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_evidence import BLACK, TICK, longest, read_screens, read_timing_rows, read_windows, run_start


WINDOWS = (("route", 2490, 14600), ("combat", 2673, 10580),
           ("results", 11201, 12378), ("rematch", 13163, 14600))

EXTENDED = (("extended", 13163, 25420), ("rematch", 13163, 14600),
            ("active", 14640, 20500), ("scores", 20900, 22500))


def measure(times, screens, first, last):
    frames = range(first, last + 1)
    n = len(frames)
    if not n or not times or not screens or any(f not in times or f not in screens for f in frames):
        raise ValueError(f"incomplete times or screens for {first}-{last}")
    elapsed = sorted(times[f] for f in frames)
    total = math.fsum(elapsed)
    if total <= 0:
        raise ValueError("no elapsed time")
    late = [f for f in frames if times[f] > TICK]
    streak = longest(late) if late else 0
    changes = []
    for screen in ("tv", "gamepad"):
        rows = [screens[f][screen] for f in frames]
        changes.append(sum(changed for state, _, changed in rows if state == "new"))
    return (n * 1000 / total, elapsed[(95 * n - 1) // 100], len(late), streak,
            run_start(late, streak) if late else None, *changes)


def costs(rows, first, last):
    """Group late frames by the first cumulative timer exceeding one tick."""
    totals = [0., 0., 0.]
    misses = [0, 0, 0]
    for f in range(first, last + 1):
        total, game, drawing, waiting = rows[f]
        if abs(game + drawing + waiting - total) > .002001:
            raise ValueError(f"inconsistent timer categories at frame {f}")
        for i, cost in enumerate((game, drawing, waiting)):
            totals[i] += cost
        if total > TICK:
            misses[0 if game > TICK else 1 if game + drawing > TICK else 2] += 1
    return tuple(t / (last - first + 1) for t in totals), tuple(misses)


def verify_window(record, rows, screens, first, last):
    """Require a continuous draw interval. A subwindow may use the full route's record."""
    if not record:
        raise ValueError("missing or malformed windows.txt (capture with --draw-from-to)")
    for (a, b), (start, count, _) in record["windows"].items():
        if a <= first and last <= b:
            if start != max(0, a - record["warm_up"]) or count != b - a + 1:
                raise ValueError(f"incomplete draw record for {a}-{b}")
            break
    else:
        raise ValueError(f"no continuous drawn window covering {first}-{last}")

    # RunWatch marks the first sample changed unconditionally. Require a later
    # visible change on each screen, allowing repeats on pauses and dark loads.
    changed = set()
    for f in range(first, last + 1):
        if rows[f][0] <= 0:
            raise ValueError(f"no elapsed time at frame {f}")
        if not screens[f]["swaps"]:
            raise ValueError(f"no swap at frame {f}")
        for name in ("tv", "gamepad"):
            state, lit, change = screens[f][name]
            if state != "new" or lit < 0:
                raise ValueError(f"no fresh {name} sample at frame {f}")
            if f > first and change and lit >= BLACK:
                changed.add(name)
    for name in ("tv", "gamepad"):
        if name not in changed:
            raise ValueError(f"no visible {name} change within {first}-{last}")
    means, misses = costs(rows, first, last)
    if not means[0] or not means[1]:
        raise ValueError(f"no measured game or drawing time for {first}-{last}")
    return means, misses


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--costs", action="store_true", help="show average timer costs and cumulative deadline misses")
    parser.add_argument("--verify", action="store_true",
                        help="require continuous windows.txt coverage, fresh and changing TV and GamePad "
                             "samples, and consistent timers (includes --costs)")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--drawn", action="store_true",
                       help="verify and report each measured interval in windows.txt separately")
    group.add_argument("--extended", action="store_true",
                       help="measure the full rematch, opening sample, scripted play and scores")
    group.add_argument("--window", choices=[name for name, _, _ in WINDOWS],
                       help="report just one complete interval, e.g. an isolated rematch")
    args = parser.parse_args()
    windows = EXTENDED if args.extended else [w for w in WINDOWS if not args.window or w[0] == args.window]
    record = read_windows(args.folder) if args.verify or args.drawn else None
    if args.drawn:
        if not record:
            parser.error("missing or malformed windows.txt")
        args.verify = True
        windows = [("drawn", a, b) for a, b in record["windows"]]
        rows = read_timing_rows(args.folder, windows=record["windows"])
        if not rows:
            parser.error("timer rows do not match drawn windows")
    else:
        rows = read_timing_rows(args.folder)
    screens = read_screens(args.folder)
    times = {f: row[0] for f, row in (rows or {}).items()}
    try:
        results = [measure(times, screens, a, b) for _, a, b in windows]
        if args.verify:
            # Check each phase even if only the aggregate rate was requested.
            checks = WINDOWS if args.window == "route" else windows
            details = {(a, b): verify_window(record, rows, screens, a, b) for _, a, b in checks}
        elif args.costs:
            details = {(a, b): costs(rows, a, b) for _, a, b in windows}
    except ValueError as error:
        parser.error(str(error))
    print("Headless throughput only. Screen changes are signature counts, not presentation rates.")
    if args.verify:
        print("Checked drawn windows, screen changes and timer consistency. No FPS threshold applied.")
    if args.costs or args.verify:
        print("Cost order is game incl. driver, drawing, waiting. Misses count the first cumulative overrun.")
    for (label, a, b), (fps, p95, late, streak, start, tv, pad) in zip(windows, results):
        print(f"{label} {a}-{b}  {fps:.2f} FPS  p95 {p95:.3f} ms  late {late}/{b-a+1}  "
              f"longest {streak} at {start if start is not None else '-'}  TV {tv}  GamePad {pad}")
        if args.costs or args.verify:
            means, misses = details[a, b]
            print("  mean ms " + " / ".join(f"{v:.3f}" for v in means)
                  + "  late " + " / ".join(map(str, misses)))


if __name__ == "__main__":
    main()
