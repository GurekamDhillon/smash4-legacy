"""Compare signed fields and script gaps in a local US v16 and v304 installation.

python -B tools/ground_revision.py --game BASE --update UPDATE
Aggregate diagnostics only. Commands, cues and articles cannot establish
runtime dispatch, the first actionable tick, or a fighter's collision state.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import zlib

import aerial_revision as revisions
import hero_ground as ground
from hero_moves import need, roster, scripts, signature


def fields(ids, params, label):
    """All matches, in table order. Do not select one row on a collision."""
    key = zlib.crc32(label.encode("ascii"))
    return [struct.unpack("6b", params[14+12*i:26+12*i:2]) for i, k in enumerate(ids) if k == key]


def resource(view, path, *, patch=False):
    _, stored, full, _ = view.files[path]
    need(0 < stored <= 24 << 20 and 0 < full <= 24 << 20, "bad source size")
    if patch:
        need(view.package(path)[0].is_relative_to(view.patch), "update fell back to original")
    return view.read(path)


def bodies(view, actor, *, patch=False):
    folder = f"fighter/{actor}/script/animcmd/body/"
    def read(path):
        return resource(view, path, patch=patch)

    table = read(folder + "motion.mtable")
    params = read(f"param/fighter/fighter_param_vl_{actor}.bin")
    need(roster.aligned_params(params, table), "motion and parameter rows differ")
    ids = [value for value, in struct.iter_unpack(">I", table)]
    game = scripts(read(folder + "game.bin"))
    rows = {}
    for label in (*ground.ACTIONS, *roster.AERIALS):
        matches = fields(ids, params, label)
        raw = game.get(zlib.crc32(label.encode("ascii")))
        if raw is not None:
            signature(raw)
        gap = ("missing_motion" if not matches else "ambiguous_motion" if len(matches) != 1
               else "no_body_script" if raw is None else None)
        rows[label] = gap, matches, raw
    return rows


def compare(counts, label, current, original):
    gap, new, script = current
    counts["rows"] += 1
    if gap:
        counts["gaps"] += 1
        counts[gap] += 1
        if original is None:
            counts["gap_update_only"] += 1
        else:
            counts["gap_repeated"] += gap == original[0]
            counts["gap_repeated_equal_fields"] += bool(new) and gap == original[0] and new == original[1]
        return
    value = new[0][2]
    counts["zero"] += value == 0
    counts["negative"] += value < 0
    aerial = label in roster.AERIALS
    event = None
    if aerial:
        counts["set_only_signatures"] += signature(script) == "set_only"
    elif value == 0:
        event = ground.linear(script)
        counts["zero_with_event"] += bool(event)
    if original is None:
        counts["zero_update_only"] += value == 0
        return
    missing, old, before = original
    if missing:
        counts["base_gap"] += 1
        return
    if old[0][2] == 0 and value > 0:
        counts["zero_to_positive"] += 1
        counts["zero_to_positive_same_script"] += script == before
    if value == 0:
        counts["zero_in_both"] += old[0][2] == 0
        counts["zero_same_six_fields"] += new == old
        counts["zero_same_body"] += script == before
        if event:
            prior = ground.linear(before)
            counts["zero_matching_events"] += bool(prior and (event[0], event[2]) == (prior[0], prior[2]))


def gap_checks(view, actor, rows):
    """Recheck exact names, separately linked variants and other channels."""
    if not any(v[0] for v in rows.values()):
        return Counter()
    status, variants = ground.fighter(view, actor)
    counts = Counter()
    for label, (gap, matches, _) in rows.items():
        if not gap:
            continue
        need(label in status and status[label] == ("no_exact_motion" if gap == "missing_motion" else gap),
             "different motion gap")
        if gap == "ambiguous_motion":
            counts["equal_duplicate_parameters"] += len(set(matches)) == 1
    counts["separate_variants"] += sum(v in ("positive_field_2", "review_field_2") for v in variants.values())
    if actor == "pikmin":
        def read(path):
            return resource(view, path)

        counts["weapon_links"] += len(ground.pikmin_articles(read, status))
        key = zlib.crc32(b"catchturn")
        prefix = "fighter/pikmin/script/animcmd/"
        for kind in ("sound", "expression"):
            cue = scripts(read(prefix + "body/" + kind + ".bin"))[key]
            signature(cue)
            counts["turn_cues"] += 1
        weapons = [p for p in view.files if p.startswith(prefix+"weapon/") and p.endswith("/game.bin")]
        need(len(weapons) == 7, "incomplete weapon directory")
        counts["turn_weapon_scripts"] += sum(key in scripts(read(p)) for p in weapons)
    return counts


def audit(game, update):
    ready = revisions.ready
    for folder, kind, version in ((game, "base", 16), (update, "update", 304)):
        need(ready._title(folder) == (ready.TITLE_IDS[kind], version), "wrong title or version")
    need(ready._matching_update(update/"code/cross_f.rpx"), "wrong update program")
    original, current = revisions.Original(game), roster.Dump(game, update)
    land, air, before, after = Counter(), Counter(), Counter(), Counter()
    for actor in roster.outfits.NAMES:
        path = f"fighter/{actor}/script/animcmd/body/game.bin"
        dlc = actor in roster.DLC
        need((path not in original.files) == dlc, "unexpected base roster")
        new = bodies(current, actor, patch=True)
        after.update(gap_checks(current, actor, new))
        if not dlc:
            old = bodies(original, actor)
            before.update(gap_checks(original, actor, old))
        for label, row in new.items():
            compare(land if label in ground.ACTIONS else air, label, row, None if dlc else old[label])
    need(land["rows"] == 1044 and air["rows"] == 290, "incomplete inventory")
    return dict(ground=land, aerial=air, base_gap_checks=before, update_gap_checks=after,
                gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--update", type=Path, required=True)
    try:
        print(json.dumps(audit(**vars(parser.parse_args())), sort_keys=True))
    except (ValueError, KeyError, IndexError, OSError, struct.error, zlib.error):
        raise SystemExit("Ground revision audit incomplete. Check local inputs.") from None
