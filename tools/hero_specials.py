"""Offline special-move label inventory. Reports source links, never gameplay parity.

python -B tools/hero_specials.py --game BASE --update UPDATE --reference ZSS_FINISH [--report private/specials.json]
Only the optional private report includes per-slot records. Stdout stays aggregate.
Only D00-D03 motion names with matching direction prefixes are considered.
A label without a body script may share logic or use an article or native code.
Custom suffix probes are separate candidates, not evidence of stock moves.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import zlib

from hero_moves import animation_names, bindings, need, probe, roster, scripts

DIRS = {"d00": "n", "d01": "s", "d02": "hi", "d03": "lw"}
SUFFIXES = ("", "_c2", "_c3")


def crc(label):
    return zlib.crc32(label.encode("ascii"))


def inventory(actor, names, ids, commands):
    pattern = re.compile(b"fit" + re.escape(actor.encode("ascii")) +
                         rb"bodymain([a-z][0-9]{2})(special.*)\.omo")
    families = {"special" + lane + direction: {}
                for direction in DIRS.values() for lane in ("", "air")}
    excluded, custom = Counter(), Counter()
    counts = Counter(ids)
    seen = set()
    for name, headers in names.items():
        match = pattern.fullmatch(name)
        if not match:
            continue
        group, label = (x.decode("ascii") for x in match.groups())
        if group not in DIRS:
            excluded["outside_groups"] += 1
            continue
        family = ("specialair" if label.startswith("specialair") else "special") + DIRS[group]
        if not re.fullmatch(family + "[a-z0-9]*", label):
            excluded["noncanonical"] += 1
            continue
        need(headers == [True], "duplicate or malformed animation")
        for suffix in SUFFIXES:
            key = crc(label + suffix)
            need(key not in seen, "special label collision")
            seen.add(key)
            if not counts[key] and key not in commands and suffix:
                continue
            if key in commands:
                probe(commands[key])  # Check boundaries only, no aerial marker requirement.
            if counts[key] == 0:
                status = "script_without_motion" if key in commands else "no_motion"
            elif counts[key] > 1:
                status = "duplicate_motion"
            elif key not in commands:
                status = "no_body_script"
            else:
                status = "linked"
            if suffix:
                custom[status] += 1
            else:
                families[family][label] = status
    return families, excluded, custom


# Restrict article checks to known namespaces. A matching weapon animation,
# motion and game script do not establish invocation by the fighter.
ARTICLES = {("rosetta", "specials"): "tico", ("wario", "specialairsbump"): "wariobike"}


def article_link(actor, article, label, read):
    base = f"fighter/{actor}/"
    directory = base + f"script/animcmd/weapon/{article}/"
    names = animation_names(read(base + f"motion/{article}/main.pac"))
    key = crc(label)
    expected = f"fit{actor}{article}maind01{label}.omo".encode("ascii")
    table = read(directory + "motion.mtable")
    ids = [v for v, in struct.iter_unpack(">I", table)]
    commands = scripts(read(directory + "game.bin"))
    if names.get(expected) != [True] or ids.count(key) != 1 or key not in commands:
        return False
    probe(commands[key])
    return True


def unresolved(actor, labels, ids, params, commands, read):
    """Classify one unresolved family. Never select an ambiguous motion."""
    need("linked" not in labels.values(), "unexpected linked family")
    if not labels:
        return "no_canonical_animation"
    duplicates = []
    for label, state in labels.items():
        key = crc(label)
        article = ARTICLES.get((actor, label))
        if article and state == "no_body_script" and article_link(actor, article, label, read):
            return "separate_weapon_link"
        if state == "duplicate_motion" and key in commands:
            fields = [struct.unpack("6b", params[14+12*i:26+12*i:2])
                      for i, motion in enumerate(ids) if motion == key]
            need(len(fields) > 1, "expected multiple motion rows")
            duplicates.append(len(set(fields)) == 1)
    if duplicates:
        return "duplicate_motion_with_script_equal_fields" if all(duplicates) else "duplicate_motion_with_script_different_fields"
    if "no_body_script" in labels.values():
        return "motion_without_body_script"
    return "no_unique_motion"


def compare(families, ids, params, commands, ticks, command_rows):
    labels = {label + suffix for rows in families.values() for label in rows for suffix in SUFFIXES}
    rows = {name: row for name, row in ticks.items() if name.startswith("Special")}
    need(len(labels) == len(rows) and labels == {s.lower() for s in rows}, "special reference scope")
    counts = Counter()
    body = {}
    for record in command_rows:
        if record["file"] == bindings.BODY + "/game.bin":
            key = record["hash"]
            need(key not in body and record["commands"], "invalid reference commands")
            body[key] = len(record["commands"])
    for name, row in rows.items():
        label = name.lower()
        key = crc(label)
        need(row["name"] == name and row["owner"] == "body" and
             row["hash_decimal"] == key and ids.count(key) == 1, "special reference identity")
        index = ids.index(key)
        raw = list(struct.unpack("6b", params[14+12*index:26+12*index:2]))
        need(row["motion_table_index"] == index and row["raw_action_values"] == raw,
             "special reference parameters")
        need((key in commands) == (key in body) and
             row["scripts_present"]["game"] == body.get(key, 0), "special reference game script")
        tag = "custom" if label.endswith(SUFFIXES[1:]) else "stock"
        counts[tag + ("_script" if key in commands else "_no_script")] += 1
    return counts


def write_private(path, summary, by_slot):
    private = roster.ROOT / "private"
    need(private.resolve() == private and path.resolve().parent == private
         and path.suffix == ".json" and ":" not in path.name, "invalid report destination")
    with path.open("x", encoding="utf8") as stream:
        json.dump(dict(summary, schema=1, by_slot=by_slot), stream, sort_keys=True, allow_nan=False)


def audit(game, update, reference, report=None):
    dump = roster.Dump(game, update)
    course = roster.course()
    verified = bindings.inspect(dump.patch, reference)
    reports = bindings.load_reports(reference / "reports")
    ticks = json.loads(bindings.read(reference / "reports/source-ticks.json", 12 << 20),
                       object_pairs_hook=bindings.unique)

    def read(path):
        _, stored, full, _ = dump.files[path]
        need(0 < stored <= 24 << 20 and 0 < full <= 24 << 20, "invalid resource length")
        return dump.read(path)

    totals, excluded, custom = Counter(), Counter(), Counter()
    by_family = {}
    by_slot = {}
    review = Counter()
    anchors = None
    complete = 0
    for actor in roster.outfits.NAMES:
        body = f"fighter/{actor}/script/animcmd/body/"
        binary = read(body + "motion.mtable")
        params = read(f"param/fighter/fighter_param_vl_{actor}.bin")
        need(roster.aligned_params(params, binary), "body parameter layout")
        ids = [x for x, in struct.iter_unpack(">I", binary)]
        names = animation_names(read(f"fighter/{actor}/motion/body/main.pac"))
        game_bin = read(body + "game.bin")
        commands = scripts(game_bin)
        families, skipped, candidates = inventory(actor, names, ids, commands)
        if actor == bindings.ACTOR:
            need(sha256(binary).hexdigest() == verified.table_digest and
                 game_bin == bindings.read(reference / "references/source-contracts-update" /
                                           bindings.BODY / "game.bin"), "ZSS binary mismatch")
            anchors = compare(families, ids, params, commands, ticks["motions"], reports[bindings.COMMANDS])
            need(sum(anchors.values()) == 54, "incomplete ZSS reference")
        excluded.update(skipped)
        custom.update(candidates)
        linked = 0
        lanes = {}
        for family, labels in families.items():
            totals.update(labels.values())
            state = "empty" if not labels else "linked" if "linked" in labels.values() else "unlinked"
            by_family.setdefault(family, Counter())[state] += 1
            linked += state == "linked"
            reason = None
            if state != "linked":
                reason = unresolved(actor, labels, ids, params, commands, read)
                review[reason] += 1
            lanes[family] = dict(labels=Counter(labels.values()), reason=reason)
        by_slot[actor] = dict(check=course[roster.outfits.NAMES[actor]]["id"], families=lanes)
        complete += linked == 8
    need(anchors is not None, "missing reference actor")
    summary = dict(fighters=len(roster.outfits.NAMES), fighters_with_links_in_all_eight=complete,
                   stock_labels=totals, stock_families=by_family, excluded=excluded,
                   unresolved_families=review,
                   custom_candidates=custom, reference=anchors, gameplay_accepted=False)
    if report is not None:
        write_private(report, summary, by_slot)
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("game", "update", "reference"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--report", type=Path)
    print(json.dumps(audit(**vars(parser.parse_args())), sort_keys=True))
