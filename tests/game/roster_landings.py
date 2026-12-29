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


def command_scope(moves):
    """Legacy reports contain word signatures only. Never accept mixed coverage."""
    rows = [m for f in moves["fighters"] for m in f["moves"]]
    summary = moves.get("summary", {})
    require(isinstance(summary, dict) and all(isinstance(s, dict) for s in summary.values()), "invalid move summary")
    traced = any("flag13_commands" in m or "flag13_incomplete" in m or "frame_durations" in m or "counted_loops" in m
                 for m in rows) or any("linear_attacks" in s for s in summary.values())
    require(not traced or all("flag13_commands" in m for m in rows), "missing command evidence")
    return traced


def command_issue(move):
    """Only a clear after a decoded set qualifies the command pair.

    A raw signature can be in an operand. An interrupted body's prefix, a
    landing action or the end of the attack cannot supply a missing clear.
    """
    events = move["flag13_commands"]
    if "counted_loops" in move:
        loops = move["counted_loops"]
        require(events is not None and isinstance(loops, list) and 1 <= len(loops) <= 8
                and "frame_durations" not in move, "invalid loop evidence")
        after = flat_words = 0
        for item in loops:
            require(isinstance(item, dict) and set(item) == {"word", "iterations", "backedge"}
                    and all(type(v) is int for v in item.values()) and 1 <= item["iterations"] <= 32
                    and after <= item["word"] <= item["backedge"]-30, "invalid loop bounds")
            # Smallest body has one 25-word hit, a wait and a clear.
            body = item["backedge"] - item["word"] - 2
            flat_words += item["word"] - after + body * item["iterations"]
            require(flat_words < 16384, "loop expansion cannot fit with script end")
            after = item["backedge"]+2
    if events is None:
        return "commands_incomplete"
    require(isinstance(events, list) and "flag13_incomplete" not in move,
            "contradictory command report")
    previous, seen, paired = 0, False, False
    for event in events:
        require(isinstance(event, dict) and event.get("command") in ("set", "clear")
                and type(event.get("timer")) is int and max(1, previous) <= event["timer"] <= 1024,
                "invalid flag command")
        previous = event["timer"]
        if event["command"] == "set":
            seen, paired = True, False
        elif seen:
            paired = True
    require(not paired or move["flag13_signature"] == "paired", "impossible decoded flag pair")
    return None if paired else "commands_unpaired"


def prepare(roster, moves, ids, *, reasons=None, move_reasons=None):
    """Collect per-move reasons privately by (fighter ID, aerial direction)."""
    require(roster["accepted"] is False and moves["accepted"] is False, "unexpected approval")
    by_name = {row["name"]: row for row in roster["fighters"]}
    require(len(by_name) == len(roster["fighters"]) == len(ids), "bad roster")
    checked, attrs, review = set(), set(), set()
    traced = command_scope(moves)
    rows = []
    for fighter in moves["fighters"]:
        source = by_name.pop(fighter["name"])
        require("error" not in source and "error" not in fighter, "incomplete fighter")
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
        used = set()
        for m in fighter["moves"]:
            require("error" not in m and type(m.get("landing_script")) is bool, "incomplete aerial")
            for action in ("attack", "landing"):
                link = source["action_keys"][action + "air" + m["side"]]
                indices = link["motion_indices"]
                require(type(m[action]) is int and m[action] >= 0 and m[action] not in used
                        and indices == [m[action]] and type(indices[0]) is int, "different motion directory")
                used.add(m[action])
                expected = True if action == "attack" else m["landing_script"]
                require(link.get("game_script") is expected, "different body script directory")
            require(m.get("flag13_signature") in ("set_only", "clear_only", "neither", "reverse_only", "paired")
                    and m["flag13_set_then_clear_signature"] is (m["flag13_signature"] == "paired"),
                    "missing or contradictory flag signatures")
            require(type(m.get("attack_field_2")) is int and -128 <= m["attack_field_2"] <= 127
                    and m["attack_timing_review"] is (m["attack_field_2"] <= 0),
                    "missing or contradictory action timing")
            flags = set()
            if not m["flag13_set_then_clear_signature"]:
                flags.add("flag_signature")
            if m["attack_timing_review"]:
                flags.add("attack_timing")
            if traced:
                issue = command_issue(m)
                if issue:
                    flags.add(issue)
            if flags:
                issues.update(flags)
                if move_reasons is not None:
                    move_reasons[key, m["side"]] = flags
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


def review_counts(reasons, move_reasons):
    """Report only totals. One fighter can have both combat and outfit issues."""
    combat = {key for key, side in move_reasons}
    outfits = reasons.get("modular_outfit_review", set()) | reasons.get("no_native_set", set())
    other = reasons.get("source_findings", set())
    return dict(combat_fighters=len(combat), combat_moves=len(move_reasons),
                move_reasons={reason: sum(reason in flags for flags in move_reasons.values())
                              for reason in ("flag_signature", "attack_timing", "commands_incomplete",
                                             "commands_unpaired")
                              if reason in reasons or reason in ("flag_signature", "attack_timing")},
                outfit_fighters=len(outfits), outfit_only=len(outfits - combat - other),
                combat_and_outfit=len(combat & outfits), source_findings=len(other),
                unique_fighters=len(combat | outfits | other))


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
    reasons, move_reasons = {}, {}
    moves = json.loads(args.moves.read_text(encoding="utf8"))
    rows, review = prepare(json.loads(args.roster.read_text(encoding="utf8")), moves, ids,
                           reasons=reasons, move_reasons=move_reasons)
    counts = review_counts(reasons, move_reasons)
    require(counts["unique_fighters"] == len(review), "review totals disagree")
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
    print("Source review breakdown", json.dumps(counts, sort_keys=True))
    print("Decoded command audit available" if command_scope(moves) else "Raw signatures only")
    print(f"Native rows {len(ids)}, veteran references {len(rows)-len(ids)}, source review {len(review)}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, TypeError, KeyError, OSError, subprocess.TimeoutExpired) as e:
        raise SystemExit(str(e) if type(e) is ValueError else "Invalid input or unavailable executable")
