"""Check roster_trace.cpp CSV from a separate scalar model and local disc.

python -B tests/game/compare_roster_trace.py ROSTER.json MOVES.json MELEE.iso TRACE.csv

The CSV must be the confirmed output from roster_trace.py --csv. Host events are
scripted. This checks the recorded response, not a game capture, position, live
command dispatch, claimant build, input hardware, or a production rollback.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from collections import Counter
import csv
from dataclasses import dataclass
from itertools import product, zip_longest
import json
import math
from pathlib import Path
import struct

import roster_trace
from roster_landings import SIDES, require
import hero_roster
import melee_stats as disc


HEADER = ("trial,frame,seat,attribute_row,veteran,manual_remote,facing,aerial,visits,"
          "pad,buttons,lx,ly,lag,last_contact,ground_action,vx,vy,flash").split(",")


def f32(x):
    return struct.unpack(">f", struct.pack(">f", x))[0]


@dataclass(frozen=True)
class Dash:
    initial: float
    acceleration: float
    top: float
    cap: float
    friction: float
    gain: float

    def advance(self, speed, age):
        """Along the facing direction at full stick, unit traction, then neutral.

        Melee NTSC ftCo_Dash_Enter/Phys, ftCo_Run_Phys and ftCo_RunBrake_Phys.
        Ground acceleration uses ftCommon_CalcGroundAccel_DashRun and Deaccel.
        No C++ adapter output feeds the next tick. The cap comes from the disc
        even though the test host supplies a deliberately high cap.
        """
        if age == 0 and speed != self.initial:
            return f32(speed + f32(self.initial - speed))
        if age >= 4:
            return max(0., f32(speed - self.friction))
        step = self.acceleration
        if age >= 2 and 0 < speed < self.top:
            ramp = f32(f32(1 - f32(speed / self.top)) * self.gain)
            step = f32(step * ramp)
        if f32(speed + step) > self.top:
            return min(self.cap, max(self.top, f32(speed - self.friction)))
        return f32(speed + step)


@dataclass(frozen=True)
class Profile:
    index: int
    landing: tuple
    dash: Dash | None = None


def sources(roster, moves, iso):
    # Cross-check the whole movement inventory and all 115 veteran aerial
    # lag values before reading unrounded binary32 fields for the oracle.
    refs = hero_roster.melee_refs(iso, include_parameters=True)
    with disc.read_disc(iso) as read:
        common = read("PlCo.dat")[1]
        rules = {key: disc.read(common, offset) for key, offset in disc.RULES.items()}
        roster_trace.inputs(roster, moves, dict(fighters=refs, rules=rules))
        def scalar(data, offset):
            return struct.unpack_from(">f", data, offset)[0]
        gain, traction = (scalar(common, k) for k in (0x5C, 0x60))
        require((gain, traction) == (f32(.4), 1.), "unsupported run rules")
        native, veterans = [], []
        for f in sorted(moves["fighters"], key=lambda row: row["attribute_row"]):
            index = f["attribute_row"]
            native.append(Profile(index, tuple(m["native_landing_lag"] for m in f["moves"])))
            if not f["veteran"]:
                continue
            attrs = read("Pl" + disc.FILES[f["name"]] + ".dat")[1]
            lag = tuple(scalar(attrs, disc.FLOATS["landingair"+s+"_lag"]) for s in SIDES)
            friction, initial, mul, base, top, cap = (
                scalar(attrs, k) for k in (0x18, 0x1C, 0x20, 0x24, 0x28, 0x34))
            require(0 < top <= cap < 10000 and 0 < initial <= cap
                    and 0 < friction < 10000 and 0 < mul + base < 10000, "invalid dash field")
            dash = Dash(initial, f32(mul + base), top, cap, f32(friction * traction), gain)
            veterans.append(Profile(index, lag, dash))
    require(len(native) == 58 and len(veterans) == 23, "incomplete profile set")
    return native + veterans, rules


def trial_rows(trial, seats, side, remote, face, rules):
    lags = [max(1, int(p.landing[(side+i) % 5] / 2)) for i, p in enumerate(seats)]
    start = [8 + lag for lag in lags]
    require(min(start) >= 9 and max(start) + 16 <= 52, "route outside capture")
    speeds = [0., 0.]
    dodge = []
    for direction in (face, -face):
        # Preserve binary32 angle rounding. Mirroring after computing the
        # velocity would hide a one- or two-ULP difference at negative x.
        angle = f32(math.atan2(f32(-.8), direction * f32(.6)))
        vx, vy = [f32(f32(rules["air_dodge_speed"]) * f32(fn(angle)))
                  for fn in (math.cos, math.sin)]
        decay = f32(rules["air_dodge_decay"])
        dodge.append(((abs(vx), vy), (f32(abs(vx) * decay), f32(vy * decay))))
    for frame in range(1, 53):
        twice = 2 <= frame < 9 or start[remote] <= frame < start[remote] + 7
        for seat, profile in enumerate(seats):
            manual = seat == remote
            facing = -face if seat else face
            aerial = (side + seat) % 5
            age = frame - start[seat]
            landed = age >= 2
            dash = profile.dash is not None and age >= 12
            buttons = 16 if manual and frame == 2 else 32 if age == 0 else 0
            x = 60 if age == 0 else 100 if dash and age < 16 else 0
            y = -80 if age == 0 else 0
            if landed:
                lag = max(0, int(rules["air_dodge_landing_lag"]) - (age - 2))
            else:
                lag = max(0, lags[seat] + 5 - frame) if frame >= 5 else 0
            contact = 2 + aerial % 2 if landed else 0
            flash = f32(f32(.85) * min(1, (15 - frame) / 4)) if manual and 5 <= frame < 15 else 0.
            action = 0
            vertical = 0.
            if dash:
                action = 2 if age < 14 else 3 if age < 16 else 4
                speeds[seat] = profile.dash.advance(speeds[seat], age - 12)
            elif age >= 0:
                speeds[seat], vertical = dodge[seat][int(age > 0)]
                if landed:
                    vertical = 0.
            yield (trial, frame, seat, profile.index, int(profile.dash is not None), int(manual),
                   facing, aerial, 1 + int(twice), 3 - seat, buttons, facing*x, y, lag,
                   contact, action, facing*speeds[seat], vertical, flash)


def schedule(profiles, rules):
    cases = product(range(81), range(5), (0, 1), (1, -1))
    for trial, (i, side, remote, face) in enumerate(cases, 1):
        seats = profiles[i], profiles[(i + 1 + side) % 81]
        yield from trial_rows(trial, seats, side, remote, face, rules)


def compare(stream, expected):
    rows = csv.reader(stream, strict=True)
    require(next(rows, None) == HEADER, "unexpected trace header")
    totals = Counter()
    for line, (row, ref) in enumerate(zip_longest(rows, expected), 2):
        if ref is None or row is None or len(row) != len(HEADER):
            raise ValueError(f"missing, extra or malformed data at line {line}")
        for i, (field, target) in enumerate(zip(row, ref)):
            if i < 16:
                match = field == str(target)
            else:
                value = f32(float(field))
                match = math.isfinite(value) and value == target
            if not match:
                raise ValueError(f"trial {ref[0]}, frame {ref[1]}, seat {ref[2]}: {HEADER[i]}")
        totals["seat_frames"] += 1
        totals["replayed_ticks"] += int(ref[2] == 0 and ref[8] == 2)
        if ref[15]:
            totals[{2: "dash", 3: "run", 4: "brake"}[ref[15]]] += 1
            totals["stopped"] += int(ref[16] == 0)
    return totals


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("roster", "moves", "iso", "trace"):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    private = roster_trace.ROOT / "private"
    for path in (args.roster, args.moves, args.trace):
        require(private.resolve() == private and path.resolve(strict=True).is_relative_to(private),
                "keep local reports and trace under private/")
    def read(path):
        return json.loads(path.read_text(encoding="utf8"), object_pairs_hook=roster_trace.prepare.unique)
    profiles, rules = sources(read(args.roster), read(args.moves), args.iso)
    with args.trace.open("r", encoding="ascii", newline="") as stream:
        counts = compare(stream, schedule(profiles, rules))
    require(counts["seat_frames"] == 1620 * 52 * 2 and counts["replayed_ticks"] == 1620 * 14,
            "unexpected schedule size")
    print("PASS scripted roster CSV", dict(counts), "gameplay_accepted=0")


if __name__ == "__main__":
    main()
