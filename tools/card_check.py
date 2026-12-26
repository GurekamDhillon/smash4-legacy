"""Play the scripted match on this PC with the new renderer and save pictures. One command, no window, no input devices.

    python tools/card_check.py private/complete "<your .wua>"

Needs a build made by tools/build_game.py and, on Windows, the x64 Visual Studio developer shell. Brings it up to date, plays GamePad-Pro.txt once and lists what was drawn, what
was left out and why. Pictures and logs stay in private/card-check-*. The game itself must play exactly as before: give an
earlier frames.txt with --before to check that.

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

ROOT = Path(__file__).resolve().parents[1]
FRAMES = 3530
SHOWN = "1500,1900,2300,2500,2760,2940,3050,3160,3230,3435,3520"


def text(path):
    data = path.read_bytes()
    return data.decode("utf-16" if data[:2] == b"\xff\xfe" else "utf8", errors="replace")


def build(folder, out):
    """Links headless-card next to headless, with its own scheduler. Returns the program."""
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
    out.mkdir(exist_ok=True)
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
    for name in ("headless.exe", "headless.pdb", "headless.lib") if end else ("headless",):
        ninja = re.sub(r"(?<![\w./-])" + re.escape(name) + r"(?![\w./-])", name.replace("headless", "headless-card"), ninja)
    (folder / "card.ninja").write_text(ninja, encoding="utf8")
    subprocess.run(["ninja", "-f", "card.ninja", "-j2", "headless-card" + end], cwd=folder, check=True, stdout=subprocess.DEVNULL)
    return folder / ("headless-card" + end)


def main():
    parser = argparse.ArgumentParser(description="Draw the scripted match with the new renderer and save pictures.")
    parser.add_argument("build", type=Path)
    parser.add_argument("game", type=Path, nargs="?")
    parser.add_argument("--with", dest="where", choices=("card", "cpu"), default="card")
    parser.add_argument("--script", type=Path, default=ROOT / "tools/native-preview/GamePad-Pro.txt")
    parser.add_argument("--frames", type=int, default=FRAMES)
    parser.add_argument("--pictures", default=SHOWN)
    parser.add_argument("--before", type=Path, help="frames.txt of an earlier run of the same script")
    parser.add_argument("--fixture", action="store_true", help="the made-up game of tests/driver/fixture.py: build is its folder")
    args = parser.parse_args()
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
    program = build(folder, work / "card-src")
    out = Path(tempfile.mkdtemp(prefix="card-check-", dir=private))
    command = [str(program), "--image", str(image), "--script", str(args.script.resolve()), "--frames", str(args.frames), "--log", "frames.txt",
               "--draw", args.where, "--pictures", ",".join(f for f in args.pictures.split(",") if int(f) < args.frames)]
    if not args.fixture:
        command += ["--game", str(game)]
    print(f"Playing {args.frames} frames in the background. Results: {out.name}", flush=True)
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)
    with (out / "console.txt").open("wb") as log:
        code = subprocess.run(command, cwd=out, stdin=subprocess.DEVNULL, stdout=log, stderr=log, creationflags=flags, env=dict(os.environ)).returncode
    console = text(out / "console.txt").splitlines()
    for line in console:
        if line.startswith(("drawing on", "PICTURE")):
            print(line)
    last = max((i for i, line in enumerate(console) if line.startswith("DRAWN")), default=None)   # the totals of the last report
    for line in console[last:] if last is not None else []:
        if not line.startswith(("DRAWN", "APPROXIMATE", "LEFT OUT")):
            break
        print(line)
    frames = {int(l.split()[0]): l for l in (out / "frames.txt").read_text().splitlines() if l[:1].isdigit() and len(l.split()) == 6} if (out / "frames.txt").is_file() else {}
    print(f"exit {code}, {len(frames)} of {args.frames} frames")
    good = code == 0 and len(frames) == args.frames
    if code:
        print("\n".join(console[-6:]))
    if args.before:
        old = {int(l.split()[0]): l for l in args.before.read_text().splitlines() if l[:1].isdigit() and len(l.split()) == 6}
        shared = [f for f in frames if f in old]
        first = next((f for f in shared if frames[f] != old[f]), None)
        print(f"{len(shared)} frames in common with the earlier run, first difference: {first}")
        good = good and first is None and bool(shared)
    print("PASS" if good else "NOT YET", "- pictures are for looking at: nothing here judges them")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
