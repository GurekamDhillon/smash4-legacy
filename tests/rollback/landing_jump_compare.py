"""Compare three private landing_jump_match stdout files for one button pair.

The original, unlabelled X route is selected by omitting --buttons.
Check process exits, stderr, executable and installation separately.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import re


MODES = ("stock", "0,10", "10,0")
BUTTONS = ("x,x", "x,y", "y,x", "y,y")
LAND, SQUAT, RISE = (52, 35), (66, 51), (71, 55)
END = "COMPLETE 129 controls, 13 tap branches, 24 corrections plus 24 held checkpoints, 2 hold passes"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def compare(files, buttons=None):
    require(buttons is None or buttons in BUTTONS, "invalid binding")
    masks = tuple(4 if key == "x" else 8 for key in (buttons or "x,x").split(","))
    stock = {}
    counts = dict(seat_ticks=0, boundaries=0, reported_sweep_steps=0, compared_sweep_steps=0)
    digests = {}
    for mode, raw in zip(MODES, files, strict=True):
        lines = iter(raw.decode("ascii").splitlines())

        def expect(value):
            require(next(lines, None) == value, f"{mode} expected {value}")

        def numbers(prefix, size, hashes=0):
            parts = next(lines, "").split()
            start = len(prefix.split())
            require(len(parts) == start + size + hashes and parts[:start] == prefix.split()
                    and all(v.isdigit() and int(v) < 2**32 for v in parts[start:start+size])
                    and all(re.fullmatch("[0-9A-F]{16}", v) for v in parts[start+size:]),
                    f"{mode} malformed {prefix}")
            return tuple(map(int, parts[start:start+size])) + tuple(parts[start+size:])

        expect("window " + mode)
        if buttons is not None:
            expect("buttons " + buttons)
        expect("control 129")
        windows = (10, 10) if mode == "stock" else tuple(map(int, mode.split(",")))
        for branch in range(-1, 13):
            lead = 10 if branch == 12 else branch
            blocked = [w < 10 and lead > w for w in windows]
            first = min((SQUAT[s]-lead for s in range(2) if blocked[s]), default=88)
            effective = min((SQUAT[s]-lead for s in range(2) if not blocked[s]), default=88)
            for k in range(88):
                prefix = f"tick {branch} {k}"
                row = numbers(prefix, 7, 4)
                if mode == "stock":
                    stock[branch, k] = row
                elif k < first:
                    require(row == stock[branch, k], f"{mode} changed before press at {prefix}")
                elif k == first:
                    require(row[7] != stock[branch, k][7], f"{mode} unchanged memory at {prefix}")
                # When P2's earlier press is blocked, only the filter's
                # private mask can differ until P1's press reaches the title.
                if branch >= 0 and k < effective:
                    require(row[6:] == stock[-1, k][6:], f"{mode} no-tap mismatch at {prefix}")
                for s in range(2):
                    context = f"{mode} P{s+1} {prefix}"
                    press = SQUAT[s] - lead
                    down = press <= k <= (SQUAT[s] if branch == 12 else press)
                    mask = masks[s] if blocked[s] and down else 0
                    require(row[4+s] == mask, context + " suppression mask")
                    state = row[2*s:2*s+2]
                    accepted = 0 <= lead <= windows[s]
                    if k == LAND[s]:
                        require(state == (24, 109), context + " contact")
                    if k == SQUAT[s]:
                        require((state == (10, 24)) == accepted, context + " squat")
                    if k == RISE[s]:
                        require((state == (11, 26)) == accepted, context + " rise")
                    if mode != "stock":
                        ref = stock[-1 if blocked[s] else branch, k]
                        require(state == ref[2*s:2*s+2], context + " stock comparison")
                        counts["seat_ticks"] += 1
            if branch < 12:
                expect(f"checked {branch}")
        if mode != "stock":
            steps = 0
            for seat in range(2):
                for window in range(11):
                    for lead in (0, window, window+1):
                        key = f"boundary {seat} {window} {lead}"
                        if buttons is not None:
                            start = SQUAT[seat] - lead - 1
                            for k in range(start, start+7):
                                label = f"{seat} {window} tick {lead} {k}"
                                expected = numbers("reference " + label, 7, 4)
                                restored = numbers("restored " + label, 7, 4)
                                require(restored == expected, f"{mode} rewind mismatch {label}")
                                for s in range(2):
                                    size = window if s == seat else 0
                                    blocked = size < 10 and lead > size
                                    mask = masks[s] if blocked and k == SQUAT[s]-lead else 0
                                    require(restored[4+s] == mask, f"{mode} rewind mask {label}")
                                    ref = stock[-1 if blocked else lead, k]
                                    require(restored[2*s:2*s+2] == ref[2*s:2*s+2],
                                            f"{mode} rewind state {label}")
                                counts["compared_sweep_steps"] += 1
                        row = numbers(key, 5)
                        steps += 7
                        require(row[4] == steps, f"{mode} {key} rewind count")
                        for s in range(2):
                            ref = lead if lead <= (window if s == seat else 0) else -1
                            require(row[s] == stock[ref, SQUAT[s]][2*s] and
                                    row[s+2] == stock[ref, RISE[s]][2*s+1],
                                    f"{mode} {key} P{s+1} stock comparison")
                        counts["boundaries"] += 1
            expect("SWEEP 66 462")
            counts["reported_sweep_steps"] += steps
        expect(END)
        require(next(lines, None) is None, f"{mode} trailing output")
        digests[mode] = hashlib.sha256(raw).hexdigest()
    return dict(buttons=buttons or "implicit x,x", sha256=digests, **counts)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs=3, type=Path, metavar="LOG", help="stock, 0,10 then 10,0")
    parser.add_argument("--buttons", choices=BUTTONS)
    args = parser.parse_args()
    try:
        print(json.dumps(compare((f.read_bytes() for f in args.files), args.buttons), indent=2))
    except (OSError, ValueError) as error:
        parser.error(str(error))
