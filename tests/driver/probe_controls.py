"""Check virtual controller response on a partial local title. No gameplay acceptance.

    python tests/driver/probe_controls.py --game <update-folder> --probe-base-files <archive-folder>
    python tests/driver/probe_controls.py --review private/controls-<run>

Requires a local headless build in private/full. See probe_controls.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
PRIVATE = ROOT / "private"
HEADERS = ("revision", "build", "platform", "start_memory", "script", "start_time",
           "from", "frames", "system_functions_missing")
FIELDS = ("frame", "pictures", "memory", "threads", "drawn", "heard")
ROW = re.compile(r"(?:0|[1-9]\d*) (?:0|[1-9]\d*)(?: [0-9A-F]{16}){4}")
STATS = ("commands", "lists", "skipped", "draws", "indexed", "shaders", "textures",
         "color_clears", "copies", "swaps", "TV", "DRC", "marks", "sources_checked", "nonzero", "varied")


class Failed(Exception):
    pass


def plain(path, folder=False):
    if str(path).startswith(("//", "\\\\")) or ".." in path.parts:
        raise Failed("use direct local paths without parent segments")
    p = path.absolute()
    for part in (p, *p.parents):
        if part.is_symlink() or (hasattr(part, "is_junction") and part.is_junction()):
            raise Failed("linked paths are not allowed")
    if p.resolve() != p or not (p.is_dir() if folder else p.is_file() and p.stat().st_size):
        raise Failed("expected an existing directory or a nonempty ordinary file")
    return p


def paths(args):
    """Only run the local build and keep new logs in a fresh ignored directory."""
    private = plain(PRIVATE, True)
    build = plain(args.build, True)
    if private not in build.parents:
        raise Failed("the build must be inside this checkout's private folder")
    exe = plain(build / "build/game" / ("headless.exe" if os.name == "nt" else "headless"))
    image = plain(build / "generated/image.bin")
    game = plain(args.game, True)
    extra = []
    if args.probe_base_files:
        base = plain(args.probe_base_files, True)
        for name in ("dt00", "dt01", "ls", "resource"):
            plain(base / name)
        extra = ["--probe-base-files", base]
    for source in [game, *extra[1:]]:
        if source == private or source in private.parents:
            raise Failed("the private output tree must be separate from the source directory")
    if subprocess.run(["git", "-C", ROOT, "check-ignore", "-q", "private/controls-test/trace.txt"],
                      capture_output=True).returncode:
        raise Failed("private diagnostic output is not ignored")
    return exe, image, game, extra, Path(tempfile.mkdtemp(prefix="controls-", dir=private))


def script(kind, tap, frames):
    lines = ["s4 input script 1", f"0 1 {kind} none 0 0 0 0 0 0", "0 2 gamecube none 0 0 0 0 0 0"]
    if tap is not None:
        for i, frame in enumerate(range(tap, frames - 8, 58)):
            button = "plus" if i % 3 == 0 else "a"
            lines.extend([f"{frame} 1 {kind} {button} 0 0 0 0 0 0",
                          f"{frame + 8} 1 {kind} none 0 0 0 0 0 0"])
    return "\n".join(lines) + "\n"


def trace(path, frames, restores, start=0):
    lines = path.read_text("ascii").splitlines()
    if lines[:2] != ["diagnostic incomplete base title", "s4 frame log 1"]:
        raise Failed("missing incomplete-title diagnostic marker")
    if len(lines) < 13 or lines[11] != " ".join(FIELDS):
        raise Failed("incomplete trace header")
    meta = {}
    for key, line in zip(HEADERS, lines[2:11]):
        label, _, value = line.partition(" ")
        if label != key or not value:
            raise Failed(f"missing {key}")
        meta[key] = value
    if not re.fullmatch(r"[0-9a-f]{40}(?:-changed)?", meta["revision"]):
        raise Failed("build lacks a full source revision")
    if any(not re.fullmatch("[0-9A-F]{16}", meta[name]) for name in ("script", "start_memory")):
        raise Failed("invalid script or start-memory identifier")
    if not 0 <= start < frames or (meta["frames"], meta["from"], meta["start_time"]) != (str(frames), str(start), "0"):
        raise Failed("unexpected frame range or time")
    if not re.fullmatch("[0-9]{1,8}", meta["system_functions_missing"]):
        raise Failed("invalid import count")
    footer = ([f"restores {restores} different 0"] if restores else []) + ["complete"]
    end = 12 + frames - start
    if lines[end:] != footer:
        raise Failed("incomplete trace or rewind mismatch")
    rows = []
    for n, line in enumerate(lines[12:end], start):
        if not ROW.fullmatch(line) or not line.startswith(f"{n} "):
            raise Failed(f"invalid trace at frame {n}")
        row = line.split()
        if rows and int(row[1]) < int(rows[-1][1]):
            raise Failed("swap counter moved backward")
        rows.append(row)
    return meta, rows


def graphics(log, frames):
    prefix = f"GX2 after {frames} frames: "
    with log.open(encoding="utf-8", errors="replace") as stream:
        summary = [s[len(prefix):].split() for s in stream if s.startswith(prefix)]
    if len(summary) != 1 or tuple(summary[0][::2]) != STATS or len(summary[0]) != 2 * len(STATS):
        raise Failed("missing final GX2 counters")
    if any(not re.fullmatch("[0-9]{1,20}", v) for v in summary[0][1::2]):
        raise Failed("invalid GX2 count")
    totals = dict(zip(STATS, map(int, summary[0][1::2])))
    if not totals["varied"] <= totals["nonzero"] <= totals["sources_checked"] <= totals["TV"] + totals["DRC"]:
        raise Failed("inconsistent source counters")
    return totals


def compare(idle, repeat, rewind, tapped, tap):
    for name, other in (("second idle run", repeat), ("rewind", rewind)):
        if other != idle:
            raise Failed(f"{name} differs from the first idle run")
    return compare_inputs(idle, tapped, tap, quick=False)


def compare_inputs(idle, tapped, tap, quick):
    meta, rows, totals = idle
    alternate, changed, second = tapped
    if any(meta[k] != alternate[k] for k in HEADERS if k != "script") or len(rows) != len(changed):
        raise Failed("input runs differ in their build, timeline or initial state")
    start = int(meta["from"])
    if start != (tap - 1 if quick else 0) or not 0 < tap - start < len(rows):
        raise Failed("missing baseline before first button press")
    if meta["script"] == alternate["script"] or rows[:tap - start] != changed[:tap - start]:
        raise Failed("scripts are identical or diverged before the first button press")
    result = {}
    for index, field in enumerate(FIELDS[1:], 1):
        affected = [i for i, (a, b) in enumerate(zip(rows, changed), start) if a[index] != b[index]]
        result[field] = {"frames": len(affected), "first": affected[0] if affected else None}
    return {"revision": meta["revision"], "frames_per_run": int(meta["frames"]), "first_tap": tap,
            "mode": "quick" if quick else "full", "first_hashed_frame": start, "rows_per_run": len(rows),
            "system_functions_missing": int(meta["system_functions_missing"]),
            "idle_pair_equal": None if quick else True, "rewind_equal": None if quick else True, "changed": result,
            "command_or_audio_change": bool(result["drawn"]["frames"] or result["heard"]["frames"]),
            "idle_gx2": totals, "tapped_gx2": second}


def labels(quick):
    return ("idle-1", "tapped") if quick else ("idle-1", "idle-2", "rewind", "tapped")


def report_for(trials, pad, tap, restores, quick):
    summary = compare_inputs(*trials, tap, quick=True) if quick else compare(*trials, tap)
    return {"scope": "incomplete-title diagnostic", "gameplay_accepted": False, "replay_accepted": False,
            "pad": pad, "seven_frame_restores": restores, **summary}


def run(args):
    exe, image, game, extra, folder = paths(args)
    print("Local evidence in private/" + folder.name, file=sys.stderr, flush=True)
    options = ({"creationflags": subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS}
               if os.name == "nt" else {"preexec_fn": lambda: os.nice(10)})
    for name, tap in (("idle", None), ("tap", args.tap)):
        (folder / (name + ".txt")).write_text(script(args.pad, tap, args.frames), "ascii")
    trials = []
    quick = args.quick
    start = args.tap - 1 if quick else 0
    restores = 0 if quick else args.frames // args.every
    durations = {}
    for label in labels(quick):
        print("Checking " + label, file=sys.stderr, flush=True)
        record, log = folder / (label + ".trace"), folder / (label + ".log")
        argv = [exe, "--image", os.path.relpath(image, folder), "--game", game, "--probe-update-only",
                *extra, "--script", "tap.txt" if label == "tapped" else "idle.txt",
                "--frames", str(args.frames), "--log", record.name]
        if start:
            # The guest still boots from frame zero. Only expensive memory
            # hashes before the immediate control sample are skipped.
            argv.extend(["--from", str(start)])
        if label == "rewind":
            argv.extend(["--check-restore", str(args.every)])
        t0 = time.monotonic()
        with log.open("xb") as out:
            done = subprocess.run(argv, cwd=folder, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                                  env={**os.environ, "S4_TRACE_MISSING": "1"}, timeout=args.timeout, **options)
        if done.returncode:
            raise Failed(f"{label} exited with code {done.returncode}")
        durations[label] = round(time.monotonic() - t0, 3)
        trials.append((*trace(record, args.frames, restores if label == "rewind" else 0, start),
                       graphics(log, args.frames)))
    report = report_for(trials, args.pad, args.tap, restores, quick)
    report["process_seconds"] = durations
    summary = json.dumps(report, indent=2)
    (folder / "result.json").write_text(summary + "\n", "ascii")
    print(summary)
    return 0 if report["command_or_audio_change"] else 3


def review(folder):
    """Recompute an old diagnostic from the raw traces. Never launch a binary or rewrite evidence."""
    folder = plain(folder, True)
    if folder.parent != plain(PRIVATE, True) or not re.fullmatch(r"controls-[\w-]+", folder.name):
        raise Failed("expected a private controls run directory")

    def evidence(name, limit):
        file = plain(folder / name)
        if file.stat().st_nlink != 1 or file.stat().st_size > limit:
            raise Failed("linked or oversized diagnostic evidence")
        return file

    saved = json.loads(evidence("result.json", 32768).read_text("ascii"))
    if not isinstance(saved, dict) or saved.get("mode", "full") not in ("full", "quick"):
        raise Failed("invalid historical diagnostic")
    frames, tap, restores, pad = (saved.get(k) for k in ("frames_per_run", "first_tap", "seven_frame_restores", "pad"))
    quick = saved.get("mode") == "quick"
    if (any(type(n) is not int for n in (frames, tap, restores)) or not 0 < tap <= frames - 9 <= 9991 or
            pad not in ("gamepad", "gamecube", "pro") or
            (restores != 0 if quick else not 0 < restores <= frames // 7)):
        raise Failed("invalid historical diagnostic settings")
    for name, press in (("idle", None), ("tap", tap)):
        if evidence(name + ".txt", 32768).read_text("ascii") != script(pad, press, frames):
            raise Failed("stored input script differs from the requested diagnostic")
    start = tap - 1 if quick else 0
    trials = []
    for label in labels(quick):
        record = evidence(label + ".trace", 2 * 1024 * 1024)
        log = evidence(label + ".log", 4 * 1024 * 1024)
        trials.append((*trace(record, frames, restores if label == "rewind" else 0, start), graphics(log, frames)))
    computed = report_for(trials, pad, tap, restores, quick)
    # The original full-mode reports predate these three descriptive fields.
    if "mode" not in saved:
        saved = {"mode": "full", "first_hashed_frame": 0, "rows_per_run": frames, **saved}
    if any(json.dumps(saved.get(k), sort_keys=True) != json.dumps(v, sort_keys=True) or k not in saved
           for k, v in computed.items()):
        raise Failed("stored result and recomputed traces disagree")
    return {"historical_only": True, "processes_launched": 0, "current_build_checked": False, **computed}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--game", type=Path)
    source.add_argument("--review", type=Path, help="recheck historical logs only, without running the game")
    parser.add_argument("--quick", action="store_true", help="two input runs without repeat or restore checks")
    parser.add_argument("--probe-base-files", type=Path)
    parser.add_argument("--build", type=Path, default=PRIVATE / "full")
    parser.add_argument("--frames", type=int, default=420)
    parser.add_argument("--tap", type=int, default=240)
    parser.add_argument("--every", type=int, default=75)
    parser.add_argument("--pad", choices=["gamepad", "gamecube", "pro"], default="gamepad")
    parser.add_argument("--timeout", type=int, default=240)
    args = parser.parse_args()
    if args.review and len(sys.argv) != (2 if sys.argv[1].startswith("--review=") else 3):
        parser.error("--review reads an existing run and takes no build or run settings")
    if not ((args.quick or 7 <= args.every <= args.frames) and args.frames <= 10000 and
            0 < args.tap <= args.frames - 9 and 0 < args.timeout <= 3600):
        parser.error("invalid frame count, tap, restore interval or timeout")
    try:
        if args.review:
            historical = review(args.review)
            print(json.dumps(historical, indent=2))
            sys.exit(0 if historical["command_or_audio_change"] else 3)
        sys.exit(run(args))
    except Failed as exc:
        sys.exit("Stopped diagnostic. " + str(exc))
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit("Stopped diagnostic. Local input or process failure (" + type(exc).__name__ + ")")
