"""Draw any menu screen with both players, from the real menus, the v9 layers and the player's own outfits and stages.

    python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/screen.png right,x a,a
    python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/options.png --from title a down down a

    python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/practice.png --from practice r down

The words are presses, one for each frame: player one's and player two's button, or . for none. win1, win2 and tie end a
game. For two games with rotating stages use --rotation round-robin a,a plus a win1 a win2.
Stage select needs --game and --update for its stages. Needs Clang, NumPy and Pillow. The picture shows art from the game: keep it in private/. See docs/presentation/HOST.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import functools
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from dump import Dump, Invalid, need
import stages
import tables
import textures

ROOT = Path(__file__).resolve().parents[2]
LAYERS = json.loads((ROOT / "mod/menus/layers/layout.json").read_text("utf-8"))["assets"]
LAYER, PORTRAIT, STOCK, TEXT, PICTURE = range(5)


def layer(name):
    """Where the file of a layer is, or None. Fighter select leaves out its group."""
    group, _, own = name.rpartition("/")
    row = LAYERS.get(group or "character-select", {}).get(own)
    path = row and ROOT / "mod/menus" / row["file"]
    return path if path and path.is_file() else None


def stage_folder(args, folder):
    """The game's normal stages with their pictures, only for as long as the drawing takes."""
    if not args.game:
        return ""
    dump = Dump(args.game, args.update)
    for stage in stages.stages(dump):
        kind, name = stage.split("/")
        pictures = [f"ui/replace/{more}stage/stage_11/stage_11_{name}.nut" for more in ("", "append/")]
        picture = next((p for p in pictures if p in dump.files), None)
        if kind == "melee" and picture:
            stages.write(folder / name / "legal", stages.geometry(*stages.legal(dump, stage), stage))
            (folder / name / "picture.nut").write_bytes(dump.read(picture))
    names = tables.stage_names(dump, tables.messages(dump.read(tables.MESSAGES), tables.MESSAGES))
    (folder / "stages.txt").write_text("s4-names-1\n" + "".join(f"{i}\t{n}\n" for i, n in names.items()), "utf-8", newline="\n")
    return folder


def draw(args):
    with tempfile.TemporaryDirectory() as folder:
        paint(args, list(sprites(args, stage_folder(args, Path(folder) / "stages"))))


def sprites(args, own_stages):
    clang = shutil.which("clang++")
    need(clang, "clang++", "is not on PATH")
    with tempfile.TemporaryDirectory() as folder:
        program = Path(folder) / ("screen.exe" if os.name == "nt" else "screen")
        subprocess.run([clang, "-std=c++20", "-O1", "-I", ROOT / "runtime/ppc", Path(__file__).with_suffix(".cpp"), "-o", program], check=True)
        start = {"title": [], "fighters": ["a", "a"], "practice": ["practice"]}
        done = subprocess.run([program, args.outfits, args.profile or Path(folder) / "legacy", own_stages, *args.tag,
                               "--rotation", args.rotation, *start[args.start], *args.presses],
                              capture_output=True, text=True, encoding="utf-8")
    need(done.returncode == 0, "menus", done.stderr.strip())
    for line in done.stdout.splitlines():
        kind, port, x, y, w, h, name = line.split("\t", 6)
        yield int(kind), int(port), *map(float, (x, y, w, h)), name


@functools.lru_cache(maxsize=None)
def picture(path, view=None):
    data = zipfile.ZipFile(path).read(f"{view}.nut") if view else Path(path).read_bytes()
    image = Image.fromarray(np.rint(textures.picture(data, textures.parse(data, path)[0])).astype(np.uint8))
    return image.crop(image.getbbox()) if not view else image


def paint(args, shown):
    scale = args.width / 1456
    page = Image.new("RGBA", (args.width, round(819 * scale)))
    pen = ImageDraw.Draw(page)
    missing = set()
    for kind, port, x, y, w, h, name in shown:
        box = [round(v * scale) for v in (x, y, w, h)]
        if kind == TEXT:
            size = box[3]
            font = ImageFont.truetype(args.font, size) if args.font else ImageFont.load_default(size)
            while size > 6 and pen.textlength(name, font) > box[2]:
                size -= 1
                font = font.font_variant(size=size)
            pen.text((box[0] + box[2] / 2, box[1] + box[3] / 2), name, "white", font, "mm", stroke_width=max(1, size // 12), stroke_fill="black")
            continue
        if kind == LAYER and not layer(name):        # not drawn yet: a plain box in its place, and its name in the output
            missing.add(name)
            pen.rounded_rectangle((box[0], box[1], box[0] + box[2], box[1] + box[3]), min(16, box[3] // 8), (24, 60, 130), (120, 170, 255), 3)
            if port >= 0:
                pen.text((box[0] + 6, box[1] + 4), f"P{port + 1}", "white", ImageFont.load_default(max(10, min(24, box[3] // 9))))
            continue
        if kind == LAYER:
            image = Image.open(layer(name)).convert("RGBA").resize(box[2:], Image.Resampling.LANCZOS)
        else:
            image = picture(name, "chr_11" if kind == PORTRAIT else None).copy()
            fit = min(box[2] / image.width, box[3] / image.height) if kind == STOCK else max(box[2] / image.width, box[3] / image.height)
            image = image.resize((max(1, round(image.width * fit)), max(1, round(image.height * fit))), Image.Resampling.LANCZOS)
            left, top = (image.width - box[2]) // 2, max(0, (image.height - box[3]) // 2) if kind == STOCK else 0
            image = image.crop((left, top, left + box[2], top + box[3]))
        page.alpha_composite(image, (max(0, box[0]), max(0, box[1])), (max(0, -box[0]), max(0, -box[1])))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    page.convert("RGB").save(args.out)
    if missing:
        print("Layers that do not exist yet: " + ", ".join(sorted(missing)))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--outfits", type=Path, required=True, help="the outfits.txt that recolor.py --all wrote")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--profile", type=Path, help="a Legacy profile folder, to keep what is saved. A temporary one otherwise")
    parser.add_argument("--tag", nargs=2, default=["", ""], metavar=("ONE", "TWO"))
    parser.add_argument("--font", type=Path, help="a TrueType font. The ones in mod/menus/fonts are web fonts")
    parser.add_argument("--from", dest="start", choices=("title", "fighters", "practice"), default="fighters", help="where the presses begin")
    parser.add_argument("--rotation", choices=("off", "same", "random", "round-robin"), default="off",
                        help="stage rotation when continuing from results with A")
    parser.add_argument("--game", type=Path, help="extracted base game, for the stages")
    parser.add_argument("--update", type=Path, help="extracted update")
    parser.add_argument("--width", type=int, default=1456)
    parser.add_argument("presses", nargs="*")
    args = parser.parse_args(argv)
    try:
        for option, path in (("--out", args.out), ("--profile", args.profile)):
            if path is not None:
                # Older Windows Python can leave missing relative paths unresolved.
                target = (Path.cwd() / path).resolve()
                private = ROOT / "private"
                outside = target != ROOT and ROOT not in target.parents
                need(outside or private in target.parents or (option == "--profile" and target == private), option,
                     "inside the repository only private/ is ignored by git")
        need(bool(args.game) == bool(args.update), "--game", "needs --update, and the other way round")
        need(all(not any(c in tag for c in "\t\r\n") for tag in args.tag), "--tag", "use single-line names without tabs")
        draw(args)
    except (Invalid, OSError, subprocess.CalledProcessError) as error:
        print(f"Cannot be used. {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
