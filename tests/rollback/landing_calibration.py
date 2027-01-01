"""Produce private jump timings from a complete pair of two-seat probes.

Used by the opt-in offline CMake build. Only numeric, validated values are
emitted. Neither recordings nor generated files belong in source control.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path

from landing_window_compare import SIDES, paired, require, scalar


def timings(stock, auto, audit):
    _, original, reduced = paired(stock, auto, audit, check_clocks=True)
    require(len(original) == len(reduced) == 12, "need all five aerials and the plain hop")
    rows = []
    for s, kind in enumerate((11, 23)):
        for motion, side in enumerate(SIDES, 109):
            previous = None
            for data in (original, reduced):
                frames, land, action = data[side, s]
                actor = frames[-1]
                require(actor[2:5] == (kind, 24, motion), "unexpected seat, fighter or motion")
                rate = actor[8]
                duration = action - land
                require(2 <= duration < 96 and 0 < scalar(rate) <= 256, "invalid calibration")
                if previous:
                    require(previous == (2*duration, scalar(rate)/2), "not a measured twofold change")
                previous = duration, scalar(rate)
                if side != "n":  # keep the neutral filter independent
                    rows.append((kind, motion, rate, duration))
    return rows


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), "duplicate report field")
    return obj


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("folder", type=Path)
    args = ap.parse_args()
    try:
        def load(name):
            path = args.folder / name
            require(path.is_file() and path.stat().st_size <= 16 << 20, "missing or oversized input")
            return path.read_bytes()
        rows = timings(load("stock.txt"), load("auto.txt"),
                       json.loads(load("moves.json"), object_pairs_hook=unique))
    except (OSError, ValueError, KeyError, IndexError, TypeError, OverflowError) as exc:
        ap.error(str(exc))
    print("// Private build output. Do not distribute.")
    for kind, motion, rate, duration in rows:
        print(f"{{{kind}u,{motion}u,{rate}u,{duration}u}},")


if __name__ == "__main__":
    main()
