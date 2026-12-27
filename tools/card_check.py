"""Play the scripted match on this PC with the new renderer and save pictures. One command, no window, no input devices.

    python tools/card_check.py private/complete "<your .wua>"

Needs a build made by tools/build_game.py and, on Windows, the x64 Visual Studio developer shell. Brings it up to date,
plays GamePad-Pro.txt once and lists what was drawn, what was left out and why. Pictures and logs stay in private/card-check-*. The game itself must play exactly as before: give an
earlier frames.txt with --before to check that.

It also looks at a small copy of every screen shown: PAUSED and PLAYING say whether any was black in those parts of the
match (frames 3230 and 3520 are paused ones), SCREENS lists every black stretch, PACE has speed and memory every 600 frames.

--fast compiles the game's code again with optimization, in private/fast, and plays that. The first time takes long: the
plan reckons with a bit over two hours of one core, shared between the ones it may use (--jobs). It runs at low priority,
can be stopped and goes on where it was. The build given is only read. The game must play exactly as in the other one.

The boot build has no optimization and its functions need a lot of stack, so this program gets 4 MiB for each game thread
instead of 512 KiB, in a private copy of scheduler.cpp. The normal program keeps its size.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
FRAMES = 3530
SHOWN = "1500,1900,2300,2500,2760,2940,3050,3160,3230,3435,3520"
MATCH_SAMPLES = "2760,2940,3000,3050,3100,3160,3230,3435,3520,3700,3900,4500,5500,6500,7500,8500,9500,10000,10300,10440,10520,10650,10850,11100,11400,11800,12100"


def timed_inputs():
    """Extend the original replay only after its 3,650-frame reference ends."""
    lines = [(ROOT / "tools/native-preview/GamePad-Pro.txt").read_text().rstrip()]

    def pad(frame, button, x=0, y=0, player=1):
        controller = "gamepad" if player == 1 else "pro"
        lines.append(f"{frame} {player} {controller} {button} {x} {y} 0 0 0 0")

    pad(3650, "plus")
    pad(3658, "none")
    for frame in range(3720, 10330, 240):
        pad(frame, "none", 100)
        pad(frame, "none", -90, player=2)
        pad(frame + 40, "a", 100)
        pad(frame + 42, "b", -80, player=2)
        pad(frame + 56, "none")
        pad(frame + 60, "none", player=2)
        pad(frame + 88, "b", 0, 100)
        pad(frame + 99, "none")
        pad(frame + 140, "a", -80)
        pad(frame + 149, "none")
        pad(frame + 164, "a", -100, player=2)
        pad(frame + 176, "none", player=2)
    for frame in (10940, 11200, 11500, 11840):
        pad(frame, "a")
        pad(frame + 10, "none")
    return "\n".join(lines) + "\n"


def judge(folder, timed, samples_only):
    """Black screens where there must be none: while paused and while playing. Says what it found, returns whether it is good."""
    path = folder / "screens.txt"
    if not path.is_file():
        print("no screens.txt: nothing is known about the screens")
        return False
    shown = {int(a): (int(b), int(c)) for a, b, c in (line.split() for line in path.read_text().splitlines()[1:])}
    good = True
    paused = [(3210, 3399), (3480, 3649)]                      # from + in GamePad-Pro.txt, with some frames for the pause to open
    playing = [(2940, 3189), (3420, 3459)] + ([(3680, 10499)] if timed else [])
    for kind, stretches in (("PAUSED", paused), ("PLAYING", playing)):
        for first, last in stretches:
            seen = {f: shown[f] for f in range(first, last + 1) if f in shown}
            if not seen:
                continue
            black = [f for f, (lit, _) in seen.items() if lit < 5]          # -1: a swap without a picture. 5 of 1000 is what the program calls black
            gaps = 0 if samples_only else max(b - a for a, b in zip([first - 1, *seen], [*seen, min(last, max(shown)) + 1])) - 1
            print(f"{kind} {first}-{last}: {len(seen)} screens, {len(black)} black{' at ' + str(black[:5]) if black else ''}, {sum(c for _, c in seen.values())} changed"
                  + (f", {gaps} frames in a row without a new one" if gaps > 2 else ""))
            good = good and not black and gaps < 60
    return good


def text(path):
    data = path.read_bytes()
    return data.decode("utf-16" if data[:2] == b"\xff\xfe" else "utf8", errors="replace")


QUIET = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)


def optimized(folder, fast):
    """A second build of the same generated code, with optimization. Returns its folder."""
    new = fast / "build/game"
    if (new / "build.ninja").is_file():
        return new
    kept = {}
    for line in (folder / "CMakeCache.txt").read_text(encoding="utf8", errors="replace").splitlines():
        found = re.match(r"([A-Za-z0-9_]+):[A-Z]+=(.*)$", line)
        if found and found[1] in ("CMAKE_C_COMPILER", "CMAKE_CXX_COMPILER", "CMAKE_MAKE_PROGRAM", "S4_GENERATED", "S4_REVISION", "S4_SOURCE_SLOTS"):
            kept[found[1]] = found[2]
    if not kept.get("S4_GENERATED"):
        sys.exit("this build does not say where its generated code is")
    new.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cmake", "-S", str(ROOT), "-B", str(new), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DS4_BOOT_BUILD=OFF", "-DS4_CHECK_RETURNS=OFF",
                    *(f"-D{k}={v}" for k, v in kept.items() if v)], check=True, stdout=subprocess.DEVNULL, creationflags=QUIET)
    return new


def build(folder, out, jobs=2, target="headless"):
    """Links headless-card next to headless (or play-card next to play), with its own scheduler. Returns the program."""
    subprocess.run(["cmake", str(folder)], check=True, stdout=subprocess.DEVNULL)
    source = (ROOT / "runtime/sched/scheduler.cpp").read_text(encoding="utf8")
    for near in ('"scheduler.h"', '"../platform/pages.h"'):
        if source.count(near) != 1:
            sys.exit("scheduler.cpp changed: this tool needs a look")
    source = source.replace('"scheduler.h"', f'"{(ROOT / "runtime/sched/scheduler.h").as_posix()}"')
    source = source.replace('"../platform/pages.h"', f'"{(ROOT / "runtime/platform/pages.h").as_posix()}"')
    source, found = re.subn(r"\bHOST_STACK\b", "(4u * 1024 * 1024)", source)
    if found < 4:
        sys.exit("scheduler.cpp changed: this tool needs a look")
    out.mkdir(parents=True, exist_ok=True)
    copy = out / "scheduler.cpp"
    if not copy.is_file() or copy.read_text(encoding="utf8") != source:
        copy.write_text(source, encoding="utf8", newline="\n")
    ninja = (folder / "build.ninja").read_text(encoding="utf8")
    path = copy.as_posix().replace(":", "$:").replace(" ", "$ ")
    rule = re.compile(r"(?m)^(build [^\n]*?sched/scheduler\.cpp)(\.o(?:bj)?: CXX_COMPILER\S* )[^\n|]*?( \|\|[^\n]*)$")
    ninja, found = rule.subn(lambda m: m[1] + ".card" + m[2] + path + m[3], ninja)
    if found != 1:
        sys.exit("the build file is not what this tool expects")
    ninja = re.sub(r"(sched/scheduler\.cpp)(\.o(?:bj)?)(?=[ \n])", r"\1.card\2", ninja)
    end = ".exe" if (sys.platform == "win32") else ""
    for name in (f"{target}.exe", f"{target}.pdb", f"{target}.lib") if end else (target,):
        ninja = re.sub(r"(?<![\w./-])" + re.escape(name) + r"(?![\w./-])", name.replace(target, target + "-card"), ninja)
    (folder / "card.ninja").write_text(ninja, encoding="utf8")
    with (out / "build-log.txt").open("wb") as log:
        code = subprocess.run(["ninja", "-f", "card.ninja", f"-j{jobs}", target + "-card" + end], cwd=folder, stdin=subprocess.DEVNULL, stdout=log, stderr=log, creationflags=QUIET).returncode
    if code:
        sys.exit("the build failed. The end of its log:\n" + "\n".join(text(out / "build-log.txt").splitlines()[-15:]))
    return folder / (target + "-card" + end)


def main():
    parser = argparse.ArgumentParser(description="Draw the scripted match with the new renderer and save pictures.")
    parser.add_argument("build", type=Path)
    parser.add_argument("game", type=Path, nargs="?")
    parser.add_argument("--with", dest="where", choices=("card", "cpu"), default="card")
    inputs = parser.add_mutually_exclusive_group()
    inputs.add_argument("--script", type=Path)
    inputs.add_argument("--timed-match", action="store_true", help="resume after both pauses and play through the timer")
    parser.add_argument("--frames", type=int)
    parser.add_argument("--pictures")
    parser.add_argument("--sample-only", action="store_true", help="draw each requested frame and two preceding frames, skipping intermediate graphics history")
    parser.add_argument("--before", type=Path, help="frames.txt of an earlier run of the same script")
    parser.add_argument("--fast", action="store_true", help="compile the game's code with optimization first, in private/fast. The first time takes long")
    parser.add_argument("--jobs", type=int, default=2, help="files to compile at once")
    parser.add_argument("--fixture", action="store_true", help="the made-up game of tests/driver/fixture.py: build is its folder")
    args = parser.parse_args()
    if args.timed_match and args.fixture:
        parser.error("--timed-match requires the real game")
    if args.frames is None:
        args.frames = 12101 if args.timed_match else FRAMES
    if args.pictures is None:
        args.pictures = MATCH_SAMPLES if args.timed_match else SHOWN
    if args.frames < 1 or not re.fullmatch(r"\d{1,9}(,\d{1,9})*", args.pictures):
        parser.error("use a positive frame count and comma-separated picture numbers")
    samples = [int(f) for f in args.pictures.split(",") if int(f) < args.frames]
    if args.sample_only and not samples:
        parser.error("no picture falls within the requested run")
    work = args.build.resolve()
    private = work if args.fixture else (Path.cwd() / "private").resolve()
    folder, image = (work / "out", work / "gen/image.bin") if args.fixture else (work / "build/game", work / "generated/image.bin")
    if not args.fixture:
        if not work.is_relative_to(private):
            parser.error("the build folder must be inside private/")
        game = args.game.resolve() if args.game else None
        if game and game.suffix.lower() == ".txt" and game.is_file():
            game = Path(text(game).splitlines()[0].strip().lstrip("\ufeff"))
        if not game or game.suffix.lower() != ".wua" or not game.is_file():
            parser.error("the .wua was not found")
    if not (folder / "build.ninja").is_file() or not image.is_file():
        parser.error("this folder has no build")
    if args.fast:
        fast = private / "fast"
        folder = optimized(folder, fast)
        print(f"Compiling with optimization, {args.jobs} files at once. Progress: {(fast / 'card-src/build-log.txt').relative_to(private.parent)}", flush=True)
        program = build(folder, fast / "card-src", args.jobs)
    else:
        program = build(folder, work / "card-src", args.jobs)
    out = Path(tempfile.mkdtemp(prefix="card-check-", dir=private))
    script = args.script or ROOT / "tools/native-preview/GamePad-Pro.txt"
    if args.timed_match:
        script = out / "extended.txt"
        script.write_text(timed_inputs(), encoding="utf8")
    command = [str(program), "--image", str(image), "--script", str(script.resolve()), "--frames", str(args.frames), "--log", "frames.txt",
               "--draw", args.where, "--pictures", ",".join(map(str, samples))]
    if args.sample_only:
        command.append("--sample-only")
        print("Sparse diagnostic. Intermediate pictures and timings do not represent continuous rendering.")
    if not args.fixture:
        command += ["--game", str(game)]
    print(f"Playing {args.frames} frames in the background. Results: {out.name}", flush=True)
    started = time.monotonic()
    with (out / "console.txt").open("wb") as log:
        code = subprocess.run(command, cwd=out, stdin=subprocess.DEVNULL, stdout=log, stderr=log, creationflags=QUIET, env=dict(os.environ)).returncode
    seconds = time.monotonic() - started
    console = text(out / "console.txt").splitlines()
    for line in console:
        if line.startswith(("drawing on", "PICTURE")):
            print(line)
    last = max((i for i, line in enumerate(console) if line.startswith("DRAWN")), default=None)   # the totals of the last report
    for line in console[last:] if last is not None else []:
        if not line.startswith(("DRAWN", "APPROXIMATE", "CARD", "BACK", "BY HAND", "LEFT OUT", "SCREENS", "PACE")):
            break
        print(line)
    lines = (out / "frames.txt").read_text().splitlines() if (out / "frames.txt").is_file() else []
    records = [line for line in lines if line[:1].isdigit()]
    frames = {int(line.split()[0]): line for line in records if len(line.split()) == 6 and line.split()[0].isdigit()}
    print(f"exit {code}, {len(frames)} of {args.frames} frames in {seconds:.0f} s: {len(frames) / max(seconds, 1e-3):.1f} a second, loading included")
    good = (code == 0 and lines[-1:] == ["complete"] and len(records) == len(frames) == args.frames
            and all(i == frame for i, frame in enumerate(frames)))
    if not args.fixture:
        missing = [f for f in samples if not (out / "pictures" / f"{f}-tv.bmp").is_file()]
        if missing:
            print("Missing TV images:", missing)
            good = False
        if not args.script:
            good = judge(out, args.timed_match, args.sample_only) and good
    if code:
        print("\n".join(console[-6:]))
    if args.before:
        old = {int(l.split()[0]): l for l in args.before.read_text().splitlines() if l[:1].isdigit() and len(l.split()) == 6}
        shared = [f for f in frames if f in old]
        first = next((f for f in shared if frames[f] != old[f]), None)
        print(f"{len(shared)} frames in common with the earlier run, first difference: {first}")
        good = good and first is None and bool(shared)
    print("PASS" if good else "NOT YET", "- inspect the images separately for visual correctness")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
