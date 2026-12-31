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
from run_evidence import TICK, longest, read_screens, read_times, run_start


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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    times, screens = read_times(args.folder), read_screens(args.folder)
    try:
        results = [measure(times, screens, a, b) for _, a, b in WINDOWS]
    except ValueError as error:
        parser.error(str(error))
    print("Headless throughput only. Screen changes are signature counts, not presentation rates.")
    for (label, a, b), (fps, p95, late, streak, start, tv, pad) in zip(WINDOWS, results):
        print(f"{label} {a}-{b}  {fps:.2f} FPS  p95 {p95:.3f} ms  late {late}/{b-a+1}  "
              f"longest {streak} at {start if start is not None else '-'}  TV {tv}  GamePad {pad}")


if __name__ == "__main__":
    main()
