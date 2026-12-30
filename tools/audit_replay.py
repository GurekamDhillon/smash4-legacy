"""Compare two private card_check runs, keeping state and pixel results separate.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

from run_evidence import Log, compare_logs, compare_pictures, read_picture, is_blank


def audit(left, right, frames):
    a, b = left / "frames.txt", right / "frames.txt"
    if a.samefile(b):
        raise ValueError("two distinct logs required")
    first, second = Log(a), Log(b)
    equal, messages, mismatch = compare_logs(first, second)
    if not equal:
        raise ValueError(" ".join(messages) + f" (first differing frame: {mismatch})")
    if first.header != second.header or not re.fullmatch("[0-9a-f]{40}", first.header.get("revision", "")):
        raise ValueError("need the same recorded revision, build and initial conditions")
    count = len(first.rows)
    if not count or list(first.rows) != list(range(count)) or int(first.header["frames"]) != count:
        raise ValueError("need every frame starting at boot")
    script = (left / "extended.txt").read_bytes()
    if not script or script != (right / "extended.txt").read_bytes():
        raise ValueError("input files differ or are empty")
    print(f"State logs match across {count} frames. Verify launch provenance and saves separately.")
    expected = {f"{f}-{screen}.bmp" for f in frames for screen in ("tv", "gamepad")}
    if not expected or not set(frames) <= first.rows.keys():
        raise ValueError("missing or out-of-range sample list")
    for root in (left, right):
        if {f.name for f in (root / "pictures").glob("*.bmp")} != expected:
            raise ValueError("missing or unexpected captures")
    changed = 0
    for name in sorted(expected, key=lambda n: (int(n.split("-")[0]), n)):
        paths = [root / "pictures" / name for root in (left, right)]
        if any(is_blank(read_picture(path)[2]) for path in paths):
            raise ValueError(f"blank gameplay capture: {name}")
        share, worst, box = compare_pictures(*paths, visible=0)
        if worst:
            changed += 1
            print(f"{name}: RGB changed {share:.7%}, max {worst}, bounds {box}")
    print(f"{changed} of {len(expected)} RGB captures differ")
    return 2 if changed else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("left", type=Path)
    parser.add_argument("right", type=Path)
    parser.add_argument("--samples", required=True, type=int, nargs="+")
    args = parser.parse_args()
    try:
        raise SystemExit(audit(args.left, args.right, args.samples))
    except (ValueError, OSError, KeyError) as error:
        parser.exit(1, str(error) + "\n")
