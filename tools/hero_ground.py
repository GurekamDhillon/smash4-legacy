"""Read-only ground action source audit, with no export of assets or timing values.

python -B tools/hero_ground.py --game BASE --update UPDATE
Checks exact labels only. A gap may be a variant, article or shared action.
Positive field 2 and a bounded script do not establish in-game timing.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import zlib

import hero_moves as moves

# Use the full animation namespace. Do not infer e.g. attacks3 from attacks3s.
GROUPS = {
    "c00": ("attack11", "attackdash"),
    "c02": ("attackhi3", "attacklw3"),
    "c04": ("attackhi4", "attacklw4"),
    "e00": ("catch", "catchdash", "catchturn", "catchattack"),
    "e01": ("throwf", "throwb", "throwhi", "throwlw"),
    "f03": ("downattacku",),
    "f04": ("downattackd",),
    "g02": ("cliffattackquick",),
    "g03": ("slipattack",),
}
ACTIONS = {label: group for group, labels in GROUPS.items() for label in labels}
DASH_PAIR = ("attackdash", "attackhi4")
# Separately count other exact actor-specific labels. Never substitute a rapid
# jab for a first jab or collapse distinct weak and strong attacks.
VARIANTS = {
    "metaknight": {"attack100": "c00"},
    "ryu": {"attack11s": "c00", "attack11w": "c00", "attackhi3s": "c02",
            "attackhi3w": "c02", "attacklw3s": "c02", "attacklw3w": "c02"},
    "rockman": {"attacks3fast": "c02", "attacks3middle": "c02", "attacks3slow": "c02"},
}


def action(actor, label, group, ids, params, names, commands):
    key = zlib.crc32(label.encode("ascii"))
    if ids.count(key) != 1:
        return "ambiguous_motion" if key in ids else "no_exact_motion"
    expected = f"fit{actor}bodymain{group}{label}.omo".encode("ascii")
    if names.get(expected) != [True]:
        return "unresolved_animation"
    if key not in commands:
        return "no_body_script"
    # probe also looks for aerial-only flags. Here only its boundary checks apply.
    moves.probe(commands[key])
    index = ids.index(key)
    field, = struct.unpack_from("b", params, 14 + 12*index + 4)
    return "positive_field_2" if field > 0 else "review_field_2"


def fighter(dump, actor):
    def read(path):
        _, stored, size, _ = dump.files[path]
        moves.need(0 < stored <= 24 << 20 and 0 < size <= 24 << 20, "bad resource length")
        return dump.read(path)

    body = f"fighter/{actor}/script/animcmd/body/"
    binary = read(body + "motion.mtable")
    params = read(f"param/fighter/fighter_param_vl_{actor}.bin")
    moves.need(moves.roster.aligned_params(params, binary), "unaligned parameters")
    ids = [value for value, in struct.iter_unpack(">I", binary)]
    names = moves.animation_names(read(f"fighter/{actor}/motion/body/main.pac"))
    commands = moves.scripts(read(body + "game.bin"))
    def check(labels):
        return {label: action(actor, label, group, ids, params, names, commands)
                for label, group in labels.items()}

    return check(ACTIONS), check(VARIANTS.get(actor, {}))


def summarize(rows):
    counts = {label: Counter(row[label] for row, _ in rows) for label in ACTIONS}
    total = sum(counts.values(), Counter())
    return dict(fighters=len(rows), probes=len(rows)*len(ACTIONS),
                linked=total["positive_field_2"] + total["review_field_2"],
                dash_and_up_smash_positive=sum(all(row[k] == "positive_field_2" for k in DASH_PAIR)
                                               for row, _ in rows),
                separate_variants=Counter(result for _, extra in rows for result in extra.values()),
                totals=total, actions=counts, gameplay_accepted=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--update", required=True, type=Path)
    args = parser.parse_args()
    try:
        moves.roster.course()
        dump = moves.roster.Dump(args.game, args.update)
        rows = [fighter(dump, actor) for actor in moves.roster.outfits.NAMES]
    except (ValueError, KeyError, OSError, struct.error):
        raise SystemExit("Ground action audit incomplete. Check source files and update.") from None
    print(json.dumps(summarize(rows), sort_keys=True))


if __name__ == "__main__":
    main()
