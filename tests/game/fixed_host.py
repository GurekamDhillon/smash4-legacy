"""Synthetic fixed-contact rollback through production host code. No title or sockets."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import ctypes
import hashlib
from itertools import product
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import sys
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = next(p for p in HERE.parents if (p / "game/runtime_adapter.h").is_file())
sys.path.insert(0, str(ROOT / "tests/game"))
import motion
from scripts import encode, movements, require

FRAMES = 60
SHAPES = ((1, 0), (-1, 0), (0, 1), (0, -1))
CASES = list(product((0, 50, 100), (0, 1), range(4), (0, 1), (5, 6)))


def f32(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]


def unpack(bits):
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def routes():
    timing = dict(jump=4, descent=24, attack=20, run=20, turn=3)
    result = {case.damage: case for case in movements(timing) if case.setup == "fixed-hit"}
    require(list(result) == [0, 50, 100], "fixed-hit schedule changed")
    for damage, case in result.items():
        require(case.name == f"launch-{damage}" and case.events == ("hit", "launch"), "wrong scenario")
    return result


def scalar(damage, axis, squat):
    # Independent fixture oracle. No input from the candidate, adapter or captured rows.
    hit = 5
    lag = 4 if squat else 6
    release = hit + lag
    kb = 36 + damage // 2
    if squat:
        kb = f32(kb * f32(2/3))
    speed = f32(kb * f32(.03))
    stun = int(f32(kb * f32(.4)))
    x = y = 0.
    for t in range(FRAMES):
        if t > release:
            speed = max(0., f32(speed - f32(.051)))
        dx, dy = SHAPES[axis]
        vx, vy = (dx*speed, dy*speed) if t >= release else (0., 0.)
        x, y = f32(x + vx), f32(y + vy)
        yield (0, int(t == hit), damage + 9*(t >= hit),
               max(0, stun-max(t-release, 0)) if t >= hit else 0,
               lag if t == hit else 0, int(t == hit), int(t == release),
               x, y, vx, vy, kb if t >= hit else 0.)


def row(t, fields):
    # Status labels and free-space position describe the fixture scene only.
    victim, attacker, damage, stun, _, hit, launch, x, y, vx, vy, _ = fields
    events = (["hit"] if hit else []) + (["launch"] if launch else [])
    return dict(frame=t, pads=[victim]+6*[0]+[attacker]+6*[0],
                x=x, y=y, vx=vx, vy=vy, damage=damage, events=events,
                action="fixture-stun" if stun else "fixture-neutral",
                phase="recovery" if stun else "ready", grounded=not (vx or vy or x or y),
                actionable=not stun, facing=1)


def compare(text, identity):
    plans = routes()
    _, checksum, pads = encode(plans[0].changes, FRAMES)
    lines = text.splitlines()
    require(len(lines) == 1 + len(CASES)*(FRAMES+1), "incomplete or extra records")
    require(lines[0] == "fixed-host-v1 " + checksum, "script identity")
    it = iter(lines[1:])
    for damage, seat, axis, squat, first in CASES:
        case = plans[damage]
        require(encode(case.changes, FRAMES)[1:] == (checksum, pads), "scripts diverged")
        tag = f"{damage} {seat} {axis} {squat} {first}"
        require(next(it) == f"case {tag} 1 7", "missing, duplicate or shallow correction " + tag)
        predicted = []
        for _ in range(FRAMES):
            values = list(map(int, next(it).split()))
            require(len(values) == 12 and all(v in (0, 1) for v in values[5:7]), "malformed frame")
            predicted.append((*values[:7], *map(unpack, values[7:])))
        expected = list(scalar(damage, axis, squat))
        header = dict(schema=motion.SCHEMA, fighter="synthetic", case=case.name, frames=FRAMES,
                      setup=case.setup, stage="free-space", damage=damage, fixed_hit="fixture-" + tag.replace(" ", "-"),
                      script=checksum)
        ref = "synthetic-scalar-1"
        traces = [dict(header=dict(header, role=role, build=build), rows=[row(i, v) for i, v in enumerate(data)])
                  for role, build, data in (("reference", ref, expected), ("candidate", identity, predicted))]
        try:
            require(motion.check_case(case, header, ref, identity, pads, traces) == 5, "contact")
        except ValueError as err:
            raise ValueError(f"case {tag}: {err}") from err
        for t, (want, got) in enumerate(zip(expected, predicted, strict=True)):
            require(want == got, f"case {tag} frame {t} reaction, hitlag or hitstun")
    return dict(scope="scripted-contact host only", cases=len(CASES), frames_checked=len(CASES)*FRAMES,
                corrected_frames=len(CASES)*7, script=checksum, candidate_sha256=identity,
                title_validated=False, performance_validated=False, approved=False)


def negatives(text, identity):
    # Mutate only the host capture, never the independent scalar inputs.
    lines = text.splitlines()
    count = 0
    for t, column, replacement, reason in (
        (5, 1, 0, "applied pads"), (5, 2, 8, "damage"), (5, 3, 13, "hitstun"),
        (5, 4, 5, "hitlag"), (5, 5, 0, "events"), (11, 6, 0, "events"),
        (11, 7, 0, "field x"), (11, 9, 0, "field vx"), (12, 10, 1065353216, "field vy"),
        (5, 11, 0, "reaction"), (23, 3, 5, "action")):
        changed = lines.copy()
        parts = changed[t+2].split()
        parts[column] = str(replacement)
        changed[t+2] = " ".join(parts)
        try:
            compare("\n".join(changed), identity)
        except ValueError as err:
            require(reason in str(err), "unexpected rejection " + str(err))
            count += 1
        else:
            raise ValueError("drift accepted " + reason)
    for altered, reason in ((text.replace("5 1 7\n", "5 1 6\n", 1), "shallow"),
                            (text.replace("fixed-host-v1", "other", 1), "identity"),
                            ("\n".join(lines[:-1]), "incomplete")):
        try:
            compare(altered, identity)
        except ValueError as err:
            require(reason in str(err), "unexpected rejection " + str(err))
            count += 1
        else:
            raise ValueError("invalid capture accepted")
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=shutil.which("clang++") or "clang++")
    args = parser.parse_args()
    kw = {}
    if os.name == "nt":
        require(ctypes.windll.kernel32.SetPriorityClass(ctypes.c_void_p(-1), 0x40), "idle priority unavailable")
        kw.update(creationflags=sp.CREATE_NO_WINDOW | sp.IDLE_PRIORITY_CLASS)
    else:
        os.nice(10)
    with TemporaryDirectory(dir=HERE if HERE.is_relative_to(ROOT/"private") else None) as temp:
        exe = Path(temp)/("fixed_peer.exe" if os.name == "nt" else "fixed_peer")
        script = Path(temp)/"pads.txt"
        script.write_text(encode(routes()[0].changes, FRAMES)[0], encoding="ascii")
        env = dict(os.environ, TMP=temp, TEMP=temp, TMPDIR=temp)
        sp.run([args.compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-O0", "-ffp-contract=off",
                "-I.", "-Iruntime/ppc", HERE/"fixed_peer.cpp", "runtime/driver/script.cpp",
                "net/input_transport.cpp", "-o", exe], env=env, cwd=ROOT, check=True, timeout=180, **kw)
        identity = hashlib.sha256(exe.read_bytes()).hexdigest()
        result = sp.run([exe, script], cwd=temp, env=env, text=True, capture_output=True, timeout=60, **kw)
        require(result.returncode == 0 and not result.stderr, "native failure " + result.stderr[:200])
        summary = compare(result.stdout, identity)
        summary["rejected_mutations"] = negatives(result.stdout, identity)
        print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
