"""Play the original game in a window. Builds what is missing first.

    python tools/play.py private/complete "<your .wua>" --fast
    python tools/play.py private/complete "<your extracted titles>" --profile legacy --legacy-outfits private/outfits.bin

Needs a build made by tools/build_game.py and, on Windows, the x64 Visual Studio developer shell. Choose a .wua or
the parent of the extracted US base and update v304. A text file may name either input on its first line, relative
to the current directory. --fast uses the game's code compiled with optimization, in private/fast: see
tools/card_check.py. This window diagnostic defaults to Vanilla. Legacy selects separate storage and permits a prebuilt
outfit pack. Both run the original title's gameplay and menus. Neither uses launcher or console saves.
Vanilla keeps private/vanilla-saves and play-log.txt. Legacy uses private/legacy-saves and legacy-play-log.txt.
Fast runs use private/fast/pipelines.bin for Vanilla and legacy-pipelines.bin for Legacy. Use --cold-pipelines for a cold run.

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


def profile_outputs(parser, args, private, profile):
    saves = private / (profile + "-saves")
    log = private / ("legacy-play-log.txt" if profile == "legacy" else "play-log.txt")
    env = card_check.pipeline_environment(args, private)
    # A cache inherited from another launch could point into the other profile.
    env.pop("S4_PIPELINES", None)
    files = [log]
    if args.fast and not args.fixture and not args.cold_pipelines:
        cache = private / "fast" / ("legacy-pipelines.bin" if profile == "legacy" else "pipelines.bin")
        env["S4_PIPELINES"] = str(cache)
        files.append(cache)
    inputs = {p.resolve() for p in (args.legacy_outfits, args.gc_pads) if p}
    for path in (saves, *files):
        if (path.is_symlink() or getattr(path, "is_junction", lambda: False)()
                or path.resolve() != path or path in inputs):
            parser.error("profile saves, log and pipeline cache must be separate local paths")
        if path.exists() and path == saves and not path.is_dir():
            parser.error("profile saves require a directory")
        if path.exists() and path in files and (not path.is_file() or path.stat().st_nlink != 1):
            parser.error("profile saves, log and pipeline cache must be separate local paths")
    return saves, log, env


def main():
    parser = argparse.ArgumentParser(description="Play the original game in a window.")
    parser.add_argument("build", type=Path)
    parser.add_argument("game", type=Path, nargs="?")
    parser.add_argument("--profile", action="append", choices=("vanilla", "legacy"),
                        help="window diagnostic storage (default vanilla). Both profiles run stock gameplay and menus")
    parser.add_argument("--legacy-outfits", type=Path, metavar="PACK",
                        help="prebuilt outfit pack for an offline --profile legacy run")
    parser.add_argument("--fast", action="store_true", help="the game's code compiled with optimization. The first time takes long")
    parser.add_argument("--cold-pipelines", action="store_true", help="leave the local Vulkan pipeline cache untouched")
    scale = parser.add_mutually_exclusive_group()
    scale.add_argument("--third-scene", action="store_true", help="experimental Vulkan 640x360 scene for 1080p targets, including wide blending. Reduces sharpness and can change lighting")
    scale.add_argument("--half-scene", action="store_true", help="experimental Vulkan 960x540 scene for 1080p targets, including wide blending. Reduces sharpness and can change lighting")
    parser.add_argument("--wide-blend", action="store_true", help="experimental Vulkan mode: delay signed color rounding between blends, which can change lighting")
    parser.add_argument("--gc-pads", type=Path, help="use a two-port GameCube calibration file (Windows USB build)")
    parser.add_argument("--gc-check", action="store_true", help="report aggregate GameCube port travel and reconnects after play")
    parser.add_argument("--jobs", type=int, default=2, help="files to compile at once")
    parser.add_argument("--measure", type=int, metavar="N", help="stop after N frames and do not wait for the clock")
    parser.add_argument("--fixture", action="store_true", help="the made-up game of tests/driver/fixture.py: build is its folder")
    args = parser.parse_args()
    if args.measure is not None and not 1 <= args.measure < 2**64:
        parser.error("--measure requires a positive 64-bit frame count")
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    if args.gc_check and (not args.gc_pads or args.fixture or args.measure is not None):
        parser.error("--gc-check requires --gc-pads and normal full-game play")
    if args.profile and len(args.profile) != 1:
        parser.error("choose one profile")
    profile = args.profile[0] if args.profile else "vanilla"
    if args.legacy_outfits and (profile != "legacy" or args.fixture):
        parser.error("--legacy-outfits requires --profile legacy and a complete game")
    work = args.build.resolve()
    private = work if args.fixture else (Path.cwd() / "private").resolve()
    folder, image = (work / "out", work / "gen/image.bin") if args.fixture else (work / "build/game", work / "generated/image.bin")
    if args.fixture:
        game = args.game.resolve() if args.game else None
    else:
        if not work.is_relative_to(private):
            parser.error("the build folder must be inside private/")
        game = card_check.game_path(parser, args.game)
    if not (folder / "build.ninja").is_file() or not image.is_file():
        parser.error("this folder has no build")
    if args.gc_pads and not args.gc_pads.is_file():
        parser.error("missing GameCube calibration file")
    if args.legacy_outfits:
        if not args.legacy_outfits.is_file():
            parser.error("missing Legacy outfit pack")
        try:
            with args.legacy_outfits.open("rb") as stream:
                header = stream.read(8)
        except OSError:
            parser.error("cannot read Legacy outfit pack")
        if header not in (b"S4OUTF1\n", b"S4OUTF2\n"):
            parser.error("unrecognized Legacy outfit pack")
        if header == b"S4OUTF2\n" and not game.is_dir():
            parser.error("packed Legacy outfits require extracted titles")
    saves, log, env = profile_outputs(parser, args, private, profile)
    out = work / "card-src"
    if args.fast:
        folder, out = card_check.optimized(folder, private / "fast"), private / "fast/card-src"
    if args.gc_pads:
        if not card_check.configuration(folder).get("S4_PLAYER_LIBUSB"):
            parser.error("--gc-pads needs a build with S4_PLAYER_LIBUSB")
    print(f"Building what is missing. Progress: {(out / 'build-log.txt').relative_to(private.parent)}", flush=True)
    program = card_check.build(folder, out, args.jobs, "play")
    saves.mkdir(exist_ok=True)
    command = [str(program), "--image", str(image), "--saves", str(saves), "--profile", profile]
    if game:
        command += ["--game", str(game)]
    if profile == "legacy":
        print("Legacy storage selected. This diagnostic runs stock gameplay and menus.", flush=True)
    if args.legacy_outfits:
        command += ["--legacy-outfits", str(args.legacy_outfits.resolve())]
    if args.gc_pads:
        command += ["--gc-pads", str(args.gc_pads.resolve())]
        if args.gc_check:
            command += ["--gc-check", "yes"]
    if args.measure is not None:
        command += ["--frames", str(args.measure), "--fast-forward", "yes"]
    print(f"Playing. Messages: {log.relative_to(private.parent)}", flush=True)
    with log.open("wb") as to:
        code = subprocess.run(command, cwd=private, stdin=subprocess.DEVNULL, stdout=to, stderr=to,
                              env=env).returncode
    lines = card_check.text(log).splitlines()
    first = next((i for i, line in enumerate(lines) if " a second. " in line and "went into drawing" in line), None)
    print("\n".join(lines[first:] if first is not None else lines[-12:]))
    return code


if __name__ == "__main__":
    sys.exit(main())
