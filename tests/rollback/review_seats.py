"""Review existing title110 seat captures locally. No title launch or automatic approval.

python -B tests/rollback/review_seats.py private/full/title110 [--seat neutral|p1|p2]
A single seat is a diagnostic only. For the full comparison, review the original
3006 TV and GamePad pictures against neutral. Identify each fighter and note
which moved, in which direction and whether the other one remained still.
Distinct hashes alone cannot say what changed. Keep pictures and logs private.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

import verify

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import run_evidence

SEATS = {"neutral": (0, 0), "p1": (100, 0), "p2": (0, -100)}
BUTTONS = "a b x y l r zl zr plus minus home up down left right sl sr".split()


def need(test, message):
    if not test:
        raise ValueError(message)


def script_id(rows):
    """The runtime/driver/script.cpp ID for the exact reviewed records only."""
    value = 0xcbf29ce484222325
    for row in rows[1:]:
        f, seat, kind, keys, *axes = row.split()
        bits = 0
        if keys != "none":
            for name in keys.removesuffix("+").split("+"):
                bits |= 1 << BUTTONS.index(name)
        for word in (int(f), int(seat), ["none", "gamepad", "pro", "gamecube"].index(kind), bits, *map(int, axes)):
            for byte in word.to_bytes(8, "little", signed=True):
                value = ((value ^ byte) * 0x100000001b3) & 0xffffffffffffffff
    return f"{value:016X}"


def inputs(recording, name):
    a, b = SEATS[name]
    return ([recording[0]] + [r for r in recording[1:] if int(r.split()[0]) < 3000] +
            [f"3000 1 gamepad none {a} 0 0 0 0 0", f"3000 2 pro none {b} 0 0 0 0 0"])


def baseline(home, recording):
    repeat, full = verify.read_trace(home/"repeat1/title.txt", 0, 3126, 0, boot_until=2999)
    first = verify.read_trace(home/"replay/straight-0.txt", 3000, 3126, 0)
    verify.compare(first, verify.read_trace(home/"replay/straight-1.txt", 3000, 3126, 0))
    meta, rows = first
    need(meta == dict(repeat, **{"from": "3000"}) and rows == full[3000:], "baseline disagreement")
    need(meta["script"] == script_id(recording) and meta["system_functions_missing"] == "0"
         and re.fullmatch("[a-f0-9]{40}", meta["revision"]), "wrong recording or build")
    return meta, full[2998:3007]


def trace(lines, reference, token):
    meta, baseline_rows = reference
    wanted = dict(meta, script=token, frames="3007", **{"from": "2998"})
    header = ["s4 frame log 1", *(k+" "+wanted[k] for k in verify.HEADERS), " ".join(verify.FIELDS)]
    need(lines[:11] == header, "capture build, script or range mismatch")
    need(len(lines) == 22 and lines[-2:] == ["restores 1 different 0", "complete"],
         "missing, incomplete or divergent restore")
    rows = []
    for n, line in enumerate(lines[11:-2]):
        need(verify.ROW.fullmatch(line), "bad capture hash")
        row = line.split()
        need(row[:2] == [str(n+2998), str(n+2739)], "broken frame or picture cadence")
        rows.append(row)
    need(rows[:2] == baseline_rows[:2], "different state before the probe")
    changed = {key: [int(r[0]) for r, b in zip(rows[2:], baseline_rows[2:]) if r[i] != b[i]]
               for i, key in enumerate(verify.FIELDS[2:], 2)}
    return changed, rows[-1][4]


def picture(path):
    width, height, pixels = run_evidence.read_picture(path)
    need(not run_evidence.is_blank(pixels), "blank picture")
    # Compare the displayed channels. A metadata or alpha difference is insufficient.
    visible = hashlib.sha256()
    for i in range(3):
        visible.update(pixels[i::4])
    return dict(size=[width, height], rgb_digest=visible.hexdigest(),
                sha256=hashlib.sha256(path.read_bytes()).hexdigest())


def seat(home, name, recording, ref):
    folder = home/("stick-"+name)
    rows = inputs(recording, name)
    need((folder/"input.txt").read_text(encoding="ascii").splitlines() == rows, "unexpected input edits")
    token = script_id(rows)
    path = folder/"trace.txt"
    changed, draw = trace(path.read_text(encoding="ascii").splitlines(), ref, token)
    if name == "neutral":
        need(not any(changed.values()), "neutral differs from the original")
    else:
        need(3006 in changed["drawn"], "no changed endpoint draw")
    review = json.loads((folder/"review.json").read_text(encoding="utf8"))
    need(review["seat"] == name and review["frame"] == 3006 and review["accepted"] is False
         and type(review["restores"]) is int and review["restores"] == 1
         and type(review["differences"]) is int and review["differences"] == 0, "wrong capture receipt")
    screens = run_evidence.read_screens(folder)
    need(screens and list(screens) == [3004, 3005, 3006], "missing screen samples")
    images = {}
    for side in ("tv", "gamepad"):
        for row in screens.values():
            state, lit, changed_frame = row[side]
            need(row["swaps"] == 1 and state == "new" and lit >= run_evidence.BLACK and changed_frame == 1,
                 "unusable screen cadence")
        part = Path("pictures")/f"3006-{side}.bmp"
        images[side] = dict(path=(folder.relative_to(home)/part).as_posix(), **picture(folder/part))
    return dict(script_id=token, input_sha256=hashlib.sha256((folder/"input.txt").read_bytes()).hexdigest(),
                trace_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                left_x=SEATS[name], changed=changed, endpoint_draw=draw, pictures=images)


def review(home, recording, only=None):
    ref = baseline(home, recording)
    runs = {k: seat(home, k, recording, ref) for k in ([only] if only else SEATS)}
    if not only:
        need(len({r["endpoint_draw"] for r in runs.values()}) == 3, "duplicate draw endpoint")
        for side in ("tv", "gamepad"):
            pictures = [r["pictures"][side] for r in runs.values()]
            need(all(p["size"] == pictures[0]["size"] for p in pictures), "different picture dimensions")
            need(len({p["rgb_digest"] for p in pictures}) == 3, "duplicate visible picture")
    return dict(scope="single-seat diagnostic" if only else "manual comparison required",
                revision=ref[0]["revision"], baseline=ref[0]["script"], frame=3006,
                replay="one seven-step endpoint comparison per capture, zero differences reported",
                accepted=False, player_identity_verified=False, observations=runs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("home", type=Path)
    parser.add_argument("--seat", choices=SEATS)
    args = parser.parse_args()
    try:
        recording = verify.preview_records(ROOT/"tools/native-preview/GamePad-Pro.txt")
        need(recording, "unrecognized recording")
        result = review(args.home, recording, args.seat)
    except (ValueError, KeyError, TypeError, OSError, verify.Failed) as exc:
        raise SystemExit(f"Incomplete seat review: {exc}") from None
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
