"""Convert the project's private stats.json to the native parameter input.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import math
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from melee_stats import FILES, FLOATS, RULES

EXPECTED = dict(launch_speed_per_knockback=.03, hitstun_per_knockback=.4,
                launch_speed_decay=.051, shield_health=60, air_dodge_speed=3.1,
                air_dodge_decay=.9, air_dodge_landing_lag=10)


def unique(pairs):
    fields = dict(pairs)
    if len(fields) != len(pairs):
        raise ValueError("duplicate JSON field")
    return fields


def require_keys(values, keys, label):
    if not isinstance(values, dict) or set(values) != set(keys):
        raise ValueError(f"{label} is incomplete or has unexpected fields")


def bits(value):
    if type(value) not in (int, float) or not 0 <= value < 10000 or not math.isfinite(value):
        raise ValueError("expected a finite, nonnegative parameter")
    return struct.unpack(">I", struct.pack(">f", value))[0]


def encode(data):
    require_keys(data, ["rules", "fighters"], "stats")
    require_keys(data["rules"], RULES, "rule set")
    require_keys(data["fighters"], FILES, "fighter set")
    yield "s4-parameters-v1"
    for name in RULES:
        n = bits(data["rules"][name])
        if n != bits(EXPECTED[name]):
            raise ValueError(f"unexpected rule {name}")
        yield f"{name} {n}"
    for name, code in FILES.items():
        fighter = data["fighters"][name]
        require_keys(fighter, [*FLOATS, "max_jumps"], code)
        yield f"fighter {code}"
        for key in FLOATS:
            value = fighter[key]
            word = bits(value)
            if key in ("weight", "gravity", "dash_max_velocity", "hop_v_initial_velocity") and not word:
                raise ValueError(f"{code} has an invalid {key}")
            if key == "jump_startup_time" and (value < 1 or int(value) != value):
                raise ValueError(f"{code} has invalid jump startup")
            yield f"{key} {word}"
        jumps = fighter["max_jumps"]
        if type(jumps) != int or not 2 <= jumps <= 64:
            raise ValueError(f"{code} has an invalid jump count")
        yield f"max_jumps {jumps}"
    yield "end"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stats", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    private = ROOT / "private"
    if private.is_symlink() or private.resolve() != private or not args.output.resolve().is_relative_to(private):
        parser.error("write only to a fresh file inside this checkout's ignored private folder")
    data = json.loads(args.stats.read_text(encoding="utf-8"), object_pairs_hook=unique)
    text = "\n".join(encode(data)) + "\n"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("x", encoding="ascii", newline="\n") as output:
        output.write(text)
    print(f"Prepared {len(FILES)} fighters, {len(FLOATS) + 1} fields each and {len(RULES)} rules")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as error:
        sys.exit(f"Parameter import stopped. {error}")
