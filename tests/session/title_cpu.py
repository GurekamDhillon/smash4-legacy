"""Check two scripted CPU rollback peers. No display, gamepad or audio device.

The fixture has no TV copy. A title run must end on a confirmed TV swap.
Matching final pixels do not prove earlier frames, speed or gameplay.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import asyncio
import json
from pathlib import Path
import re
import tempfile

from direct_session import EXT, FRAMES, IMAGE, SESSION, Trial, check
from title_output import make_mount
import title_pair


def graphics(games, frames, *, synthetic, stress):
    check(len(games) == 2, "need two CPU peers")
    pictures = []
    for g in games:
        cpu = g.get("cpu")
        check(isinstance(cpu, dict) and all(type(cpu.get(field)) is int and cpu[field] >= 0
              for field in ("captures", "followed", "redrawn", "scan_swaps", "draws",
                            "rendered", "last_swap_frame", "width", "height")),
              "invalid CPU rollback evidence")
        check(cpu["last_swap_frame"] == g["confirmed"] == frames and g["presented"] == 0 and
              g["swaps"] > 0 and "tv_digest" in cpu and
              cpu["captures"] > 0 and cpu["scan_swaps"] > 0 and cpu["followed"] <= g["replayed"]
              and cpu["draws"] == cpu["rendered"], "unconfirmed or incomplete CPU execution")
        image = cpu["width"], cpu["height"], cpu["tv_digest"]
        if synthetic:
            check(image == (0, 0, None) and not cpu["draws"] and g["swaps"] == frames and
                  cpu["scan_swaps"] == frames + g["replayed"] + cpu["redrawn"] - cpu["followed"],
                  "the driver fixture has no TV image and one SWAP per visible step")
        else:
            check(cpu["rendered"] and image[0] and image[1] and
                  isinstance(image[2], str) and re.fullmatch("[a-f0-9]{64}", image[2]),
                  "missing confirmed CPU TV pixels")
        pictures.append(image)
    check(len(pictures) == 2 and pictures[0] == pictures[1], "CPU TV output disagrees")
    if stress:
        check(any(g["depth"] == 7 and g["cpu"]["followed"] >= 6 for g in games),
              "no verified seven-frame graphics correction")


def fixture(bins, tmp):
    counts = (b"S4_CPU frame=60 confirmed=60 last_swap=59 fresh=0 attached=1 redraw=0 "
              b"stream=0 render=0 unrendered=-1 omissions=0 assumptions=0 approximate=0")
    check(counts.decode() in title_pair.peer_failure(0, 6, b"ignored\n" + counts) and
          "S4_CPU" not in title_pair.peer_failure(0, 6, counts + b" private"),
          "CPU failure summary accepted unrecognized data or lost valid counts")
    trial = Trial(bins, tmp)
    roots = [tmp / "first", tmp / "second"]
    for root in roots:
        make_mount(root)
    binary = bins / ("s4_title_cpu_test" + EXT)
    # Otherwise identical profiles must not pair across timing and CPU modes.
    mixed = title_pair.commands(binary, IMAGE, roots, trial.paths, FRAMES, False)
    mixed[1][0] = bins / ("s4_title_output_test" + EXT)
    trial.pair(mixed, 4)
    for stress in (False, True):
        commands = title_pair.commands(binary, IMAGE, roots, trial.paths, FRAMES, stress)
        reports = asyncio.run(title_pair.run(commands, FRAMES, "synthetic-title-cpu", 60))
        games = [r["games"][0] for r in reports]
        graphics(games, FRAMES, synthetic=True, stress=stress)
        for game in games:
            check((game["state_digest"], game["output_digest"]) == trial.oracle,
                  "CPU attachment changed corrected output")
        print("PASS synthetic CPU rollback, stress", stress, "TV images 0, gameplay_accepted=0")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin-dir", type=Path, default=SESSION)
    parser.add_argument("--game", type=Path)
    parser.add_argument("--image", type=Path)
    parser.add_argument("--recording", type=Path)
    parser.add_argument("--frames", type=int)
    parser.add_argument("--stress", action="store_true")
    args = parser.parse_args()
    bins = args.bin_dir.resolve()
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        real = (args.game, args.image, args.recording, args.frames)
        if all(value is None for value in real) and not args.stress:
            return fixture(bins, tmp)
        if any(value is None for value in real) or not 16 <= args.frames <= 65535:
            parser.error("title mode needs --game --image --recording --frames 16..65535")
        scripts = title_pair.split_recording(args.recording, args.frames, tmp)
        commands = title_pair.commands(bins / ("s4_direct_title_cpu" + EXT), args.image,
                                       [args.game] * 2, scripts, args.frames, args.stress)
        reports = asyncio.run(title_pair.run(commands, args.frames, "headless-title-cpu"))
        graphics([r["games"][0] for r in reports], args.frames, synthetic=False, stress=args.stress)
        print(json.dumps(reports))


if __name__ == "__main__":
    main()
