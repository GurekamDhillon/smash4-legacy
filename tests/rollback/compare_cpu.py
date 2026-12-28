"""Compare two standard and two legacy CPU traces without weakening same-build checks.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
from pathlib import Path
import re

import verify


def compare(paths, revision, start, end, ticks):
    if not re.fullmatch(r"[0-9a-f]{40}", revision) or not (0 <= start < end and ticks >= 0):
        raise verify.Failed("expected a full source revision and nonempty frame range")
    if len(paths) != 4 or any(p.samefile(q) for i, p in enumerate(paths) for q in paths[:i]):
        raise verify.Failed("supply two independent logs per target")
    v3, repeat, baseline, again = (verify.read_trace(p, start, end, ticks) for p in paths)
    verify.compare(v3, repeat)
    verify.compare(baseline, again)
    if v3[0]["revision"] != revision or v3[0]["system_functions_missing"] != "0":
        raise verify.Failed("unexpected revision or unresolved system functions")
    # The CMake build string may differ only at the target selection.
    # Keep compiler version, source slots, return checks and all hashes.
    flags = v3[0]["build"]
    standard = r"clang [0-9.]+ config=Release -O3 -ffp-contract=off -fno-strict-aliasing -march=x86-64-v3"
    if not re.fullmatch(standard + r"( source-slots)?( -DS4_CHECK_RETURNS)?", flags):
        raise verify.Failed("expected the standard optimized x86-64-v3 target")
    if baseline[0]["build"] != flags.replace("-march=x86-64-v3", "-march=x86-64 legacy-cpu"):
        raise verify.Failed("incompatible baseline build flags")
    verify.compare(v3, ({**baseline[0], "build": flags}, baseline[1]))
    return {"revision": revision, "frames_per_trace": end - start, "traces": 4,
            "standard": flags, "baseline": baseline[0]["build"], "differences": 0,
            "hardware_accepted": False, "match_accepted": False}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("paths", nargs=4, type=Path, help="v3 A, v3 B, legacy A, legacy B")
    p.add_argument("--revision", required=True)
    p.add_argument("--start", required=True, type=int)
    p.add_argument("--end", required=True, type=int, help="exclusive frame index")
    p.add_argument("--ticks", type=int, default=0)
    args = p.parse_args()
    try:
        print(json.dumps(compare(args.paths, args.revision, args.start, args.end, args.ticks), indent=2))
    except (OSError, ValueError, verify.Failed) as e:
        p.error(str(e))


if __name__ == "__main__":
    main()
