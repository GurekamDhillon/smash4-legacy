"""Summarize S4_FRAME_PHASES=1 headless diagnostics for continuous windows.

Run python tools/frame_phases.py private/card-check-... after card_check.py.
The standard times.txt clock ends *before* hashes and most observation work.
Subtract the preceding frame's hashes, never the current frame's. The remainder
still includes bookkeeping and scheduling, so it is not pure simulation time.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import math
from pathlib import Path
from statistics import median


def phases(lines, times):
    samples = {}
    for line in lines:
        if not line.startswith("PHASE "):
            continue
        fields = line.split()
        if len(fields) != 8 or fields[2::2] != ["step_with_draw_ms", "after_step_ms", "hashes_ms"]:
            raise ValueError("malformed PHASE record")
        frame = int(fields[1])
        values = tuple(map(float, fields[3::2]))
        if frame in samples or not all(math.isfinite(v) and v >= 0 for v in values):
            raise ValueError("invalid or duplicate PHASE record")
        samples[frame] = values
    if not times or times[0] != "frame ms game drawing waiting":
        raise ValueError("expected times.txt from a timed run")
    rows = {}
    for line in times[1:]:
        index, total, game, drawing, waiting = line.split()
        f = int(index)
        if f in rows or f not in samples or f - 1 not in samples:
            raise ValueError(f"frame {f} needs unique samples and at least one warm-up frame")
        step, after, _ = samples[f]
        hashes = samples[f - 1][2]
        costs = tuple(map(float, (total, game, drawing, waiting)))
        if not all(math.isfinite(v) and v >= 0 for v in costs) or costs[1] + 0.002 < hashes:
            raise ValueError(f"inconsistent times for frame {f}")
        rows[f] = (costs[0], hashes, max(0., costs[1] - hashes), costs[2], costs[3], step, after)
    if not rows:
        raise ValueError("no timed frames")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--log", default="console.txt")
    args = parser.parse_args()
    with (args.folder / args.log).open(encoding="utf8", errors="replace") as log:
        rows = phases(log, (args.folder / "times.txt").read_text().splitlines())
    print(f"{len(rows)} timed frames. Step and after-step overlap other columns.")
    for label, values in zip(("total", "previous hashes", "game + overhead without hashes",
                              "drawing", "waiting", "step including drawing", "after-step before hashes"),
                             zip(*rows.values())):
        print(f"{label}: p50 {median(values):.3f} ms, p95 {sorted(values)[math.ceil(.95 * len(values))-1]:.3f} ms")


if __name__ == "__main__":
    main()
