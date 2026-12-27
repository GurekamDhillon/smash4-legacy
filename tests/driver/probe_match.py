"""Private partial-title diagnostics only. Never emit a gameplay verdict.
SPDX-License-Identifier: GPL-3.0-or-later

Run the same timed inputs without and with sparse offscreen pictures. Supply
--baseline and --console to reuse the first run on a matching Release build.
Use tools/card_check.py for the full-game validation path.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from probe_controls import Failed, PRIVATE, ROOT, plain, trace, graphics
sys.path.insert(0, str(ROOT / "tools"))
import card_check

START = 2940
END = 12101
SAMPLES = (2940, 3160, 3435, 3520, 3649, 3700, 3900, 5500, 8500,
           10300, 10440, 10650, 10850, 11100, 11400, 11800, 12100)


def read_run(frames, console, end=END, start=START):
    meta, rows = trace(frames, end, 0, start)
    counts = graphics(console, end)
    if counts["swaps"] != int(rows[-1][1]) or counts["swaps"] <= int(rows[0][1]):
        raise Failed("missing swap progress or mismatched final counter")
    return meta, rows, counts


def compare(base, actual):
    meta, rows, counts = base
    other, samples, totals = actual
    for key in meta.keys() | other.keys():
        if key != "revision" and meta.get(key) != other.get(key):
            raise Failed("different run identity for " + key)
    if len(rows) != len(samples):
        raise Failed("different row count")
    for expected, observed in zip(rows, samples):
        if expected != observed:
            raise Failed("first state difference at frame " + expected[0])
    if counts != totals:
        raise Failed("different final GX2 counters")
    return dict(baseline=meta["revision"], revision=other["revision"],
                compared=len(rows), swaps=counts["swaps"], draws=counts["draws"],
                imports_missing=int(other["system_functions_missing"]), gameplay_accepted=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("build", "game", "base-files"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--console", type=Path)
    parser.add_argument("--renderer", choices=("card", "cpu"), default="card")
    args = parser.parse_args()
    if bool(args.baseline) != bool(args.console):
        parser.error("the baseline trace and console must be supplied together")
    private = plain(PRIVATE, True)
    if subprocess.run(["git", "-C", ROOT, "check-ignore", "-q", "private/match-probe-test/pictures/0-tv.bmp"],
                      capture_output=True).returncode:
        raise Failed("private output not ignored")
    folder = plain(args.build, True)
    config = card_check.configuration(folder)
    image = plain(Path(config["S4_GENERATED"]) / "image.bin")
    if private not in image.parents:
        raise Failed("use the private generated image for this checkout")
    suffix = ".exe" if os.name == "nt" else ""
    exe = plain(folder / ("headless-card" + suffix))
    game, extra = plain(args.game, True), plain(args.base_files, True)
    for source in (game, extra):
        if source == private or source in private.parents:
            raise Failed("keep private output separate from the supplied files")
    for name in ("dt00", "dt01", "ls", "resource"):
        plain(extra / name)
    out = Path(tempfile.mkdtemp(prefix="match-probe-", dir=private))
    print("Diagnostic only. Incomplete base title. Output in", out.name, flush=True)
    script = out / "extended.txt"
    script.write_text(card_check.timed_inputs(), encoding="utf8", newline="\n")

    def run(label, draw):
        frames, console = out / (label + ".txt"), out / (label + "-console.txt")
        cmd = [exe, "--image", image, "--script", script, "--log", frames, "--game", game,
               "--from", str(START), "--frames", str(END), "--probe-update-only", "--probe-base-files", extra]
        if draw:
            cmd.extend(["--probe-pictures", "--draw", args.renderer, "--pictures",
                        ",".join(map(str, SAMPLES)), "--sample-only"])
        with console.open("xb") as stream:
            status = subprocess.run(cmd, cwd=out, stdout=stream, stderr=subprocess.STDOUT,
                                    stdin=subprocess.DEVNULL, creationflags=card_check.QUIET, timeout=2400)
        if status.returncode:
            raise Failed(f"{label} failed with exit {status.returncode}, see private console")
        data = read_run(frames, console)
        if data[0]["revision"] != config["S4_REVISION"]:
            raise Failed("rebuild headless-card to match the configured revision")
        return data

    if args.baseline:
        for source in (args.baseline, args.console):
            if private not in plain(source).parents:
                raise Failed("keep both reference files private")
        base = read_run(args.baseline, args.console)
    else:
        base = run("reference", False)
    report = compare(base, run("pictures-run", True))
    bad = card_check.look_at_samples(out, SAMPLES, ("tv", "gamepad"), [])
    report.update(renderer=args.renderer, sampled_frames=len(SAMPLES), picture_issues=len(bad))
    (out / "diagnostic.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print(json.dumps(report))
    if bad:
        raise Failed(f"review {len(bad)} missing or blank images starting at frame {bad[0][0]}")
    print("Inspect samples privately. Output changes alone do not identify fighters, results or rematch.")


if __name__ == "__main__":
    try:
        main()
    except (Failed, OSError, subprocess.TimeoutExpired) as error:
        sys.exit(str(error))
