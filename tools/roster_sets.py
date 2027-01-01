"""Compare private roster slots with an existing packed Legacy outfit layer.

python -B tools/roster_sets.py private/roster.json LAYER
Add --game BASE --update UPDATE for a serial, expensive offline comparison.
With those paths, --packages-only stops after checking the installed update,
package bytes, patch list and regional character tables.
Without both paths this checks the plan, filenames and sizes only. No launches,
extraction, writes, selection claims, Mii CSS extensions or checklist credit.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import sys

import hero_roster as roster
from roster_reconcile import read, unique

sys.path.insert(0, str(roster.ROOT))
from launcher import outfit_pack as pack

require = pack.require
MIIS = {"miifighter", "miigunner", "miiswordsman"}


def plan(source, recipes):
    """Each tuple is an exact fighter, zero-based destination, class and donor."""
    names = roster.outfits.NAMES
    rows = source["fighters"]
    by_name = {row["name"]: row for row in rows}
    require(source["accepted"] is False and len(rows) == len(names) == len(by_name) == 58
            and by_name.keys() == set(names.values()), "Unexpected source roster")
    require(recipes.keys() == names.keys() - MIIS - {"littlemac"}, "Wrong overlay roster")
    result = []
    for actor, label in names.items():
        row = by_name[label]
        mii = actor in MIIS
        count = 1 if mii else 8 if actor in recipes else 16
        slots = [] if mii else list(range(count))
        bodies = row["body_indices"]
        require(row["modular"] is mii and row["modular_sources"] is mii
                and row["dlc"] is (actor in roster.DLC) and not row["source_findings"]
                and type(row["stock_css_slots"]) is int and row["stock_css_slots"] == count
                and row["native_source_sets"] == slots
                and type(row["additional_sets_needed"]) is int
                and row["additional_sets_needed"] == max(0, 10 - len(slots))
                and all(type(n) is int for n in row["native_source_sets"] + bodies)
                and len(bodies) == len(set(bodies))
                and set(range(10) if mii else slots) <= set(bodies), "Stock slot mismatch")
        if actor in recipes:
            require(len(recipes[actor]) == 2, "Missing recipe")
        for slot in range(10):
            if mii:
                kind, donor = "kit_source", slot
            elif slot in slots:
                kind, donor = "native", slot
            else:
                kind, donor = "overlay", recipes[actor][slot - 8]["from"]
                require(type(donor) is int and donor in slots, "Invalid donor")
            result.append((actor, slot, kind, donor))
    return result


def packages(rows, manifest, sizes):
    require(manifest.keys() == {"schema", "profile", "files", "over"}
            and manifest["schema"] == "s4-overlay-1" and manifest["profile"] == "legacy"
            and pack.METADATA <= manifest["over"].keys() <= sizes.keys()
            and all(re.fullmatch("[a-f0-9]{64}", digest) for digest in manifest["over"].values())
            and manifest["files"].keys() == sizes.keys() and pack.METADATA <= sizes.keys(),
            "Overlay inventory mismatch")
    expected = {f"data/fighter/{actor}/model/body/c{slot:02}/packed"
                for actor, slot, kind, _ in rows if kind == "overlay"}
    bodies = {k for k in sizes if "/model/body/c" in k}
    require(len(expected) == 108 and bodies == expected, "Overlay body slot mismatch")
    for key, item in manifest["files"].items():
        require(item.keys() == {"size", "sha256"} and type(item["size"]) is int and item["size"] == sizes[key] > 0
                and re.fullmatch("[a-f0-9]{64}", item["sha256"]), "Size or digest format mismatch")
    require(len({manifest["files"][k]["sha256"] for k in bodies}) == len(bodies),
            "Repeated overlay body package")


def record(seen, observed, reference, digests):
    require(observed == reference, "Outfit differs from the expected slot or donor")
    require(len(seen) == len(digests) == 6, "Incomplete payload fingerprints")
    for group, digest in zip(seen, digests):
        require(digest not in group, "Repeated payload within a fighter")
        group.add(digest)


def verify_packages(files, hashes):
    require({guest for _, guest, _ in files.values()} == hashes.keys(), "Wrong package list")
    for path, guest, before in files.values():
        with path.open("rb") as stream:
            def unchanged():
                # On Windows path stat and descriptor stat can report different ctimes.
                current = os.fstat(stream.fileno())
                return (os.path.samestat(before, current) and current.st_size == before.st_size
                        and current.st_mtime_ns == before.st_mtime_ns)
            require(unchanged() and hashlib.file_digest(stream, "sha256").hexdigest() == hashes[guest]
                    and unchanged(), "Package digest mismatch")
    require(all(pack.unchanged(before, pack.plain(path, folder=False))
                for path, _, before in files.values()), "Package changed during verification")


def stable_layer(layer, files, receipt):
    pack.plain(layer, folder=True)
    pack.plain(layer / "content", folder=True)
    current, _ = pack.inventory(layer / "content")
    require(current.keys() == files.keys() and all(
        current[k][:2] == item[:2] and pack.unchanged(item[2], current[k][2])
        for k, item in files.items()), "Layer changed during verification")
    require(pack.unchanged(receipt, pack.plain(layer / "overlay.json", folder=False)),
            "Overlay receipt changed during verification")


def stable_update(patch, names, before):
    after = pack.originals(patch, names)
    require(before.keys() == after.keys() and all(pack.unchanged(s, after[n]) for n, s in before.items()),
            "Update changed during verification")


def compare(game, update, layer, files, rows, recipes, *, packages_only):
    import base_readiness as ready
    sys.path.insert(0, str(roster.ROOT / "tests/host"))
    import verify_layer as verify
    from verify_layer import Dump, recolor, tables

    for path, kind, version in ((game, "base", 16), (update, "update", 304)):
        require(ready._title(path) == (ready.TITLE_IDS[kind], version), "Wrong US source")
    patch = update / "content/patch"
    names, hashes, originals, _ = pack.receipt(layer, files, patch)
    verify_packages(files, hashes)
    require(pack.validate_packages(names, patch) == len(recipes), "Package count mismatch")
    require(recipes == recolor.recipes() and MIIS == set(recolor.MIIS), "Recipe mismatch")
    regular = roster.outfits.NAMES.keys() - MIIS
    require(verify.check_tables(game, update, layer, regular) == 4, "Missing regional tables")
    for region in verify.overlay.REGIONS:
        original = Dump(game, update, region=region).read(tables.CHARACTERS)
        entries = tables.characters(original)
        require(all(entries[k][tables.COUNT][2] == (1 if k in MIIS else 8 if k in recipes else 16)
                    for k in roster.outfits.NAMES), "Wrong source table")
        actual = Dump(game, update, layer, region).read(tables.CHARACTERS)
        require(actual == tables.with_new_slots(original, recipes), "Changed names, voices or counts")

    if packages_only:
        stable_update(patch, names, originals)
        return
    stock = Dump(game, update)
    mounted = Dump(game, update, layer)
    for actor in roster.outfits.NAMES:
        src = recolor.Fighter(stock, actor)
        dst = recolor.Fighter(mounted, actor)
        seen = [set() for _ in range(6)]
        for owner, slot, kind, donor in rows:
            if owner != actor:
                continue
            if kind == "overlay":
                recipe = recipes[actor][slot - 8]
                expected = (src.costume(recipe, slot), src.portraits(recipe, slot),
                            src.picture("stock_90", recipe, slot))
            elif kind == "native":
                expected = src.own(donor)
            else:
                # The game has one shared Mii picture. The kit builder
                # simulates the other portraits and icons in memory.
                expected = src.mii(donor)
            actual = dst.mii(slot) if kind == "kit_source" else dst.own(slot)
            record(seen, actual, expected, verify.fingerprints(actual))
            del actual, expected
            src.read.cache_clear()
            dst.read.cache_clear()
    stable_update(patch, names, originals)


def check(source, layer, game=None, update=None, *, packages_only=False):
    require((game is None) == (update is None), "Supply both source paths")
    require(not packages_only or game is not None, "Package verification needs both source paths")
    recipes = json.loads((roster.ROOT / "tools/presentation/recolors.json").read_text("utf-8"),
                         object_pairs_hook=unique)
    rows = plan(source, recipes)
    pack.plain(layer, folder=True)
    pack.plain(layer / "content", folder=True)
    path = layer / "overlay.json"
    receipt = pack.plain(path, folder=False)
    require(receipt.st_size <= 16 << 20, "Oversized manifest")
    manifest = json.loads(path.read_text("utf-8"), object_pairs_hook=unique)
    files, _ = pack.inventory(layer / "content")
    sizes = {guest.removeprefix("patch/"): info.st_size for _, guest, info in files.values()}
    packages(rows, manifest, sizes)
    scope = "inventory-only"
    if game is not None:
        compare(game, update, layer, files, rows, recipes, packages_only=packages_only)
        scope = ("packages-and-regional-tables" if packages_only
                 else "offline-common-payloads-and-regional-tables")
    stable_layer(layer, files, receipt)
    full = game is not None and not packages_only
    return dict(scope=scope, checked_regions=4 if game else 0,
                plan=Counter(kind for _, _, kind, _ in rows), files=len(files),
                compared_slots=len(rows) if full else 0,
                compared_non_mii_sets=sum(kind != "kit_source" for _, _, kind, _ in rows) if full else 0,
                compared_mii_kit_sources=sum(kind == "kit_source" for _, _, kind, _ in rows) if full else 0,
                mii_new_css_slots=0 if game else None,
                live_accepted=False, accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("roster", type=Path)
    parser.add_argument("layer", type=Path)
    parser.add_argument("--game", type=Path)
    parser.add_argument("--update", type=Path)
    parser.add_argument("--packages-only", action="store_true")
    args = parser.parse_args()
    try:
        print(json.dumps(check(read(args.roster), args.layer, args.game, args.update,
                               packages_only=args.packages_only), sort_keys=True))
    except (OSError, ValueError, KeyError, IndexError, TypeError, AttributeError) as error:
        sys.exit(f"Outfit audit failed: {error}")
