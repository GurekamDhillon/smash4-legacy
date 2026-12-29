# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare two full boot traces and their independently replayed fight window.

Run headless twice with --from 0 and no restores. Use the same end frame,
script and clock as verify.py. Supply its straight-0.txt as the third trace.
Boot frames can lack display swaps. Gameplay still requires one each tick.
"""
import argparse
import json
from pathlib import Path
import re

import verify


def compare(first, second, reference, revision, fight, end, ticks=0):
    if not re.fullmatch("[0-9a-f]{40}", revision) or not 0 < fight <= end - verify.DEPTH:
        raise verify.Failed("expected revision and fight interval")
    if first.samefile(second) or first.samefile(reference) or second.samefile(reference):
        raise verify.Failed("expected three separate traces")
    runs = [verify.read_trace(p, 0, end, ticks, boot_until=fight-1) for p in (first, second)]
    verify.compare(*runs)
    header, rows = runs[0]
    if header["revision"] != revision or header["system_functions_missing"] != "0":
        raise verify.Failed("wrong revision or unresolved services")
    expected = verify.read_trace(reference, fight, end, ticks)
    verify.compare(({**header, "from": str(fight)}, rows[fight:]), expected)
    return dict(revision=revision, runs=2, frames=end, fight_frames=end-fight,
                pictures=int(rows[-1][1]), differences=0, gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for k in ("first", "second", "reference"):
        parser.add_argument(k, type=Path)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--fight", required=True, type=int)
    parser.add_argument("--end", required=True, type=int)
    parser.add_argument("--ticks", type=int, default=0)
    try:
        print(json.dumps(compare(**vars(parser.parse_args()))))
    except (OSError, ValueError, verify.Failed) as e:
        parser.exit(1, str(e) + "\n")
