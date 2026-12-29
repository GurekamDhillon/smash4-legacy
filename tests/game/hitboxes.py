"""Compare two independently captured, world-space single-move sweeps.

python -B tests/game/hitboxes.py plan.json reference.json candidate.json
The plan pins both builds and the complete distance-by-height grid in advance.
Actual contact pairs come from the recorder, never from geometric inference.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import math
from pathlib import Path
import re

from motion import read
from scripts import identifier, integer, require


def fields(obj, names, where):
    require(type(obj) is dict and set(obj) == set(names.split()), where + " fields")


def number(x):
    return type(x) in (int, float) and -1_000_000 <= x <= 1_000_000 and math.isfinite(x)


def point(x, where):
    require(type(x) is list and len(x) == 3 and all(number(v) for v in x), where)
    return tuple(x)


def capsules(items, where):
    require(type(items) is list and len(items) <= 64, where + " count")
    found = {}
    for item in items:
        fields(item, "id a b radius", where)
        key = item["id"]
        require(identifier(key) and key not in found, where + " duplicate or invalid id")
        radius = item["radius"]
        require(number(radius) and radius > 0, where + " radius")
        found[key] = {"a": point(item["a"], where + " endpoint a"),
                      "b": point(item["b"], where + " endpoint b"), "radius": radius}
    return found


def snapshot(row, index, where):
    fields(row, "frame attacker_origin target_origin hitboxes hurtboxes contacts", where)
    require(integer(row["frame"], index, index), where + " index")
    hit = capsules(row["hitboxes"], where + " hitboxes")
    hurt = capsules(row["hurtboxes"], where + " hurtboxes")
    require(hurt, where + " missing neutral target hurtboxes")
    contacts = row["contacts"]
    require(type(contacts) is list and len(contacts) <= 256, where + " contacts")
    pairs = set()
    for pair in contacts:
        require(type(pair) is list and len(pair) == 2 and all(identifier(i) for i in pair) and
                pair[0] in hit and pair[1] in hurt and tuple(pair) not in pairs, where + " invalid contact")
        pairs.add(tuple(pair))
    return dict(attacker_origin=point(row["attacker_origin"], where + " attacker origin"),
                target_origin=point(row["target_origin"], where + " target origin"),
                hitboxes=hit, hurtboxes=hurt, contacts=pairs)


def validate(plan):
    fields(plan, "schema candidate reference fighter target stage move script frames distances heights", "plan")
    require(plan["schema"] == "s4-hitboxes-1", "schema")
    for name in ("fighter", "target", "stage", "move", "reference"):
        require(identifier(plan[name]), name)
    build = plan["candidate"]
    require(type(build) is str and re.fullmatch("[0-9a-f]{40}", build) and int(build, 16)
            and plan["reference"].lower() != build, "independent builds")
    require(type(plan["script"]) is str and re.fullmatch("[0-9a-f]{16}", plan["script"]), "script id")
    require(integer(plan["frames"], 3, 3600), "frame count")
    for name in ("distances", "heights"):
        axis = plan[name]
        require(type(axis) is list and 2 <= len(axis) <= 8 and all(number(v) for v in axis)
                and len(set(axis)) == len(axis), name)
    require(min(plan["distances"]) >= 0, "distance sign")
    grid = [(x, y) for x in plan["distances"] for y in plan["heights"]]
    require(len(grid)*plan["frames"] <= 20000, "sweep size")
    return grid


def trials(plan, trace, role, grid):
    fields(trace, "role build schema fighter target stage move script trials", role)
    require(trace["role"] == role and trace["build"] == plan[role], role + " identity")
    for key in ("schema", "fighter", "target", "stage", "move", "script"):
        require(trace[key] == plan[key], role + " " + key)
    items = trace["trials"]
    require(type(items) is list and len(items) == len(grid), role + " trial count")
    found = {}
    for rows in items:
        require(type(rows) is list and len(rows) == plan["frames"], role + " frame count")
        first = snapshot(rows[0], 0, role + " frame 0")
        a, b = first["attacker_origin"], first["target_origin"]
        setup = (b[0]-a[0], b[1]-a[1])
        require(a[2] == b[2] and setup in grid and setup not in found, role + " missing or duplicate setup")
        found[setup] = rows
    return found


def compare(plan, reference, candidate):
    grid = validate(plan)
    expected = trials(plan, reference, "reference", grid)
    actual = trials(plan, candidate, "candidate", grid)
    hits = active = contacts = 0
    for setup in grid:
        trial_active = trial_contacts = 0
        for index, (left, right) in enumerate(zip(expected[setup], actual[setup], strict=True)):
            where = f"setup {setup} frame {index}"
            a = snapshot(left, index, where + " reference")
            b = snapshot(right, index, where + " candidate")
            for field in ("attacker_origin", "target_origin", "hitboxes", "hurtboxes", "contacts"):
                require(a[field] == b[field], where + " " + field + " mismatch")
            if a["hitboxes"]:
                require(0 < index < plan["frames"]-1, where + " truncated active window")
                trial_active += 1
            trial_contacts += len(a["contacts"])
        require(trial_active, f"setup {setup} missing attack")
        active += trial_active
        contacts += trial_contacts
        hits += int(trial_contacts > 0)
    require(0 < hits < len(grid), "need recorded contact and whiff trials")
    return dict(trials=len(grid), frames=len(grid)*plan["frames"], active_frames=active,
                contact_pairs=contacts, contact_trials=hits, gameplay_accepted=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for role in ("plan", "reference", "candidate"):
        parser.add_argument(role, type=Path)
    args = parser.parse_args()
    try:
        require(not args.reference.samefile(args.candidate), "same capture file")
        result = compare(read(args.plan), read(args.reference), read(args.candidate))
    except (OSError, ValueError, RecursionError) as error:
        parser.error(str(error))
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
