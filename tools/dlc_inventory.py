"""Read-only US v304/v96 DLC inventory. No title execution or export.

python -B tools/dlc_inventory.py --game "title parent" --probe-base-files "folder containing ls"

The update contains the shop and UI tables. The extracted add-on contains
numbered marker directories. Match those independently, without assuming each
directory represents one fighter or stage. The report omits local names,
member IDs and file contents. Success covers the source inventory only.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path
import re
import struct
import sys
import xml.etree.ElementTree as ET

import base_readiness as base
import hero_roster as roster

SHOP = "param/eshop/dlc_param_f.bin"
STAGES = "param/ui/ui_stage_db.bin"
TABLES = (SHOP, roster.css.CHARACTERS, STAGES)


class Invalid(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise Invalid(message)


def title(parent, kind, version):
    target = base.TITLE_IDS[kind]
    candidates = [(p, info) for p in parent.iterdir() if base._plain(p, True)
                  and (info := base._title(p)) and info[0][:8] == target[:8]]
    require(len(candidates) == 1 and candidates[0][1] == (target, version),
            "Expected one supported US " + kind + " title")
    root = candidates[0][0]
    require(base._has(root, "meta/meta.xml"), "Missing title metadata")
    with (root / "meta/meta.xml").open("rb") as stream:
        data = stream.read(65537)
    require(len(data) <= 65536 and b"<!" not in data and b"\0" not in data, "Invalid metadata")
    menu = ET.fromstring(data)
    # The update's menu metadata names its parent, while code/app.xml
    # identifies the update. The add-on metadata names the add-on itself.
    expected = base.TITLE_IDS["base"] if kind == "update" else target
    for key, value in (("title_id", expected), ("region", "00000002"), ("title_version", str(version))):
        fields = menu.findall(key)
        require(menu.tag == "menu" and len(fields) == 1 and not len(fields[0])
                and (fields[0].text or "").upper() == value, "Inconsistent US metadata")
    return root


def markers(root):
    require(base._has(root, "content/"), "Missing add-on content")
    found = set()
    for folder in (root / "content").iterdir():
        require(re.fullmatch("[0-9a-fA-F]{4}", folder.name) and base._plain(folder, True),
                "Unexpected add-on entry")
        key = int(folder.name, 16)
        require(key not in found and [p.name for p in folder.iterdir()] == ["dummy_content.txt"]
                and base._has(folder, "dummy_content.txt"), "Ambiguous or missing marker")
        with (folder / "dummy_content.txt").open("rb") as f:
            require(0 < len(f.read(4097)) <= 4096, "Unexpected marker size")
        found.add(key)
    return found


def links(data):
    values = roster.css.values(data, SHOP)
    pos, groups = 0, []
    # The supported catalog has seven groups of (entry, marker) pairs.
    # Other groups also reference shared markers. Check their shape but
    # do not label their contents as additional fighters or stages.
    for size, form in zip((7, 8, 43, 81, 54, 18, 27), (">b", ">b", ">h", ">h", ">i", ">h", ">h")):
        require(pos < len(values) and values[pos][1:] == ("group", size), "Unsupported shop table")
        pos += 1
        group = []
        for _ in range(size):
            require(pos + 1 < len(values) and values[pos][1] == form and values[pos+1][1] == ">h",
                    "Invalid shop pair")
            group.append((values[pos][2], values[pos+1][2]))
            pos += 2
        groups.append(group)
    require(pos == len(values), "Unexpected shop rows")
    return groups


def flagged(data, name, width, count, flag):
    fields = roster.css.values(data, name)
    require(len(fields) == 1 + width * count and fields[0][1:] == ("group", count),
            "Unsupported UI layout")
    rows = {}
    for i in range(1, len(fields), width):
        _, kind, key = fields[i]
        _, form, value = fields[i+flag]
        require(kind == ">I" and key not in rows and form == ">b" and value in (0, 1),
                "Ambiguous UI flags")
        rows[key] = value
    return {k for k, v in rows.items() if v}


def reconcile(found, shop, fighters, stages):
    groups = links(shop)
    ids = flagged(fighters, TABLES[1], roster.css.WIDTH, 82, 10)
    expected = {i for i, name in enumerate(roster.css.FIGHTERS, 1) if name in roster.DLC}
    require(ids == expected, "Fighter flags disagree with roster")
    stage_ids = flagged(stages, STAGES, 25, 78, 3)
    packs = []
    for rows, ui in zip(groups[:2], (ids, stage_ids)):
        keys, slots = map(set, zip(*rows))
        require(keys == ui and len(keys) == len(slots) == len(rows), "Catalog and UI disagree")
        packs.append(slots)
    referenced = {slot for rows in groups for _, slot in rows}
    require(referenced <= found, "Referenced marker missing")
    require(found == set(range(0x10, 0x8b)), "Incomplete or unsupported v96 marker set")
    # Use one-based positions within each shop category so an operator can
    # identify every linked pack without exporting the private table keys.
    positions = [{slot: index for index, (_, slot) in enumerate(rows, 1)}
                 for rows in groups[:2]]
    available = [{"fighter_row": positions[0].get(slot), "stage_row": positions[1].get(slot)}
                 for slot in sorted(packs[0] | packs[1])]
    return {"fighter_rows": len(ids), "stage_rows": len(stage_ids),
            "available_by_shop_row": available,
            "shared_fighter_stage_markers": len(packs[0] & packs[1]),
            "distinct_fighter_stage_markers": len(packs[0] | packs[1]),
            "markers": len(found), "shop_referenced_markers": len(referenced)}


def inventory(parent, archives):
    update = title(parent, "update", 304)
    addon = title(parent, "dlc", 96)
    found = markers(addon)
    dump = roster.Dump(archives, update)
    for name in TABLES:
        require(name in dump.files and dump.package(name)[0].is_relative_to(update),
                "Expected table from update")
    return dict(region="US", update=304, dlc=96, **reconcile(found, *(dump.read(k) for k in TABLES)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--probe-base-files", required=True, type=Path)
    args = parser.parse_args()
    try:
        report = inventory(args.game, args.probe_base_files)
    except Invalid as error:
        report = {"error": str(error)}
    except (OSError, LookupError, ValueError, ET.ParseError, struct.error, OverflowError):
        report = {"error": "Unreadable metadata, archive or table"}
    ok = "error" not in report
    print(json.dumps(dict(report, inventory_complete=ok, runtime_verified=False,
                          scope="Source catalog and marker presence only. No base, entitlement or load check.")))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
