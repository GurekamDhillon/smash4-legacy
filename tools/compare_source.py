"""Check matching driver traces from a standard build and its native slot variant."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from pathlib import Path
import re

FIELDS = ("frame", "pictures", "memory", "threads", "drawn", "heard")
META = ("revision", "build", "platform", "start_memory", "script", "start_time",
        "from", "frames", "system_functions_missing")
DIAGNOSTIC = "diagnostic incomplete base title"


def trace(path):
    with path.open(encoding="ascii") as source:
        first = source.readline().strip()
        diagnostic = first == DIAGNOSTIC
        if (source.readline().strip() if diagnostic else first) != "s4 frame log 1":
            raise ValueError("expected a driver log")
        metadata = {}
        for key in META:
            line = source.readline().strip().split(" ", 1)
            if len(line) != 2 or line[0] != key or not line[1]:
                raise ValueError(f"missing {key}")
            metadata[key] = line[1]
        if metadata["system_functions_missing"] != "0":
            raise ValueError("missing system functions")
        if source.readline().strip().split() != list(FIELDS):
            raise ValueError("unexpected frame layout")
        start, stop = int(metadata["from"]), int(metadata["frames"])
        if start != 0 or stop <= 0:
            raise ValueError("comparison requires an unbroken run from frame zero")
        yield diagnostic, metadata
        for number in range(stop):
            row = source.readline().split()
            if len(row) != len(FIELDS) or row[0] != str(number) or not row[1].isdigit():
                raise ValueError(f"missing or invalid frame {number}")
            if any(not re.fullmatch("[0-9a-fA-F]{16}", v) for v in row[2:]):
                raise ValueError(f"invalid digest on frame {number}")
            yield row
        if source.readline().strip() != "complete" or source.read().strip():
            raise ValueError("incomplete run or unexpected trailing output")


def compare(original, hybrid):
    a, b = trace(original), trace(hybrid)
    try:
        diagnostic, left = next(a)
        partial, right = next(b)
        if diagnostic != partial:
            raise ValueError("different title completeness")
        if "source-slots" in left["build"].split() or right["build"].split().count("source-slots") != 1:
            raise ValueError("provide a standard trace followed by a source-slots trace")
        right["build"] = " ".join(t for t in right["build"].split() if t != "source-slots")
        for key in META:
            if left[key] != right[key]:
                raise ValueError(f"incompatible {key}")
        if left["revision"] == "unknown":
            raise ValueError("missing build revision")
        for index, (control, port) in enumerate(zip(a, b, strict=True)):
            if control != port:
                different = [name for name, x, y in zip(FIELDS, control, port) if x != y]
                raise ValueError(f"first divergence at frame {index} in {', '.join(different)}")
        return int(left["frames"]), diagnostic
    finally:
        a.close()
        b.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("standard", type=Path)
    parser.add_argument("hybrid", type=Path)
    args = parser.parse_args()
    try:
        count, partial = compare(args.standard, args.hybrid)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(f"{count} frames match from frame zero. " +
          ("Incomplete base title, diagnostic only." if partial else "Driver trace comparison only."))
