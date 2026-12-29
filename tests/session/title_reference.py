"""Check one title loopback receipt against an independent uninterrupted trace.

This is an offline diagnostic. The trace revision is checked, but a receipt
alone does not attest the peer binary, live input, rendering or remote play.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory

import title_pair
from direct_session import check, offline_digest
import review_seats
import verify


def packed(fields):
    """Independent host/pad_wire.h encoding of one validated script record."""
    kind, held, *values = fields
    buttons = 0
    if held != "none":
        for name in held.removesuffix("+").split("+"):
            buttons |= 1 << review_seats.BUTTONS.index(name)
    value = (("none", "gamepad", "pro", "gamecube").index(kind) << 17) | buttons
    for x in map(int, values[:4]):
        value = value * 201 + abs(2*x) - (x < 0)
    for x in map(int, values[4:]):
        value = value * 101 + x
    return value.to_bytes(8, "little")


def controls(recording, frames):
    with TemporaryDirectory() as folder:
        seats = title_pair.split_recording(recording, frames, Path(folder))
        changes = []
        for seat in seats:
            rows = map(str.split, seat.read_text().splitlines()[1:])
            changes.append({int(row[0]): packed(row[2:]) for row in rows})
    h = hashlib.blake2b(digest_size=32)
    last = [b"", b""]
    for tick in range(frames):
        for slot, updates in enumerate(changes):
            last[slot] = updates.get(tick, last[slot])
            h.update(last[slot])
    return h.hexdigest()


def review(receipt, trace, recording, revision, frames, fight):
    check(16 <= frames <= 65535 and 0 < fight < frames, "invalid reference interval")
    check(receipt["scope"] == "headless loopback" and receipt["gameplay_accepted"] is False,
          "expected a single headless loopback result")
    delay = receipt["delay_ms"]
    check(type(delay) is int and delay in title_pair.DELAYS, "invalid delay")
    baseline = receipt["peers"][0]["games"][0]["early_inputs"] is False
    games = title_pair.validate(receipt["peers"], frames, "headless-title", baseline, delay)
    meta, rows = verify.read_trace(trace, 0, frames, 0, boot_until=fight-1)
    check(re.fullmatch("[0-9a-f]{40}", revision) and meta["revision"] == revision and
          meta["system_functions_missing"] == "0", "wrong reference build or unresolved services")
    pads = controls(recording, frames)
    records = [s for line in recording.read_text(encoding="utf8").splitlines()
               if (s := line.partition("#")[0].strip())]
    check(review_seats.script_id(records) == meta["script"], "reference recording differs")
    state, output = offline_digest(rows)
    for game in games:
        for key, value in (("controls_digest", pads), ("swaps", int(rows[-1][1])),
                           ("state_digest", state), ("output_digest", output)):
            check(game[key] == value, "reference mismatch on " + key)
    return dict(frames=frames, peers=2, delay_ms=delay, early_inputs=not baseline,
                reference_revision=revision, swaps=games[0]["swaps"], gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("receipt", "trace", "recording"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--frames", type=int, required=True)
    parser.add_argument("--fight", type=int, required=True)
    args = parser.parse_args()
    try:
        print(json.dumps(review(json.loads(args.receipt.read_text()), args.trace, args.recording,
                                args.revision, args.frames, args.fight)))
    except (OSError, ValueError, KeyError, IndexError, TypeError, OverflowError, RuntimeError,
            verify.Failed) as exc:
        parser.exit(1, str(exc) + "\n")
