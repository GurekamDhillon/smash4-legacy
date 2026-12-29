"""Inspect one snapshot of native rollback progress without printing game logs.

python -B tests/rollback/replay_progress.py LOG --first 3132 --count 10000
For a completed run, add --summary RAW_STDOUT. Neither mode approves a match.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import math
from pathlib import Path
import re
import sys

import verify

GROUP = 250
ROW = re.compile(r"PROGRESS confirmed=(\d+) total=(\d+) first=(\d+) last=(\d+) "
                 r"slowest=(\d+) max_ms=(\d+\.\d{5}) at_or_over_12=(\d+)")
FAIL = re.compile(r"FAIL frame=(\d+) phase=([\w-]+) field=([\w-]+)", re.ASCII)


def inspect(stream, first, count, summary=None):
    if not 1 <= count <= 100000 or not 0 <= first <= 100000000-count-verify.DEPTH+1:
        raise verify.Failed("invalid requested interval")
    groups = []
    confirmed = late = 0
    failure = None
    for line in stream:
        if not line.endswith("\n"):
            if summary is not None:
                raise verify.Failed("unterminated final progress record")
            # The native writer may still be appending this record.
            break
        line = line.rstrip("\r\n")
        if line.startswith("FAIL"):
            match = FAIL.fullmatch(line)
            if failure or not match:
                raise verify.Failed("malformed or repeated failure")
            failure = dict(frame=int(match[1]), phase=match[2], field=match[3])
            continue
        if not line.startswith("PROGRESS"):
            continue
        match = ROW.fullmatch(line)
        if not match or failure or confirmed == count:
            raise verify.Failed("unexpected progress record")
        end, total, start, last, worst = map(int, match.groups()[:5])
        peak, misses = float(match[6]), int(match[7])
        if (total != count or end != min(confirmed+GROUP, count)
                or start != first+confirmed or last != first+end-1 or not start <= worst <= last):
            raise verify.Failed("wrong progress interval")
        # The native time is rounded after comparing the unrounded observations.
        if (not math.isfinite(peak) or peak <= 0 or not 0 <= misses <= end-confirmed
                or (peak != 12 and (peak > 12) != bool(misses))):
            raise verify.Failed("inconsistent progress timing")
        groups.append(dict(first=start, last=last, slowest=worst, max_ms=peak, misses=misses))
        confirmed = end
        late += misses
    worst = max(groups, key=lambda row: row["max_ms"], default=None)
    state = "failure" if failure else "provisional"
    if summary is not None:
        if failure or confirmed != count:
            raise verify.Failed("failed or incomplete interval")
        final = verify.parse_trial(summary, count)["load_plus_seven_ms"]
        if late != final["at_or_over_12"] or worst["max_ms"] != final["max"]:
            raise verify.Failed("progress disagrees with final timing")
        state = "summary_matched"
    return dict(state=state, total=count, confirmed=confirmed, at_or_over_12=late,
                worst=worst, groups=len(groups), failure=failure, approved=False)


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("log", type=Path)
    args.add_argument("--first", required=True, type=int)
    args.add_argument("--count", required=True, type=int)
    args.add_argument("--summary", type=Path)
    opts = args.parse_args()
    try:
        if opts.summary and opts.summary.stat().st_size > 4096:
            raise verify.Failed("unexpected summary size")
        summary = opts.summary.read_text(encoding="ascii") if opts.summary else None
        with opts.log.open("r", encoding="utf8", errors="replace") as stream:
            result = inspect(stream, opts.first, opts.count, summary)
    except (OSError, ValueError, verify.Failed):
        print("Progress unavailable. Check private logs, range and summary.", file=sys.stderr)
        return 2
    print(json.dumps(result, sort_keys=True))
    return int(result["failure"] is not None)


if __name__ == "__main__":
    sys.exit(main())
