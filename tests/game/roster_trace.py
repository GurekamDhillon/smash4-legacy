"""Two-seat movement replay on supplied private landing rows and veteran stats.
From the repo root, build tests/game/roster_trace.cpp with net/input_transport.cpp
using clang++ -std=c++20 -ffp-contract=off -I runtime/ppc. Then run
python -B tests/game/roster_trace.py EXE ROSTER MOVES STATS [--csv private/trace.csv].
This exercises a scripted host, not title callbacks or live gameplay parity.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from roster_landings import prepare as validate, require

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "game"))
import prepare


def inputs(roster, moves, stats):
    course = json.loads((ROOT / "tracker/public/course.json").read_text(encoding="utf8"))
    ids = {c["id"]: c["name"] for stage in course["stages"] if stage["id"] == "roster"
           for c in stage["checks"] if c["id"].startswith("fighter-")}
    require(len(ids) == 58, "unexpected course")
    validate(roster, moves, ids)
    lines = list(prepare.encode(stats))
    fighters = sorted(moves["fighters"], key=lambda f: f["attribute_row"])
    for f in fighters:
        lines.append(" ".join(map(str, [f["attribute_row"], *(m["native_landing_lag"] for m in f["moves"])])))
    require({f["name"] for f in fighters if f["veteran"]} == set(prepare.FILES), "veteran set mismatch")
    for f in fighters:
        if f["veteran"]:
            name = f["name"]
            require(all(stats["fighters"][name]["landingair"+m["side"]+"_lag"] == m["melee_landing_lag"]
                        for m in f["moves"]), "veteran landing mismatch")
            lines.append(f'{f["attribute_row"]} {prepare.FILES[name]}')
    return "\n".join(lines)+"\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("program", "roster", "moves", "stats"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--csv", type=Path)
    args = parser.parse_args()
    private = ROOT / "private"

    def read(file):
        path = file.resolve(strict=True)
        require(private.resolve() == private and path.is_relative_to(private), "private input required")
        return json.loads(path.read_text(encoding="utf8"), object_pairs_hook=prepare.unique)

    source = inputs(read(args.roster), read(args.moves), read(args.stats))
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "IDLE_PRIORITY_CLASS", 0)
    cmd = [args.program.resolve()]
    if args.csv:
        require(args.csv.resolve().parent == private and args.csv.suffix == ".csv" and ":" not in args.csv.name,
                "choose a fresh .csv directly under private")
        with args.csv.open("x", encoding="ascii") as output:
            subprocess.run(cmd+["--csv"], input=source, text=True, stdout=output, check=True,
                           creationflags=flags, timeout=90)
    else:
        subprocess.run(cmd, input=source, text=True, check=True, creationflags=flags, timeout=90)


if __name__ == "__main__":
    main()
