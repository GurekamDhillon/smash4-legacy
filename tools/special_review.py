"""Check supporting sources for unresolved special families. Counts only.

python -B tools/special_review.py --game BASE --update UPDATE --report private/specials95.json

Use the private report from hero_specials.py --report. Exit 0 means the
reported scope and audit agree. No approval, motion selection or inferred
weapon invocation. Effect, expression and sound scripts are separate evidence.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import sys
import zlib

import hero_specials as special
from hero_specials import crc, need, probe, roster, scripts
import roster_reconcile as inventory


def corroborate(key, bins):
    """Require valid command boundaries in each independently named directory."""
    result = set()
    for channel, commands in bins.items():
        if key in commands:
            probe(commands[key])
            result.add(channel)
    return result


def duplicate(key, ids, params, bins):
    """Compare every tagged field of this key. Never return a row index."""
    rows = [params[13+12*i:25+12*i] for i, k in enumerate(ids) if k == key]
    need(len(rows) > 1 and all(len(row) == 12 and row[::2] == bytes([2])*6 for row in rows),
         "invalid motion records")
    channels = corroborate(key, bins)
    need("game" in channels, "missing body game script")
    if len(set(rows)) != 1:
        return "conflicting_fields"
    if {"effect", "sound", "expression"} <= channels:
        return "equal_fields_all_channels"
    return "equal_fields_partial_channels"


def weapon(actor, label, read, files):
    article = special.ARTICLES.get((actor, label))
    need(article and special.article_link(actor, article, label, read), "missing weapon evidence")
    root = f"fighter/{actor}/script/animcmd/weapon/{article}/"
    bins = {c: scripts(read(root+c+".bin")) for c in ("sound", "effect") if root+c+".bin" in files}
    return corroborate(crc(label), bins)


def verify_family(actor, labels, row, ids, params, bins, read):
    need(dict(Counter(labels.values())) == row["labels"], "family labels changed")
    reason = None if "linked" in labels.values() else special.unresolved(
        actor, labels, ids, params, bins["game"], read)
    need(reason == row["reason"], "family cause changed")
    return reason


def audit(dump, report):
    totals = inventory.families(report, len(roster.outfits.NAMES))
    flagged = inventory.slot_gaps(report, roster.course())

    def read(path):
        _, stored, full, _ = dump.files[path]
        need(0 < stored <= 24 << 20 and 0 < full <= 24 << 20, "invalid size")
        return dump.read(path)

    duplicate_states, cues, articles = Counter(), Counter(), Counter()
    checked = 0
    for actor, row in report["by_slot"].items():
        if row["check"] not in flagged:
            continue
        root = f"fighter/{actor}/"
        body = root + "script/animcmd/body/"
        table = read(body+"motion.mtable")
        params = read("param/fighter/fighter_param_vl_"+actor+".bin")
        need(roster.aligned_params(params, table), "motion table length")
        ids = [k for k, in struct.iter_unpack(">I", table)]
        bins = {c: scripts(read(body+c+".bin")) for c in ("game", "sound", "effect", "expression")}
        names = special.animation_names(read(root+"motion/body/main.pac"))
        families, _, _ = special.inventory(actor, names, ids, bins["game"])
        for family, labels in families.items():
            why = verify_family(actor, labels, row["families"][family], ids, params, bins, read)
            if not why:
                continue
            checked += 1
            if why.startswith("duplicate_motion_with_script"):
                states = [duplicate(crc(label), ids, params, bins) for label, status in labels.items()
                          if status == "duplicate_motion" and crc(label) in bins["game"]]
                need(states and ("conflicting_fields" in states) == why.endswith("different_fields"),
                     "parameter disagreement")
                duplicate_states[states[0] if len(states) == 1 else "multiple_scripted_labels"] += 1
            elif why == "motion_without_body_script":
                # Count the strongest single label. Never combine cues across sibling animations.
                cues[max(len(corroborate(crc(label), bins)) for label, status in labels.items()
                         if status == "no_body_script")] += 1
            elif why == "separate_weapon_link":
                candidates = [label for label, status in labels.items()
                              if status == "no_body_script" and (actor, label) in special.ARTICLES]
                need(len(candidates) == 1, "ambiguous weapon evidence")
                channels = weapon(actor, candidates[0], read, dump.files)
                articles["with_sound"] += int("sound" in channels)
                articles["with_effect"] += int("effect" in channels)
                articles["checked"] += 1
    need(checked == totals["unresolved"], "review scope changed")
    return dict(slots_checked=len(flagged), families_checked=checked, duplicate_families=duplicate_states,
                motion_only_by_auxiliary_count=cues, separate_weapon_families=articles,
                motion_indices_selected=0, gameplay_accepted=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("game", "update", "report"):
        parser.add_argument("--"+name, type=Path, required=True)
    args = parser.parse_args()
    try:
        result = audit(roster.Dump(args.game, args.update), inventory.read(args.report))
    except (OSError, TypeError, ValueError, AttributeError, KeyError, IndexError, struct.error, zlib.error):
        print("Special review unavailable or inconsistent.", file=sys.stderr)
        return 2
    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
