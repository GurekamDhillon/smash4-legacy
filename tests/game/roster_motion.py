"""Independent binary32 takeoff oracle and movement parameter binding sweep.
Run python -B tests/game/roster_motion.py private/roster_motion.exe private/stats.json.
Only local Melee rows are read. No fighter traces or movement parity are claimed.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "game"))
import prepare


def f32(x):
    return struct.unpack(">f", struct.pack(">f", x))[0]


def reference(row):
    p = {k: f32(v) for k, v in row.items()}
    speeds = [p["walk_max_vel"], p["dash_initial_velocity"], p["dash_max_velocity"],
              2 * p["dash_max_velocity"]]
    limit = p["jump_h_max_velocity"]
    for speed in [0, *speeds, *(-v for v in speeds)]:
        carry = f32(speed * p["ground_to_air_jump_momentum_multiplier"])
        for position in range(-100, 101):
            stick = f32(position / 100)
            move = f32(stick * p["jump_h_initial_velocity"])
            vx = min(limit, max(-limit, f32(carry + move)))
            yield speed, stick, vx, p["jump_v_initial_velocity"], p["hop_v_initial_velocity"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("source", type=Path)
    args = parser.parse_args()
    if not args.source.resolve().is_relative_to(ROOT / "private"):
        raise SystemExit("Keep the source table private")
    stats = json.loads(args.source.read_text(encoding="utf8"), object_pairs_hook=prepare.unique)
    lines = list(prepare.encode(stats))
    for name, code in sorted(prepare.FILES.items(), key=lambda pair: pair[1]):
        row = stats["fighters"][name]
        words = [struct.unpack(">I", struct.pack(">f", row[k]))[0] for k in list(prepare.FLOATS)[:24]]
        lines.append(" ".join(map(str, (code, *words, row["max_jumps"]))))
        lines.extend(" ".join(map(str, entry)) for entry in reference(row))
    result = subprocess.run([args.program.resolve()], input="\n".join(lines)+"\n", text=True,
                            capture_output=True, timeout=60,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                            getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
    ports = len(prepare.FILES)**2 * 2
    expected = f"ports={ports} fields={ports*25} takeoffs={ports*9*201*2} gameplay_accepted=0"
    if result.returncode or result.stdout.strip() != expected:
        raise SystemExit("Movement binding or takeoff comparison failed")
    print(expected)


if __name__ == "__main__":
    main()
