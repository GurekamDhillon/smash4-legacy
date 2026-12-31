"""Create the private fast-descent input and verify its headless trace."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
from pathlib import Path

from auto_landing_compare import read, require


def script(original):
    require(hashlib.sha256(original).hexdigest() ==
            "44b0954a580c67e655a7ac21049935d4128540e7f073f82a2119b11efddc2caf",
            "unrecognized route")
    lines = [line for index, line in enumerate(original.decode("ascii").splitlines())
             if not index or int(line.split()[0]) < 3253]
    for tick in range(76):
        for seat, (device, attack, down, press) in enumerate(
                (("gamepad", 25, 28, 40), ("pro", 17, 20, 29)), 1):
            buttons = "x" if tick in (0, press) else "a" if tick == attack else "none"
            # Script axes are integer percentages. The native API uses [-1,1].
            y = -100 if tick == down else 0
            lines.append(f"{3253+tick} {seat} {device} {buttons} 0 {y} 0 0 0 0")
    return ("\n".join(lines) + "\n").encode("ascii")


def verify(observation, trace):
    samples, _ = read(observation, "0,10")
    rows = trace.read_bytes().decode("ascii").splitlines()
    require(rows[:3] == ["diagnostic Legacy landing jump windows 0 10",
                         "diagnostic Legacy automatic landing requested",
                         "s4 frame log 1"], "wrong profile")
    require(rows[8:12] == ["start_time 0", "from 3253", "frames 3329",
                           "system_functions_missing 0"], "scope")
    require(rows[-2:] == ["restores 221 different 0", "complete"], "rollback")
    steps = rows[13:-2]
    require(len(steps) == 76, "frame count")
    for tick, row in enumerate(steps):
        args = row.split()
        require(args[0] == str(3253+tick), ("frame", tick))
        expected = samples[1, 5, tick][4:]
        require([a.lower() for a in args[1:]] == list(expected),
                ("CLI diverged from the full-game branch", tick))
    print(rows[3], "76 matching frames, 221 successful restores")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="mode", required=True)
    generate = sub.add_parser("prepare")
    generate.add_argument("input", type=Path)
    generate.add_argument("output", type=Path)
    compare = sub.add_parser("verify")
    compare.add_argument("observation", type=Path)
    compare.add_argument("trace", type=Path)
    args = parser.parse_args()
    if args.mode == "prepare":
        require(args.output.resolve().is_relative_to(Path(__file__).resolve().parents[2] / "private"),
                "choose a new private path")
        data = script(args.input.read_bytes())
        with args.output.open("xb") as dest:
            dest.write(data)
    else:
        verify(args.observation, args.trace)
