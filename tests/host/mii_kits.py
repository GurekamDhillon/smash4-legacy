"""Private Mii package-to-menu check. No boot, rendering or gameplay acceptance.

From checkout root build tests/host/mii_kits.cpp as a single C++20 program
with runtime/ppc on the include path. Pass its path, the US base, the v304
update, and a scratch directory below private/ in that order. Uses one
process at a time. Temporary kit files are removed on exit.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

import verify_layer as layer


def check(condition, why):
    if not condition:
        raise ValueError(why)


def inspect_kit(folder, row, code, slot):
    assets = {}
    for label, filename in (("costume", "costume.zip"), ("portrait", "portrait.zip"), ("stock", "stock.nut")):
        path = folder / filename
        record = row[label]
        check(record["for"] == f"{code}/{slot}", "incorrect catalog binding")
        with path.open("rb") as f:
            check(hashlib.file_digest(f, "sha256").hexdigest() == record["sha256"], "changed file")
        if label == "stock":
            assets[label] = path.read_bytes()
        else:
            with ZipFile(path) as archive:
                names = archive.namelist()
                check(len(names) == len(set(names)), "duplicate bundle entry")
                assets[label] = {key: archive.read(key) for key in names}
    return layer.fingerprints((assets["costume"], assets["portrait"], assets["stock"]))


def run(program, game, update, scratch):
    scratch = scratch.resolve(strict=True)
    check(scratch.is_relative_to(layer.ROOT / "private"), "private scratch required")
    program = program.resolve(strict=True)
    r = layer.recolor
    check(len(r.MIIS) == 3 and layer.outfits.LEAST == 10, "unexpected modular roster")
    with tempfile.TemporaryDirectory(dir=scratch) as temp:
        work = Path(temp)
        fighters = {}
        lines = ["s4-outfits-1"]
        for actor in sorted(r.MIIS):
            name = layer.outfits.NAMES[actor]
            code = r.CODES.get(name, actor)
            check(name in r.roster.planned() and code not in fighters, "invalid modular fighter")
            slots = r.make(game, update, actor, [], work / "review", None, True)
            check(set(slots) == {f"c{i:02}" for i in range(10)}, "missing kit")
            fighters[code] = {"name": name, "outfits": slots}
            seen = [set() for _ in range(2 + len(r.PORTRAITS))]
            for slot, parts in sorted(slots.items()):
                folder = work / "review" / "fighters" / code / slot
                digests = inspect_kit(folder, parts, code, slot)
                for group, digest in zip(seen, digests, strict=True):
                    check(digest not in group, "repeated kit payload within fighter")
                    group.add(digest)
                lines.append(f"{code}\t{name}\t{slot}")
            # Only in this temporary catalog, append one incomplete slot per missing
            # component. The positive manifest above still has exactly ten outfits.
            fighter = work / "review" / "fighters" / code
            files = ("costume.zip", "portrait.zip", "stock.nut")
            for index, missing in enumerate(files, 10):
                negative = fighter / f"c{index}"
                negative.mkdir()
                for filename in files:
                    if filename != missing:
                        shutil.copyfile(fighter / "c00" / filename, negative / filename)
                lines.append(f"{code}\t{name}\t{negative.name}")
        r.roster.manifest(json.dumps(dict(schema="s4-roster-1", sources=r.SOURCES, fighters=fighters)).encode())
        r.publish(work / "outfits.txt", ("\n".join(lines) + "\n").encode())
        result = subprocess.run([program, work], cwd=work, capture_output=True, text=True,
                                timeout=30, stdin=subprocess.DEVNULL,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                                getattr(subprocess, "IDLE_PRIORITY_CLASS", 0))
        expected = "kits=30 confirmed=60 reversed_reloads=60 rejected=120 incomplete_rejected=360 gameplay_accepted=0"
        check(result.returncode == 0 and result.stdout.strip() == expected, "menu integration failed")
        return expected


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("program", "game", "update", "scratch"):
        parser.add_argument(arg, type=Path)
    print(run(**vars(parser.parse_args())))
