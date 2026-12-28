"""Export the exact geometry of every stage of the player's own Smash 4 dump, and check an alternate against its stage.

    python tools/presentation/stages.py --game "<game folder>" --update "<update folder>" --out private/review
    python tools/presentation/stages.py --game "<game folder>" --update "<update folder>" --stage melee/BattleField_f --alternate <folder>

Without --out it only checks that everything can be read. Exit 0 means it worked, or that the alternate is identical,
1 that it is not, 2 an input that cannot be used. What it writes is made from the game: keep it in private/.
See docs/presentation/DUMP.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from pathlib import Path
import re
import stat
import sys
import zlib

import level
from dump import Dump, Invalid, need

ROOT = Path(__file__).resolve().parents[2]
HEADER = "s4-geometry-1"
FILES = {"collision": ("collision", "ledges", "spawns"), "camera": ("camera",), "blast": ("blast",)}
SIDES = ("left", "right", "top", "bottom")
STAGE = re.compile(r"stage/((?:melee|end)/[^/]+)/param/[^/]+\.lvd")
MOTION = (".vbn", ".omo")       # bones and animation. They move the collision that hangs on a model
SETTINGS = re.compile(r"(?!light)[^/]+\.bin")
PORTS = 2  # runtime/driver/driver.h


def checked_id(name):
    """Use the same portable identifiers as tests/release/audit.py."""
    need(re.fullmatch(r"[A-Za-z0-9_-]{1,48}", name) and
         not re.fullmatch(r"con|prn|aux|nul|com[0-9]|lpt[0-9]", name, re.I), name, "invalid export ID")
    return name


def plain(path, folder, *, optional=False):
    try:
        info = path.lstat()
    except FileNotFoundError:
        if optional:
            return
        raise
    valid = stat.S_ISDIR if folder else stat.S_ISREG
    need(valid(info.st_mode) and not (getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT),
         path.name, "expected a regular path without links")
    if optional and not folder:
        need(info.st_nlink == 1, path.name, "linked output")


def stages(dump):
    """melee/ holds the normal stages, end/ their Omega forms."""
    return sorted({m[1] for path in dump.files if (m := STAGE.fullmatch(path))})


def geometry(names, read, where):
    """{part: [(name, bits)]} from the paths inside one stage folder and a way to read them."""
    parts = {part: [] for group in FILES.values() for part in group}

    def put(part, name, values, labels=None):
        for i, bits in enumerate(values):
            parts[part].append((f"{name} {labels[i] if labels else i}", bits))

    levels = sorted(n for n in names if n.startswith("param/") and n.endswith(".lvd"))
    need(levels, where, "no level file")
    models = set()
    for number, name in enumerate(levels):
        one = level.read(read(name), f"{where}/{name}")
        # Count objects before flattening. One spawn includes several placement words.
        # Five stages of the game have further files without collision, such as the enemies of Final Destination. Nobody
        # stands on those, so they may lack the rest too. They are compared like any other.
        need(one["collisions"] or number, name, "missing collisions in the first form")
        if one["collisions"]:
            for key in ("starts", "respawns"):
                need(len(one[key]) >= PORTS, name, f"too few {key}")
            for key in ("camera", "blast"):
                need(one[key], name, f"missing {key} in this form")
        models.update(one["models"])
        put("collision", f"{number} pieces", [len(one["collisions"])])
        put("collision", f"{number} rest", [one["rest"]])
        put("ledges", f"{number} count", [sum(len(c["ledges"]) for c in one["collisions"])])
        for i, piece in enumerate(one["collisions"]):
            at = f"{number} piece {i}"
            put("collision", f"{at} flags", [piece["flags"]])
            put("collision", f"{at} placed", piece["placed"])
            for part, key in (("collision", "vertices"), ("collision", "normals"), ("collision", "surfaces"),
                              ("collision", "groups"), ("ledges", "ledges")):
                put(part, f"{at} {key}", [len(piece[key])], ["count"])
                for j, values in enumerate(piece[key]):
                    put(part, f"{at} {key} {j}", values)
        for key in ("starts", "respawns"):
            for i, values in enumerate(one[key]):
                put("spawns", f"{number} {key} {i}", values)
        for part in ("camera", "blast"):
            for i, values in enumerate(one[part]):
                put("collision", f"{number} {part} {i} placed", values[:-4])
                put(part, f"{number} {i}", values[-4:], SIDES)
    # What moves these, or changes them during a match, is not in the level files.
    for model in sorted(models):
        moving = sorted(n for n in names if n.startswith((f"model/{model}/", f"animation/{model}/")) and n.endswith(MOTION))
        put("collision", f"motion {model}", [len(moving)], ["count"])
        for name in moving:
            put("collision", f"motion {name}", [zlib.crc32(read(name))], ["checksum"])
    for name in sorted(n for n in names if n.startswith("param/") and SETTINGS.fullmatch(n[6:])):
        put("collision", f"settings {name[6:]}", [zlib.crc32(read(name))], ["checksum"])
    for part, fields in parts.items():
        need(fields, where, "no " + part)
    return parts


def difference(legal, other):
    """The first value that is not identical, as presentation::difference in stages.h. Empty if there is none."""
    for part, fields in legal.items():
        for a, b in zip(fields, other[part]):
            if a != b:
                return f"{part} {a[0]}"
        if len(fields) != len(other[part]):
            return f"{part} {max(fields, other[part], key=len)[min(len(fields), len(other[part]))][0]}"
    return ""


def legal(dump, stage):
    start = f"stage/{stage}/"
    names = {path[len(start):] for path in dump.files if path.startswith(start) and not path.endswith("/")}
    need(names, stage, "no such stage")
    return names, lambda name: dump.read(start + name)


def alternate(dump, stage, folder):
    """The stage with the files of this folder in place of its own, which is how an update replaces them."""
    plain(folder, True)
    names, read = legal(dump, stage)
    own = {}
    for path in folder.rglob("*"):
        plain(path, path.is_dir())
        if path.is_file():
            own[path.relative_to(folder).as_posix()] = path
    need(own, folder, "no files")
    known = {name.split("/")[0] for name in names}
    need(all("/" in name and name.split("/")[0] in known for name in own), folder, "not laid out like the stage folder")
    originals = {n.casefold(): n for n in names}
    need(len({n.casefold() for n in own}) == len(own), folder, "ambiguous alternate paths")
    for name in own:
        need(originals.get(name.casefold(), name) == name, name, "case differs from original")
        if name.startswith("param/"):
            need(name.count("/") == 1 and name.endswith((".lvd", ".bin")), name, "unknown parameter override")
        elif name.startswith(("model/", "animation/")):
            need(name.count("/") >= 2, name, "expected a model folder")
    return names | own.keys(), lambda name: own[name].read_bytes() if name in own else read(name)


def write(folder, parts):
    folder.mkdir(parents=True, exist_ok=True)
    for file, group in FILES.items():
        lines = [HEADER] + [f"{bits:08x} {part} {name}" for part in group for name, bits in parts[part]]
        (folder / f"{file}.txt").write_text("\n".join(lines) + "\n", "utf-8", newline="\n")


def stage_id(stage):
    need(re.fullmatch(r"(?:melee|end)/[^/]+", stage), stage, "invalid stage")
    kind, name = stage.split("/")
    return checked_id(name if kind == "melee" else name + "-omega")


def destinations(out, looks):
    """Preflight every destination before writing even the first legal file."""
    for stage, look in looks:
        folder = out / "stages" / stage / look
        for path in (out / "stages", folder.parent, folder):
            plain(path, True, optional=True)
        for file in FILES:
            plain(folder / f"{file}.txt", False, optional=True)
    return [(out / "stages" / stage / look, parts) for (stage, look), parts in looks.items()]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--game", type=Path, required=True, help="extracted base game")
    parser.add_argument("--update", type=Path, required=True, help="extracted update")
    parser.add_argument("--out", type=Path, help="write stages/<stage>/<look>/ here")
    parser.add_argument("--stage", help="only this one, such as melee/BattleField_f")
    parser.add_argument("--alternate", type=Path, help="folder with the changed files of one look, laid out like the stage's")
    parser.add_argument("--details", action="store_true", help="name what differs. Keep that output private")
    args = parser.parse_args(argv)
    try:
        need(bool(args.stage) or not args.alternate, "--alternate", "needs --stage")
        if args.out:
            out, private = args.out.resolve(), ROOT / "private"
            need(not out.is_relative_to(ROOT) or out.is_relative_to(private), "--out", "inside the repository only private/ is ignored by git")
        dump = Dump(args.game, args.update)
        todo = [args.stage] if args.stage else stages(dump)
        need(todo, "resource", "no stages")
        need(len({stage_id(stage).casefold() for stage in todo}) == len(todo), "resource", "duplicate stage ID")
        found = {stage: geometry(*legal(dump, stage), stage) for stage in todo}
        looks = {(stage_id(stage), "legal"): parts for stage, parts in found.items()}
        differs = ""
        if args.alternate:
            need(checked_id(args.alternate.name).casefold() != "legal", args.alternate.name, "reserved alternate ID")
            other = geometry(*alternate(dump, args.stage, args.alternate), args.alternate.name)
            looks[stage_id(args.stage), args.alternate.name] = other
            differs = difference(found[args.stage], other)
        if args.out:
            for folder, parts in destinations(out, looks):
                write(folder, parts)
    except (Invalid, OSError) as error:
        print(f"Cannot be used. {error}" if args.details else "Cannot be used. Run again with --details.", file=sys.stderr)
        return 2
    values = sum(len(fields) for parts in found.values() for fields in parts.values())
    print(f"{len(found)} stages read, {values} values.")
    if args.alternate:
        print("The alternate is identical." if not differs else
              "The alternate is NOT identical" + (f": {differs}" if args.details else "."))
    return 1 if differs else 0


if __name__ == "__main__":
    sys.exit(main())
