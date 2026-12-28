"""Exercise the actual landing policy against two independent local source audits.
SPDX-License-Identifier: GPL-3.0-or-later

Pass the executable followed by the private hero_roster and hero_moves reports.
Use --pairs with roster_pairs.cpp to exercise both adapter ports together.
No move data, names or source paths are emitted. The comparison never awards a
fighter pass. It does not prove the retail event, tuned values or costumes.
"""
import argparse
import json
import math
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
SIDES = ("n", "f", "b", "hi", "lw")


def require(test, why):
    if not test:
        raise ValueError(why)


def duration(x):
    require(type(x) in (float, int) and math.isfinite(x) and 1 <= x <= 255, "invalid landing duration")
    return x


def prepare(roster, moves, ids, *, reasons=None):
    require(roster["accepted"] is False and moves["accepted"] is False, "unexpected approval")
    by_name = {row["name"]: row for row in roster["fighters"]}
    require(len(by_name) == len(roster["fighters"]) == len(ids), "bad roster")
    checked, attrs, review = set(), set(), set()
    rows = []
    for fighter in moves["fighters"]:
        source = by_name.pop(fighter["name"])
        key = source["check"]["id"]
        require(key in ids and ids[key] == source["name"] and key not in checked, "unexpected fighter ID")
        checked.add(key)
        attr = fighter["attribute_row"]
        require(type(attr) is int and 0 <= attr < 65 and attr not in attrs, "duplicate or invalid row")
        attrs.add(attr)
        veteran = fighter["veteran"]
        require(type(veteran) is bool and veteran is source["melee_parameter_input_valid"], "veteran mismatch")
        require(source["motion_parameters_aligned"] is True, "unaligned actions")
        issues = set()
        if source["source_findings"]:
            issues.add("source_findings")
        if not source["native_source_sets"]:
            issues.add("modular_outfit_review" if source.get("modular_sources") is True else "no_native_set")
        native, target = [], []
        require(tuple(m["side"] for m in fighter["moves"]) == SIDES, "missing, reordered or duplicate aerial")
        for m in fighter["moves"]:
            for action in ("attack", "landing"):
                link = source["action_keys"][action + "air" + m["side"]]
                require(type(m[action]) is int and m[action] >= 0 and
                        link["motion_indices"] == [m[action]], "different motion directory")
            require(m["attack"] != m["landing"], "one action used twice")
            if "flag13_signature" in m:
                require(m["flag13_signature"] in ("set_only", "clear_only", "neither", "reverse_only", "paired")
                        and m["flag13_set_then_clear_signature"] is (m["flag13_signature"] == "paired"),
                        "contradictory flag signatures")
            if "attack_field_2" in m:
                require(type(m["attack_field_2"]) is int and -128 <= m["attack_field_2"] <= 127
                        and m["attack_timing_review"] is (m["attack_field_2"] <= 0),
                        "contradictory action timing")
            if m["flag13_set_then_clear_signature"] is not True:
                issues.add("flag_signature")
            if m["attack_timing_review"] is not False:
                issues.add("attack_timing")
            native.append(duration(m["native_landing_lag"]))
            if veteran:
                target.append(duration(m["melee_landing_lag"]))
                require(m["auto_reference"] == max(1, math.floor(target[-1] / 2)) and
                        native[-1] - target[-1] == m["native_minus_melee"], "inconsistent reference")
            else:
                require("melee_landing_lag" not in m and "auto_reference" not in m, "invented reference")
        if issues:
            review.add(key)
            if reasons is not None:
                for reason in issues:
                    reasons.setdefault(reason, set()).add(key)
        rows.append(native)
        if veteran:
            rows.append(target)
    require(not by_name and checked == set(ids), "roster coverage differs")
    return rows, review


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pairs", action="store_true", help="run the paired RuntimeAdapter harness")
    for arg in ("program", "roster", "moves"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    course = json.loads((ROOT / "tracker/public/course.json").read_text(encoding="utf8"))
    ids = {c["id"]: c["name"] for stage in course["stages"] if stage["id"] == "roster"
           for c in stage["checks"] if c["id"].startswith("fighter-")}
    require(len(ids) == 58, "unexpected course")
    for p in (args.roster, args.moves):
        require(p.resolve().is_relative_to(ROOT / "private"), "keep input audits private")
    reasons = {}
    rows, review = prepare(json.loads(args.roster.read_text(encoding="utf8")),
                           json.loads(args.moves.read_text(encoding="utf8")), ids, reasons=reasons)
    require(len(rows) == 58 + 23, "missing veteran references")
    data = "".join(" ".join(map(str, row)) + "\n" for row in rows)
    if args.pairs:
        # All ordered row pairs, five directions per player, both controller orders,
        # four manual masks and a Vanilla control. Each case replays twice.
        pairs = len(rows)**2
        cases = pairs * len(SIDES)**2 * 2 * 5
        expected = f"pairs={pairs} cases={cases} restores={2*cases} gameplay_accepted=0"
    else:
        data = f"{len(rows)}\n" + data
        expected = "rows=81 sides=405 controller_cases=1215 gameplay_accepted=0"
    test = subprocess.run([args.program.resolve()], input=data, text=True, capture_output=True, timeout=60,
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                          getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
    require(test.returncode == 0 and test.stdout.strip() == expected, "landing regression failed")
    print(test.stdout.strip())
    print("Overlapping fighter counts", json.dumps({k: len(v) for k, v in reasons.items()}, sort_keys=True))
    print(f"Native rows {len(ids)}, veteran references {len(rows)-len(ids)}, source review {len(review)}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, TypeError, KeyError, OSError, subprocess.TimeoutExpired) as e:
        raise SystemExit(str(e) if type(e) is ValueError else "Invalid input or unavailable executable")
