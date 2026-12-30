"""Read-only ground hitbox inventory. Print counts, never game operand values.

python -B tools/hero_hitboxes.py --game BASE --update UPDATE --reference ZSS_FINISH
Only complete linear ground scripts with verified body links are considered.
The active tick comparison is specific to the locally labeled ZSS scripts.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import struct
import zlib

import hero_ground as ground
from hero_moves import bindings, need, roster, scripts

PREFIX = struct.Struct(">IIIfIIIIffffIfffIIIIIIII")
FIELDS = ("ID Part Bone Damage Angle KBG WBKB BKB Size X Y Z Effect Trip Hitlag SDI "
          "Clang Rebound ShieldDamage SFXLevel SFX Ground/Air Direct/Indirect Type").split()
TAIL = ("X2", "Y2", "Z2")


def operands(data):
    op, = struct.unpack_from(">I", data)
    need(op in ground.HITS, "not a hitbox")
    kind, width = ground.HITS[op]
    need(len(data) == width*4, "wrong hitbox width")
    fields = dict(zip(FIELDS, PREFIX.unpack_from(data, 4), strict=True))
    if kind != "Hitbox":
        fields["SFXType"] = fields.pop("SFX")
    if kind.startswith("Extended"):
        fields.update(zip(TAIL, struct.unpack_from(">fff", data, len(data)-12)))
    # Do not sign-extend masks or reinterpret coordinates as integers.
    # Signedness of high-bit damage/knockback words is not established by
    # these examples. Reject them rather than interpreting huge magnitudes.
    need(all(math.isfinite(x) for x in fields.values()), "nonfinite hitbox")
    need(all(fields[k] < 1 << 31 for k in ("Angle", "KBG", "WBKB", "BKB", "ShieldDamage")),
         "unresolved high-bit combat scalar")
    need(fields["Size"] > 0 and min(fields[k] for k in ("Damage", "Hitlag", "SDI")) >= 0,
         "invalid hitbox scale")
    need(all(fields[k] in (0, 1) for k in ("Clang", "Rebound", "Direct/Indirect")),
         "unexpected hitbox switch")
    return fields


def flags(fields):
    # No wraparound, clipping, or inference of behavior for special angles.
    return dict(non_degree_angles=fields["Angle"] > 360,
                high_bit_masks=bool(fields["Ground/Air"] & 0x80000000),
                zero_damage=fields["Damage"] == 0,
                negative_coordinates=any(fields.get(k, 0) < 0 for k in ("X", "Y", "Z", *TAIL)))


def decode(data):
    # Discard an entire script when the ground decoder cannot establish its
    # boundaries. No searching for opcode words in argument payloads.
    if not ground.linear(data, selective=True):
        return []
    pos, tick, events = 0, 1, []
    while pos < len(data):
        op, = struct.unpack_from(">I", data, pos)
        kind, width = ground.OPS[op]
        end = pos + width*4
        if op in (ground.ABS, ground.WAIT):
            count = int(struct.unpack_from(">f", data, pos+4)[0])
            tick = count if op == ground.ABS else tick+count
        elif op == ground.CLEAR:
            events.append((tick, kind, None))
        elif op == ground.moves.DELETE_HITBOX:
            slot, = struct.unpack_from(">I", data, pos+4)
            events.append((tick, kind, slot))
        elif op in ground.HITS:
            events.append((tick, kind, operands(data[pos:end])))
        pos = end
    return events


def compare(events, ticks):
    """Check every displayed active ID, including replacements, against the tick export."""
    current, seen = {}, set()
    index = checks = boxes = 0
    for n, tick in enumerate(ticks, 1):
        need(tick["t"] == n, "reference tick order")
        while index < len(events) and events[index][0] == n:
            _, kind, fields = events[index]
            if fields is None:
                current.clear()
            elif kind == "Delete_Hitbox":
                need(fields in current and len(current) > 1, "invalid selective delete")
                del current[fields]
            else:
                current[fields["ID"]] = index
            index += 1
        refs = {h["ID"]: h for h in tick["hitboxes"]}
        need(len(refs) == len(tick["hitboxes"]) and refs.keys() == current.keys(), "hitbox IDs differ")
        for identity, i in current.items():
            seen.add(i)
            created, kind, fields = events[i]
            ref = refs[identity]
            need(ref["kind"] == kind and ref["created_tick"] == created, "hitbox creation differs")
            for field, x in fields.items():
                y = ref[field]
                if type(x) is float:
                    need(type(y) in (float, int) and math.isfinite(y)
                         and struct.pack(">f", y) == struct.pack(">f", x), "hitbox float differs")
                else:
                    need(type(y) is int and x == y, "hitbox integer differs")
                checks += 1
            boxes += 1
    need(index == len(events) and not current and seen
         and len(seen) == sum(isinstance(fields, dict) for _, _, fields in events), "unobserved hitbox")
    return boxes, checks


def audit(game, update, reference):
    dump = roster.Dump(game, update)
    roster.course()
    report = json.loads(bindings.read(reference/"reports/source-ticks.json", 12 << 20),
                        object_pairs_hook=bindings.unique)
    counts, kinds = Counter(), Counter()
    for actor in roster.outfits.NAMES:
        evidence = {}
        ground.fighter(dump, actor, evidence, reference)
        commands = scripts(dump.read(f"fighter/{actor}/script/animcmd/body/game.bin"))
        anchors = {v.lower(): v for v in ground.ANCHORS} if actor == bindings.ACTOR else {}
        for label in evidence[actor]["intervals"]:
            events = decode(commands[zlib.crc32(label.encode("ascii"))])
            need(events, "inconsistent linear probe")
            counts["scripts"] += 1
            if label in anchors:
                ticks = report["motions"][anchors[label]]["variants"]["default"]["ticks"]
                boxes, checks = compare(events, ticks)
                counts.update(reference_scripts=1, reference_active_instances=boxes, reference_checks=checks)
                counts["reference_commands"] += sum(isinstance(v, dict) for _, _, v in events)
            for _, kind, fields in events:
                if kind == "Delete_Hitbox":
                    counts["selective_deletes"] += 1
                    continue
                if fields is None:
                    continue
                kinds[kind] += 1
                counts.update(flags(fields))
    need(counts["reference_scripts"] == len(ground.ANCHORS), "incomplete labeled coverage")
    return dict(counts, commands=sum(kinds.values()), kinds=kinds, gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("game", "update", "reference"):
        parser.add_argument("--"+name, type=Path, required=True)
    try:
        print(json.dumps(audit(**vars(parser.parse_args())), sort_keys=True))
    except (ValueError, OSError, OverflowError, KeyError, IndexError, TypeError, struct.error, AttributeError):
        raise SystemExit("Hitbox audit incomplete. Verify local source revisions and labeled inputs.") from None
