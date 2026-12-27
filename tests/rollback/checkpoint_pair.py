"""Start two peers after an identical local route, compare to a third linear engine.

The only shared script ends before the first network tick. Delay is simulated
in whole ticks on UDP loopback. This diagnostic cannot accept a release gate.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from peers import EXT, match
from verify import Failed, read_trace


def split(folder, route, origin, frames):
    header = "s4 input script 1"
    lines = route.read_text(encoding="ascii").splitlines()
    if not lines or lines[0] != header:
        raise Failed("bad route header")
    prefix, own, kinds = [header], [[header], [header]], {}
    for line in lines[1:]:
        words = line.split("#", 1)[0].split()
        if not words:
            continue
        if len(words) != 10 or words[1] not in ("1", "2"):
            raise Failed("expected a two-player route")
        if int(words[0]) < origin:
            prefix.append(" ".join(words))
            kinds[int(words[1])] = words[2]
    if len(kinds) != 2 or "none" in kinds.values():
        raise Failed("both pads must be connected before networking starts")
    both = prefix.copy()
    # Replace all future route rows. Exercise different input edges on each
    # pad and compare independent corrected outputs, without ever pressing Start.
    for tick in range(frames):
        for slot in range(2):
            if tick % (3 + slot):
                continue
            index = tick // (3 + slot)
            button = ("none", "a", "none", "b")[index % 4]
            x = (85, 0, -85, 0)[index % 4] * (1 if slot == 0 else -1)
            pad = f"{slot + 1} {kinds[slot + 1]} {button} {x} 0 0 0 0 0"
            own[slot].append(f"{tick} {pad}")
            both.append(f"{origin + tick} {pad}")
    paths = [folder / name for name in ("left.txt", "right.txt", "prefix.txt", "linear.txt")]
    for path, rows in zip(paths, [*own, prefix, both]):
        path.write_text("\n".join(rows) + "\n", encoding="ascii")
    return paths[:2], paths[2], paths[3]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for key in ("bins", "image", "script", "report"):
        ap.add_argument("--" + key, required=True, type=Path)
    ap.add_argument("--origin", required=True, type=int)
    ap.add_argument("--frames", type=int, default=36)
    ap.add_argument("--game", type=Path)
    ap.add_argument("--partial-archives", type=Path)
    ap.add_argument("--ms", type=int, nargs="+", default=[80])
    ap.add_argument("--no-early", action="store_true")
    ap.add_argument("--coalesce-late-stick", action="store_true",
                    help="experimental replay policy, never changes authoritative corrections")
    ap.add_argument("--compare", action="store_true", help="also repeat 80 ms without samples and with faults")
    args = ap.parse_args()
    if args.partial_archives and not args.game:
        ap.error("archive diagnostics require --game")
    if not 1 <= args.origin <= 1000000 or not 24 <= args.frames <= 10000:
        ap.error("use origin 1..1000000 and 24..10000 frames")
    if any(ms not in (0, 40, 80, 120) for ms in args.ms):
        ap.error("use 0/40/80/120 ms one-way")
    if args.compare and (args.no_early or 80 not in args.ms):
        ap.error("--compare requires 80 ms and samples")
    if args.coalesce_late_stick and (args.no_early or args.compare):
        ap.error("test the experimental arm separately with early samples on")
    if args.report.exists():
        ap.error("use a new report path")
    partial = bool(args.partial_archives)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        paths, prefix, both = split(folder, args.script, args.origin, args.frames)
        log = folder / "reference.txt"
        end = args.origin + args.frames
        cmd = [args.bins / ("headless" + EXT), "--image", args.image, "--script", both,
               "--frames", str(end), "--from", str(args.origin), "--log", log]
        checkpoint = ["--from-checkpoint", prefix, str(args.origin)]
        if args.game:
            checkpoint.append(args.game)
            cmd.extend(["--game", args.game])
        if partial:
            checkpoint.append(args.partial_archives)
            cmd.extend(["--probe-update-only", "--probe-base-files", args.partial_archives])
        if args.coalesce_late_stick:
            checkpoint.append("--coalesce-late-stick")
        subprocess.run(cmd, check=True, timeout=900)
        meta, expected = read_trace(log, args.origin, end, 0, partial=partial)
        print(f"Reference ready at {args.origin}, {len(expected)} consecutive swaps", flush=True)
        runs = []
        cases = [(ms, not args.no_early, False) for ms in args.ms]
        if args.compare:
            cases.extend([(80, False, False), (80, True, True)])
        for ms, early, faults in cases:
            run = match(paths, expected, ms, early, faults, bins=args.bins, image=args.image,
                        checkpoint=checkpoint)
            runs.append(run)
            print(f"PASS {ms} ms one way, early={early}, faults={faults}, "
                  f"2 x {args.frames} confirmed, zero differing rows", flush=True)
        scope = "partial-title" if partial else ("external" if args.game else "synthetic")
        report = {"scope": scope + " checkpoint diagnostic, UDP loopback, simulated delay",
                  "late_stick": "coalesce" if args.coalesce_late_stick else "immediate",
                  "task10_accepted": False, "reference": meta, "runs": runs}
        with args.report.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, indent=2)
            stream.write("\n")


if __name__ == "__main__":
    try:
        main()
    except (OSError, Failed, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Checkpoint verification incomplete: {exc}")
