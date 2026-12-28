"""Compare ordinary air drift with a binary32 scalar reference on owner-supplied rows.

python -B tests/game/air_drift.py private/drift.exe private/stats.json MELEE.iso
No guest launch. This does not compare actual movement traces, input filtering,
collision, action eligibility or the PowerPC instruction rounding sequence.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "game"))
import prepare
import melee_stats


def f32(x):
    return struct.unpack(">f", struct.pack(">f", x))[0]


def bits(x):
    return struct.unpack(">I", struct.pack(">f", x))[0]


def reference(row, limit, speed, stick):
    # Project onto the requested direction and round each arithmetic result.
    friction = row["aerial_friction"]
    direction = math.copysign(1, stick)
    target = f32(abs(stick)*row["air_drift_max"])
    if not target:
        return -speed if abs(speed) <= friction else -math.copysign(friction, speed)
    along = speed*direction
    step = f32(f32(abs(stick)*row["air_drift_stick_mul"]) + row["aerial_drift_base"])
    if f32(along*step) >= 0 and f32(along+step) > target:
        step = -friction if f32(along-friction) >= target else f32(target-along)
        if f32(along+step) > limit:
            step = f32(limit-along)
    # Equal target and velocity subtract to +0 in the original coordinates.
    return step*direction if step else 0.0


def vectors(stats, disc):
    yield from prepare.encode(stats)
    with melee_stats.read_disc(disc) as read:
        for name, code in prepare.FILES.items():
            data = read("Pl"+code+".dat")[1]
            row = {}
            for key in ("air_drift_stick_mul", "aerial_drift_base", "air_drift_max", "aerial_friction"):
                raw, = struct.unpack_from(">f", data, prepare.FLOATS[key])
                if not 0 < raw < 10000 or bits(stats["fighters"][name][key]) != bits(raw):
                    raise ValueError("drift source mismatch")
                row[key] = raw
            limit, = struct.unpack_from(">f", data, 0x78)
            if not 0 < limit < 10000:
                raise ValueError("invalid horizontal limit")
            yield f"{code} {bits(limit)}"
            for sign in (-1, 1):
                for speed in (0., sign*2*limit):
                    for value, frames in ((1, 64), (0, 12), (-1, 96), (-.25, 32), (0, 52)):
                        stick = f32(sign*value)
                        for _ in range(frames):
                            accel = reference(row, limit, speed, stick)
                            speed = f32(speed+accel)
                            yield f"{bits(stick)} {bits(accel)} {bits(speed)}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("program", "stats", "disc"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    if not args.stats.resolve().is_relative_to(ROOT / "private"):
        raise SystemExit("Keep normalized rows private")
    stats = json.loads(args.stats.read_text(encoding="utf8"), object_pairs_hook=prepare.unique)
    result = subprocess.run([args.program.resolve(),"--vectors"], input="\n".join(vectors(stats, args.disc))+"\n",
                            capture_output=True, text=True, timeout=30,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                            getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
    n = len(prepare.FILES)
    expected = f"fighters={n} ticks={n*4*256} gameplay_accepted=0"
    if n != 23 or result.returncode or result.stdout.strip() != expected:
        raise SystemExit("Air drift comparison failed")
    print(expected)


if __name__ == "__main__":
    main()
