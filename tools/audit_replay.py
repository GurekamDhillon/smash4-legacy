"""Compare two private card_check runs, keeping state and pixel results separate.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

from run_evidence import Log, compare_logs, compare_pictures, read_picture, is_blank


def input_id(data):
    """Recompute the driver::Script ID from the local replay, including controller kinds."""
    kinds = "none gamepad pro gamecube".split()
    buttons = "a b x y l r zl zr plus minus home up down left right sl sr".split()
    rows = [line.partition("#")[0].split() for line in data.decode("utf8").splitlines()]
    rows = [row for row in rows if row]
    if not rows or rows[0] != ["s4", "input", "script", "1"] or len(rows) == 1:
        raise ValueError("need a nonempty input script")
    value = 0xCBF29CE484222325
    previous = 0
    for row in rows[1:]:
        if len(row) != 10:
            raise ValueError("invalid input row")
        tick, player = map(int, row[:2])
        analog = list(map(int, row[4:]))
        if not previous <= tick < 1 << 63 or player not in (1, 2):
            raise ValueError("invalid frame or controller slot")
        previous = tick
        if any(not (-100 if i < 4 else 0) <= v <= 100 for i, v in enumerate(analog)):
            raise ValueError("invalid stick or trigger value")
        mask = 0
        if row[3] != "none":
            for name in row[3].split("+"):
                mask |= 1 << buttons.index(name)
        for n in (tick, player, kinds.index(row[2]), mask, *analog):
            for shift in range(0, 64, 8):
                value = ((value ^ ((n >> shift) & 255)) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return f"{value:016X}"


def audit(left, right, frames, window=None, strict=False):
    a, b = left / "frames.txt", right / "frames.txt"
    if a.samefile(b):
        raise ValueError("two distinct logs required")
    records = [root / name for root in (left, right) for name in ("executable.sha256", "exit-code.txt")]
    if any(path.exists() for path in records):
        if not all(path.is_file() for path in records):
            raise ValueError("incomplete executable or process records")
        x, status, y, other = [path.read_text(encoding="ascii").strip() for path in records]
        if not re.fullmatch("[a-f0-9]{64}", x) or x != y:
            raise ValueError("different or malformed executable fingerprints")
        if status != "0" or other != "0":
            raise ValueError("both processes must exit successfully")
    else:
        if strict:
            raise ValueError("strict audit requires executable and exit records")
        print("Legacy logs: executable identity and exit codes unverified.")
    first, second = Log(a), Log(b)
    equal, messages, mismatch = compare_logs(first, second)
    if not equal:
        raise ValueError(" ".join(messages) + f" (first differing frame: {mismatch})")
    if first.header != second.header or not re.fullmatch("[0-9a-f]{40}", first.header.get("revision", "")):
        raise ValueError("need the same recorded revision, build and initial conditions")
    count = len(first.rows)
    start, stop = window if window is not None else (0, int(first.header["frames"]) - 1)
    if not count or start < 0 or stop - start + 1 != count or list(first.rows) != list(range(start, stop + 1)):
        raise ValueError("need every frame from boot or the exact requested window")
    if window is not None:
        print(f"Window only: {start}-{stop}. No full replay verdict.")
    script = (left / "extended.txt").read_bytes()
    if not script or script != (right / "extended.txt").read_bytes():
        raise ValueError("input files differ or are empty")
    if strict:
        if first.header["system_functions_missing"] != "0":
            raise ValueError("missing system functions")
        if input_id(script) != first.header["script"]:
            raise ValueError("input script does not match the recorded ID")
    print(f"State logs match across {count} frames. Verify launch provenance and saves separately.")
    expected = {f"{f}-{screen}.bmp" for f in frames for screen in ("tv", "gamepad")}
    if not expected or not set(frames) <= first.rows.keys():
        raise ValueError("missing or out-of-range sample list")
    for root in (left, right):
        if {f.name for f in (root / "pictures").glob("*.bmp")} != expected:
            raise ValueError("missing or unexpected captures")
    changed = 0
    captures = set()
    for name in sorted(expected, key=lambda n: (int(n.split("-")[0]), n)):
        paths = [root / "pictures" / name for root in (left, right)]
        if strict:
            for path in paths:
                stat = path.stat()
                identity = (stat.st_dev, stat.st_ino)
                if identity in captures:
                    raise ValueError(f"reused capture file: {name}")
                captures.add(identity)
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
    parser.add_argument("--window", nargs=2, type=int, metavar=("FIRST", "LAST"),
                        help="diagnostic only, require exactly this inclusive interval")
    parser.add_argument("--strict", action="store_true",
                        help="require matching executable fingerprints, successful exits, script ID and no missing functions")
    args = parser.parse_args()
    try:
        raise SystemExit(audit(args.left, args.right, args.samples, args.window, args.strict))
    except (ValueError, OSError, KeyError) as error:
        parser.exit(1, str(error) + "\n")
