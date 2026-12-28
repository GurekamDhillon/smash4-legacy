"""Read a local Legacy overlay once before mounting it. No launch or game writes.

python -B tests/host/verify_layer.py --game BASE --update V304 --overlay LAYER

An aggregate inventory of model headers, textures and tables. Mii kits are
checked separately and cannot stand in for in-game selection or visual review.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools/presentation")]
from launcher import outfit_pack as pack
from dump import Dump
import outfits
import overlay
import recolor
import tables
import textures


def fingerprints(parts):
    model, portraits, stock = parts
    for ext, magic in (("nud", b"NDP3"), ("nut", b"NTWU"), ("vbn", b" NBV")):
        pack.require(model["c/model." + ext].startswith(magic), "Invalid body header")
    for kind in recolor.PORTRAITS:
        pack.require(textures.parse(portraits[kind + ".nut"], kind), "Missing portrait")
    pack.require(textures.parse(stock, "stock"), "Missing stock icon")
    return tuple(hashlib.sha256(data).digest() for data in (model["c/model.nut"],
                 *(portraits[k + ".nut"] for k in recolor.PORTRAITS), stock))


def check_tables(game, update, layer, roster):
    reference = None
    for region in overlay.REGIONS:
        dump = Dump(game, update, layer, region)
        table = dump.read(tables.CHARACTERS)
        if reference is None:
            reference = table
        pack.require(table == reference, "Table differs by region")
        entries = tables.characters(table)
        counts = outfits.outfits(dump.files)
        pack.require(counts.keys() == roster, "Regional fighter list differs")
        for name, (amount, _) in counts.items():
            pack.require(amount >= outfits.LEAST and entries[name][tables.COUNT][2] == amount,
                         "Incomplete or inconsistent costume count")
        del dump
    return len(overlay.REGIONS)


def check(game, update, layer):
    patch = update / "content/patch"
    files, size = pack.inventory(layer / "content")
    names, expected, originals, _ = pack.receipt(layer, files, patch)
    for path, guest, _ in files.values():
        with path.open("rb") as stream:
            pack.require(hashlib.file_digest(stream, "sha256").hexdigest() == expected[guest],
                         "Overlay digest mismatch")
    models = pack.validate_packages(names, patch)
    recipes = recolor.recipes()
    regular = set(outfits.NAMES) - set(recolor.MIIS)
    pack.require(len(regular) == 55 and len(recolor.MIIS) == 3 and models == len(recipes) == 54,
                 "Incomplete roster")
    regions = check_tables(game, update, layer, regular)
    dump = Dump(game, update, layer)
    categories = ("model", *recolor.PORTRAITS, "stock")
    shared = {field: 0 for field in categories}
    new = native = kits = 0
    for name in sorted(outfits.NAMES):
        fighter = recolor.Fighter(dump, name)
        mii = name in recolor.MIIS
        distinct = [set() for _ in categories]
        for slot in range(outfits.LEAST):
            values = fingerprints(fighter.mii(slot) if mii else fighter.own(slot))
            for digest, seen in zip(values, distinct):
                seen.add(digest)
            if mii:
                kits += 1
            elif name in recipes and slot >= recolor.FIRST:
                new += 1
            else:
                native += 1
            fighter.read.cache_clear()
        for field, seen in zip(categories, distinct):
            shared[field] += outfits.LEAST - len(seen)
        del fighter
    pack.require((native, new, kits) == (442, 108, 30), "Unexpected slot coverage")
    return dict(files=len(names), replaced=len(originals), projected_bytes=size,
                regions=regions, non_mii_fighters=len(regular), overlay_fighters=models,
                first_ten_native=native, first_ten_added=new, mii_sources=kits,
                duplicate_payloads_within_fighters=shared,
                scope="offline-first-ten", live_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("game", "update", "overlay"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(check(args.game, args.update, args.overlay), sort_keys=True))
    except (KeyError, ValueError, OSError, IndexError) as error:
        sys.exit(f"Layer review failed: {error}")
