"""Play the original game in a window. Builds what is missing first.

    python tools/play.py private/complete "<your .wua>" --fast

Needs a build made by tools/build_game.py and, on Windows, the x64 Visual Studio developer shell. The .wua can also be a
text file whose first line says where it is. --fast uses the game's code compiled with optimization, in private/fast: see
tools/card_check.py. Without it the game is slow. Save data goes to a folder of its own, private/vanilla-saves: nothing of
Legacy, Cemu or a console is read or changed.
Fast runs share private/fast/pipelines.bin with card_check.py. Use --cold-pipelines for a cold run.

--measure N plays N frames as fast as this PC can, without a script, sums or waiting, and only prints the times.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from pathlib import Path
import subprocess
import sys

# Embedded Windows Python may omit the script directory from sys.path.
if sys.flags.isolated:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
import card_check


def main():
    parser = argparse.ArgumentParser(description="Play the original game in a window.")
    parser.add_argument("build", type=Path)
    parser.add_argument("game", type=Path, nargs="?")
    parser.add_argument("--fast", action="store_true", help="the game's code compiled with optimization. The first time takes long")
    parser.add_argument("--cold-pipelines", action="store_true", help="leave the local Vulkan pipeline cache untouched")
    scale = parser.add_mutually_exclusive_group()
    scale.add_argument("--third-scene", action="store_true", help="experimental Vulkan 640x360 scene for 1080p targets, including wide blending. Reduces sharpness and can change lighting")
    scale.add_argument("--half-scene", action="store_true", help="experimental Vulkan 960x540 scene for 1080p targets, including wide blending. Reduces sharpness and can change lighting")
    parser.add_argument("--wide-blend", action="store_true", help="experimental Vulkan mode: delay signed color rounding between blends, which can change lighting")
    parser.add_argument("--jobs", type=int, default=2, help="files to compile at once")
    parser.add_argument("--measure", type=int, metavar="N", help="stop after N frames and do not wait for the clock")
    parser.add_argument("--fixture", action="store_true", help="the made-up game of tests/driver/fixture.py: build is its folder")
    args = parser.parse_args()
    work = args.build.resolve()
    private = work if args.fixture else (Path.cwd() / "private").resolve()
    folder, image = (work / "out", work / "gen/image.bin") if args.fixture else (work / "build/game", work / "generated/image.bin")
    game = args.game.resolve() if args.game else None
    if not args.fixture:
        if not work.is_relative_to(private):
            parser.error("the build folder must be inside private/")
        if game and game.suffix.lower() == ".txt" and game.is_file():
            game = Path(card_check.text(game).splitlines()[0].strip().lstrip("\ufeff"))
        if not game or game.suffix.lower() != ".wua" or not game.is_file():
            parser.error("the .wua was not found")
    if not (folder / "build.ninja").is_file() or not image.is_file():
        parser.error("this folder has no build")
    out = work / "card-src"
    if args.fast:
        folder, out = card_check.optimized(folder, private / "fast"), private / "fast/card-src"
    print(f"Building what is missing. Progress: {(out / 'build-log.txt').relative_to(private.parent)}", flush=True)
    program = card_check.build(folder, out, args.jobs, "play")
    saves = private / "vanilla-saves"
    saves.mkdir(exist_ok=True)
    command = [str(program), "--image", str(image), "--saves", str(saves)]
    if game:
        command += ["--game", str(game)]
    if args.measure:
        command += ["--frames", str(args.measure), "--fast-forward", "yes"]
    log = private / "play-log.txt"
    print(f"Playing. Messages: {log.relative_to(private.parent)}", flush=True)
    with log.open("wb") as to:
        code = subprocess.run(command, cwd=private, stdin=subprocess.DEVNULL, stdout=to, stderr=to,
                              env=card_check.pipeline_environment(args, private)).returncode
    lines = card_check.text(log).splitlines()
    first = next((i for i, line in enumerate(lines) if " a second. " in line and "went into drawing" in line), None)
    print("\n".join(lines[first:] if first is not None else lines[-12:]))
    return code


if __name__ == "__main__":
    sys.exit(main())
