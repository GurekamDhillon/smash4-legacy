"""Reconcile private roster, aerial, ground and special audits. Print counts only.

Run python -B tools/roster_reconcile.py ROSTER MOVES GROUND SPECIALS
with the four JSON reports under private/. Exit 1 means review is still
required, 2 means invalid evidence. A special-family histogram cannot prove
which slots were covered. Native sets exclude assembled outfits and overlays.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import json
from pathlib import Path
import sys

import hero_ground as ground
import hero_roster as roster
from hero_specials import DIRS

sys.path.insert(0, str(roster.ROOT / "tests/game"))
from roster_landings import prepare, require, review_counts


def unique(pairs):
    row = dict(pairs)
    require(len(row) == len(pairs), "duplicate key")
    return row


def read(path):
    private = roster.ROOT / "private"
    resolved = path.resolve(strict=True)
    require(private.resolve() == private and resolved.is_relative_to(private)
            and resolved.suffix == ".json" and resolved.stat().st_size <= 16 << 20, "private input required")
    return json.loads(resolved.read_text(encoding="utf8"), object_pairs_hook=unique)


def counts(row):
    require(isinstance(row, dict) and all(type(v) is int and v >= 0 for v in row.values()), "bad counts")
    return sum(row.values())


def families(report, size):
    lanes = {"special" + air + direction for air in ("", "air") for direction in DIRS.values()}
    rows = report["stock_families"]
    require(report["gameplay_accepted"] is False and report["fighters"] == size
            and set(rows) == lanes, "bad special scope")
    for row in rows.values():
        require(counts(row) == size and set(row) <= {"linked", "empty", "unlinked"}, "bad family")
    linked = sum(r.get("linked", 0) for r in rows.values())
    gaps = size * len(rows) - linked
    complete = report["fighters_with_links_in_all_eight"]
    require(counts(report["unresolved_families"]) == gaps and
            report["unresolved_families"].get("no_canonical_animation", 0)
            == sum(r.get("empty", 0) for r in rows.values()), "special gap count")
    require(type(complete) is int and max(0, size - gaps) <= complete
            <= min(r.get("linked", 0) for r in rows.values()), "impossible special overlap")
    return dict(families=linked + gaps, linked=linked, unresolved=gaps,
                slots_with_gaps=size - complete, aggregate_only=True)


def reconcile(source, moves, floor, specials):
    names = roster.outfits.NAMES
    course = roster.course()
    ids = {row["id"]: name for name, row in course.items()}
    require(len(ids) == 58 and set(floor["fighters"]) == set(names), "ground roster mismatch")
    reasons, by_move = {}, {}
    _, reviews = prepare(source, moves, ids, reasons=reasons, move_reasons=by_move)
    by_name = {r["name"]: r for r in source["fighters"]}
    affected = set(reviews)
    rows = []
    native = retained = modular = dlc = 0
    for actor, name in names.items():
        row = by_name[name]
        mii = actor.startswith("mii")
        require(row["dlc"] is (actor in roster.DLC) and row["modular"] is mii
                and row["modular_sources"] is mii, "slot class mismatch")
        dlc += row["dlc"]
        modular += mii
        slots = row["native_source_sets"]
        css = row["stock_css_slots"]
        minimum = roster.outfits.LEAST
        require(type(css) is int and 1 <= css <= 256 and isinstance(slots, list)
                and all(type(x) is int and x in range(css) and x in row["body_indices"] for x in slots)
                and len(set(slots)) == len(slots)
                and (not mii or (css == 1 and not slots))
                and row["additional_sets_needed"] == max(0, minimum - len(slots)), "invalid outfit counts")
        native += len(slots)
        retained += min(minimum, len(slots))
        entry = floor["fighters"][actor]
        status, variants = entry["status"], entry["variants"]
        require(set(status) == set(ground.ACTIONS) and set(variants) == set(ground.VARIANTS.get(actor, {})),
                "wrong ground scope")
        states = set(status.values()) | set(variants.values())
        require(states <= {"positive_field_2", "review_field_2", "ambiguous_motion", "no_body_script",
                           "unresolved_animation", "no_exact_motion"}, "unknown ground state")
        if set(status.values()) != {"positive_field_2"}:
            affected.add(row["check"]["id"])
        rows.append((status, variants))
    require((dlc, modular) == (7, 3), "wrong roster")
    summary = ground.summarize(rows)
    require(floor["summary"]["gameplay_accepted"] is False and
            all(floor["summary"][k] == v for k, v in summary.items()), "ground totals disagree")
    sc = families(specials, len(names))
    # The special report has no actor identities. Bounds are the only honest
    # union with the other flags. Neither end of the interval is a pass count.
    return dict(slots=len(names), dlc=dlc, modular=modular, native_sets=native,
                native_used_in_first_ten=retained, requires_separate_outfit_evidence=len(names)*minimum-retained,
                aerials=sum(len(r["moves"]) for r in moves["fighters"]),
                aerial_and_outfit_reviews=review_counts(reasons, by_move),
                ground_probes=summary["probes"], ground_linked=summary["linked"],
                ground_gaps=summary["probes"]-summary["linked"],
                ground_fields_for_review=summary["totals"]["review_field_2"],
                ground_and_aerial_and_outfit_review_slots=len(affected),
                special=sc, known_review_slots_min=max(len(affected), sc["slots_with_gaps"]),
                known_review_slots_max=min(len(names), len(affected) + sc["slots_with_gaps"]),
                catalog_verified=False, gameplay_accepted=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("roster", "moves", "ground", "specials"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    try:
        result = reconcile(*(read(p) for p in (args.roster, args.moves, args.ground, args.specials)))
    except (OSError, ValueError, TypeError, KeyError, AttributeError, IndexError, OverflowError, RecursionError):
        print("Roster audit unavailable or inconsistent.", file=sys.stderr)
        return 2
    print(json.dumps(result, sort_keys=True))
    return 1


if __name__ == "__main__":
    sys.exit(main())
