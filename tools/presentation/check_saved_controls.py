"""Check the two toggle rows in private native TV captures of Controls.

Use one --player per tag. Pass saved, reloaded, edited, discarded and
cold-restart BMPs in that order. Capture each settled state with focus
outside both rows. Confirm names, selected controllers and labels manually.
This is a visual regression check, independent of the save-file test.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from run_evidence import read_picture


def panel(path):
    width, height, data = read_picture(path)
    if (width, height) != (1920, 1080):
        raise ValueError("expected a native 1920x1080 TV capture")
    # Exclude the animated focus outline and background. Include the label
    # and value on each row. Ignore scanout alpha.
    def row(top):
        part = b"".join(data[(y*width+1460)*4:(y*width+1870)*4] for y in range(top, top+60))
        return tuple(part[c::4] for c in range(3))
    return row(184), row(306)


def check(players):
    saved = []
    for seat, states in enumerate(players, 1):
        original, loaded, edit, discarded, restarted = states
        for label, view in (("reload", loaded), ("discard", discarded), ("restart", restarted)):
            if view != original:
                raise ValueError(f"player {seat} differs at {label}")
        edits = []
        for i, (before, after) in enumerate(zip(original, edit, strict=True)):
            if before == after:
                continue
            # A moved outline or blinking icon alone is insufficient.
            changed = sum(abs(x-y) >= 64 for x, y in zip(before[0], after[0], strict=True))
            if changed < len(before[0]) // 4:
                raise ValueError(f"player {seat} has an ambiguous edit")
            edits.append(i)
        if len(edits) != 1:
            raise ValueError(f"expected one changed row for player {seat}")
        saved.append(original)
    if len(saved) != 2 or saved[0] == saved[1]:
        raise ValueError("need two distinguishable saved profiles")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--player", nargs=5, action="append", type=Path, required=True)
    args = parser.parse_args()
    try:
        files = [p.stat() for group in args.player for p in group]
        if len({(s.st_dev, s.st_ino) for s in files}) != 10:
            raise ValueError("expected ten distinct capture files")
        check([[panel(p) for p in group] for group in args.player])
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print("PASS two distinct panels, one edit each, reload, discard and restart")


if __name__ == "__main__":
    main()
