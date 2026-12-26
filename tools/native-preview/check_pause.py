"""Find out whether the CPU preview still loses the picture after Plus. One command, no window, no input devices.

    python tools/native-preview/check_pause.py private/complete "<your .wua>"

Rebuilds the preview, then plays GamePad-Pro.txt and control-no-first-plus.txt side by side at low priority.
The two scripts differ only in the first Plus (3190 to 3198), so the paused stretches trade places:

    frame          3230 3300   3435   3520
    GamePad-Pro    paused      play   paused     (Plus at 3190, 3400, 3460)
    control        play        paused play       (Plus at 3400, 3460)

Everything it writes stays in private/pause-check-*. Prints counts only.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
SAMPLES = [2940, 3160, 3230, 3300, 3435, 3520]
FRAMES = 3530
FIRST_PLUS = 3190
SCRIPTS = {"pause": "GamePad-Pro.txt", "control": "control-no-first-plus.txt"}


def text(path):
    data = path.read_bytes()
    return data.decode("utf-16" if data[:2] == b"\xff\xfe" else "utf8", errors="replace")


def read(folder):
    """The frame records and, for each sample, its counts and the reasons draws were left out."""
    rows = {}
    log = folder / "frames.txt"
    for line in (log.read_bytes() if log.is_file() else b"").splitlines():
        parts = line.split()
        if len(parts) == 6 and parts[0].isdigit():
            rows[int(parts[0])] = line
    console = text(folder / "console.txt")
    samples = {int(m[1]): {"counts": tuple(map(int, m.group(2, 3, 4, 5))), "skips": []} for m in re.finditer(
        r"CPU frame (\d+) submitted (\d+) meshes (\d+) unsupported (\d+) nonblack (\d+)", console)}
    for m in re.finditer(r"CPU skip (\d+) (\d+) (.+)", console):
        if int(m[1]) in samples:
            samples[int(m[1])]["skips"].append((int(m[2]), m[3].strip()))
    return rows, samples


def play(exe, image, game, folder, script):
    folder.mkdir()
    env = dict(os.environ, S4_PREVIEW=" ".join(map(str, SAMPLES)))
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)
    log = (folder / "console.txt").open("wb")
    return subprocess.Popen([exe, "--image", image, "--game", game, "--script", script, "--frames", str(FRAMES),
                             "--log", "frames.txt"], cwd=folder, env=env, stdin=subprocess.DEVNULL, stdout=log,
                            stderr=log, creationflags=flags)


def report(out, codes, private):
    problems = []
    runs = {name: read(out / name) for name in SCRIPTS}
    for name, (rows, samples) in runs.items():
        print(f"\n{name} ({SCRIPTS[name]}): exit {codes[name]}, {len(rows)} of {FRAMES} frames")
        if codes[name] or sorted(rows) != list(range(FRAMES)):
            problems.append(f"{name} did not finish")
        for frame in SAMPLES:
            if frame not in samples:
                print(f"  {frame}: no record")
                problems.append(f"{name} has no record of frame {frame}")
                continue
            drawn, meshes, unsupported, lit = samples[frame]["counts"]
            print(f"  {frame}: draws {drawn}, meshes {meshes}, unsupported {unsupported}, lit pixels {lit}")
            for count, why in sorted(samples[frame]["skips"], reverse=True):
                print(f"        {count:4} {why}")
            if not lit:
                problems.append(f"{name} has no picture at frame {frame}")
    a, b = runs["pause"][0], runs["control"][0]
    different = next((f for f in range(FRAMES) if a.get(f) != b.get(f)), None)
    print(f"\nfirst different frame between the two scripts: {different} (expected {FIRST_PLUS} or just after)")
    if different is None or different < FIRST_PLUS:
        problems.append("the two scripts should only separate at the first Plus")
    # Pictures from before this change must not move.
    for frame in (2940, 3160):
        new = out / "pause" / "screens" / f"{frame}.bmp"
        old = [p for p in private.glob(f"**/screens/{frame}.bmp") if out not in p.parents and "pause-check-" not in str(p)]
        if new.is_file() and old:
            same = sum(p.read_bytes() == new.read_bytes() for p in old)
            print(f"frame {frame}: equal to {same} of {len(old)} earlier pictures")
            if same != len(old):
                problems.append(f"frame {frame} differs from an earlier picture")
        elif new.is_file():
            print(f"frame {frame}: no earlier picture to compare with")
    print("\n" + ("PASS: every sample has a picture" if not problems else "NOT YET:\n  " + "\n  ".join(problems)))
    return not problems


def main():
    parser = argparse.ArgumentParser(description="Compare the preview with and without the first Plus.")
    parser.add_argument("build", type=Path)
    parser.add_argument("game", type=Path)
    parser.add_argument("--no-build", action="store_true", help="use the cpu-preview already built")
    parser.add_argument("--one-at-a-time", action="store_true", help="less memory, twice the time")
    args = parser.parse_args()
    private = (Path.cwd() / "private").resolve()
    build, game = args.build.resolve(), args.game.resolve()
    if not build.is_relative_to(private):
        parser.error("the build folder must be inside private/")
    if game.suffix.lower() == ".txt" and game.is_file():   # a list of paths, like replay.py takes
        game = Path(text(game).splitlines()[0].strip().lstrip("\ufeff"))
    if game.suffix.lower() != ".wua" or not game.is_file():
        parser.error("the .wua was not found")
    if not args.no_build:
        subprocess.run([sys.executable, HERE / "build_preview.py", args.build], check=True)
    exe, image = build / "build/game/cpu-preview.exe", build / "generated/image.bin"
    for path in (exe, image):
        if not path.is_file():
            parser.error(f"missing {path.name}")
    out = Path(tempfile.mkdtemp(prefix="pause-check-", dir=private))
    print(f"Playing {FRAMES} frames twice in the background. Results: private/{out.name}", flush=True)
    running, codes = {}, {}
    try:
        for name, script in SCRIPTS.items():
            running[name] = play(exe, image, game, out / name, HERE / script)
            if args.one_at_a_time:
                codes[name] = running[name].wait()
        for name, process in running.items():
            codes[name] = process.wait()
    finally:
        for process in running.values():
            if process.poll() is None:
                process.terminate()
    return 0 if report(out, codes, private) else 1


if __name__ == "__main__":
    sys.exit(main())
