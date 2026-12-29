"""Recheck a scripted attack test against an independent repeat and no-attack control.

Only the A/B buttons may differ. Visual interpretation of damage still requires
both original displays. The log records draw commands, not percent or hit events.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory

from direct_session import check
import title_reference as ref


def inputs(path, frames):
    with TemporaryDirectory() as tmp:
        seats = ref.title_pair.split_recording(path, frames, Path(tmp))
        changes = []
        for seat in seats:
            rows = map(str.split, seat.read_text().splitlines()[1:])
            changes.append({int(r[0]): (r[2], frozenset(r[3].removesuffix("+").split("+")) - {"none"},
                                        *map(int, r[4:])) for r in rows})
    lines = [s for line in path.read_text(encoding="utf8").splitlines()
             if (s := line.partition("#")[0].strip())]
    return ref.review_seats.script_id(lines), changes


def isolate(main, control, frames, fight, observe):
    held, neutral = [None]*2, [None]*2
    counts = [0, 0]
    first = None
    for tick in range(frames):
        for seat in (0, 1):
            a = held[seat] = main[seat].get(tick, held[seat])
            b = neutral[seat] = control[seat].get(tick, neutral[seat])
            if tick < fight:
                check(a == b, "different setup")
                continue
            check((a[0], *a[2:]) == (b[0], *b[2:]) and
                  a[1] <= {"a", "b"} and not b[1], "different movement or non-attack input")
            if a[1] and tick <= observe:
                if first is None:
                    first = tick
                counts[seat] += 1
    check(first is not None, "no attack by observation")
    return first, counts


def review(trace, repeat, control, attacks, neutral, revision, frames, fight, observe):
    check(all(type(n) is int for n in (frames, fight, observe)) and
          0 < fight <= observe < frames <= 65535, "invalid observation interval")
    check(not trace.samefile(repeat), "separate repeat file required")
    def load(path):
        return ref.verify.read_trace(path, 0, frames, 0, boot_until=fight-1)
    meta, rows = load(trace)
    check(re.fullmatch(r"[a-f0-9]{40}", revision) and meta["revision"] == revision and
          meta["system_functions_missing"] == "0", "wrong revision or missing services")
    check(load(repeat) == (meta, rows), "unrepeatable attack recording")
    other, baseline = load(control)
    actual_id, actual = inputs(attacks, frames)
    base_id, base = inputs(neutral, frames)
    check(actual_id == meta["script"] and other == dict(meta, script=base_id),
          "different build, start or recording")
    first, counts = isolate(actual, base, frames, fight, observe)
    check(rows[:first] == baseline[:first], "diverged before attack")
    def changed(indices):
        return [i for i in range(first, observe+1)
                if any(rows[i][k] != baseline[i][k] for k in indices)]
    state = changed((2, 3))
    draw = changed((4,))
    check(state and draw and draw[-1] == observe, "missing state or observed draw difference")
    return dict(frames=frames, fight=fight, observe=observe, revision=revision,
                first_attack=first, pressed_ticks_by_seat=counts, first_state_change=state[0],
                first_draw_change=draw[0], changed_draw_ticks=len(draw),
                changed_sound_ticks=len(changed((5,))), repeated_rows=frames,
                damage_verified=False, gameplay_accepted=False)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("trace", "repeat", "control", "attacks", "neutral"):
        p.add_argument("--"+name, required=True, type=Path)
    for name in ("frames", "fight", "observe"):
        p.add_argument("--"+name, type=int, required=True)
    p.add_argument("--revision", required=True)
    try:
        print(json.dumps(review(**vars(p.parse_args())), sort_keys=True))
    except (OSError, ValueError, RuntimeError, KeyError, IndexError, ref.verify.Failed):
        p.exit(1, "Incomplete attack comparison. Check the three traces and both scripts.\n")
