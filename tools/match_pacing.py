"""Report headless throughput for the continuous match route used in tests/gfx.

Run python tools/match_pacing.py <run directory>. Screen changes use the
headless visual signature. They do not measure distinct displayed frames.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_evidence import TICK, longest, read_screens, read_timing_rows, run_start


WINDOWS = (("route", 2490, 14600), ("combat", 2673, 10580),
           ("results", 11201, 12378), ("rematch", 13163, 14600))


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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--costs", action="store_true", help="show average timer costs and cumulative deadline misses")
    parser.add_argument("--window", choices=[name for name, _, _ in WINDOWS],
                        help="report just one complete interval, e.g. an isolated rematch")
    args = parser.parse_args()
    windows = [w for w in WINDOWS if not args.window or w[0] == args.window]
    rows, screens = read_timing_rows(args.folder), read_screens(args.folder)
    times = {f: row[0] for f, row in (rows or {}).items()}
    try:
        results = [measure(times, screens, a, b) for _, a, b in windows]
        if args.costs:
            details = {a: costs(rows, a, b) for _, a, b in windows}
    except ValueError as error:
        parser.error(str(error))
    print("Headless throughput only. Screen changes are signature counts, not presentation rates.")
    if args.costs:
        print("Cost order is game incl. driver, drawing, waiting. Misses count the first cumulative overrun.")
    for (label, a, b), (fps, p95, late, streak, start, tv, pad) in zip(windows, results):
        print(f"{label} {a}-{b}  {fps:.2f} FPS  p95 {p95:.3f} ms  late {late}/{b-a+1}  "
              f"longest {streak} at {start if start is not None else '-'}  TV {tv}  GamePad {pad}")
        if args.costs:
            means, misses = details[a]
            print("  mean ms " + " / ".join(f"{v:.3f}" for v in means)
                  + "  late " + " / ".join(map(str, misses)))


if __name__ == "__main__":
    main()
