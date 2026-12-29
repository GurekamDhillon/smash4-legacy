"""Audit named mechanic test references only. No gameplay or tracker writes."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import ast
import csv
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
MAPPING = ROOT / "docs/mechanics.tsv"
SCOPE = "d595de51bf76d0d13a94f8e9dea3f09820c70a962aa15620abb241331766a815"
SWITCHES = dict(zip(("jump-cancel-grab", "jump-cancel-up-smash", "glide-toss",
                     "teeter-cancel", "taunt-cancel"),
                    ("JumpGrab", "JumpUpSmash", "GlideToss", "Teeter", "Taunt"), strict=True))
MOVE_HARNESS = {
    "attack-timing": "test_multihit_intervals_and_first_actionable",
    "damage-angles": "test_fixed_hit_damage_and_trajectory",
    "grab-throw": "test_grab_pummel_and_four_releases",
    "special-moves": "test_ground_and_air_charge_release_and_interrupt",
}
REVIEWS = {"pivot-feel": "test_pivot_feel", "defense-ab": "test_defense_ab"}


def require(ok, why):
    if not ok:
        raise ValueError(why)


def review(data):
    """Check a private comparison sheet. Only the player interprets the results."""
    key = data["check"]
    require(key in REVIEWS and re.fullmatch("[0-9a-f]{40}", data["revision"]), "unknown review or build")
    rows = data["rows"]
    require(isinstance(rows, list) and 0 < len(rows) <= 10000, "invalid sample count")
    result = dict(check=key, revision=data["revision"], player_review="pending", gameplay_accepted=False)
    seen = set()
    for row in rows:
        require(row["revision"] == data["revision"], "mixed builds")
        require(type(row["trial"]) is int and row["trial"] > 0 and row["trial"] not in seen,
                "invalid or repeated trial")
        seen.add(row["trial"])
    if key == "pivot-feel":
        intents = ("dash-dance", "perfect-pivot")
        counts = {i: dict(attempts=0, mistakes=0) for i in intents}
        tested = set()
        previous, last = None, 0
        for r in rows:
            intent = r["intent"]
            require(intent in intents and intent != previous and r["trial"] > last, "alternate intent in order")
            previous, last = intent, r["trial"]
            require(type(r["facing"]) is int and r["facing"] in (-1, 1) and
                    r["observed"] in (*intents, "other"), "invalid pivot observation")
            require(r["neutral_after"] is None or
                    type(r["neutral_after"]) is int and r["neutral_after"] >= 0, "invalid return tick")
            tested.add((r["facing"], intent))
            counts[intent]["attempts"] += 1
            counts[intent]["mistakes"] += int(intent != r["observed"])
        require(len(tested) == 4, "test each intent facing both ways")
        return dict(result, by_intent=counts)

    inputs = ("di", "c-stick", "late-down", "pre-crouch", "both")
    paired, victims = {}, {}
    for r in rows:
        w, mode, profile = r["weight"], r["input"], r["profile"]
        require(w in ("light", "heavy") and mode in inputs and profile in ("vanilla", "legacy"),
                "unknown defense condition")
        require(isinstance(r["victim"], str) and r["victim"].strip() and
                victims.setdefault(w, r["victim"]) == r["victim"], "different victim")
        require(re.fullmatch("[0-9a-f]{64}", r["setup"]), "missing matched setup")
        require(type(r["punish_ticks"]) is int and type(r["true_combo"]) is bool and
                type(r["escaped"]) is bool and type(r["ko_percent"]) is int and
                0 <= r["ko_percent"] <= 999, "invalid outcome")
        pair = paired.setdefault((w, mode), {})
        require(profile not in pair, "duplicate profile")
        pair[profile] = r
    require(len(paired) == 2 * len(inputs) and len(set(victims.values())) == 2,
            "need distinct light and heavy victims with all inputs")
    require(len({r["setup"] for r in rows}) == len(paired), "reused or mismatched input setup")
    changes = {}
    for (weight, mode), pair in paired.items():
        require(len(pair) == 2 and pair["vanilla"]["setup"] == pair["legacy"]["setup"],
                "unmatched defense pair")
        changes[weight + "/" + mode] = {field: pair["legacy"][field] - pair["vanilla"][field]
                                       for field in ("punish_ticks", "true_combo", "escaped", "ko_percent")}
    return dict(result, legacy_minus_vanilla=changes)


def scope(root):
    plan = (root / "docs/PLAN.md").read_text(encoding="utf8")
    goal = (root / "docs/agents/GOAL.md").read_text(encoding="utf8")
    sections = [plan[plan.index("## 2. "):plan.index("## 3. ")],
                plan[plan.index("## 9. "):plan.index("## 11. ")],
                next(line for line in goal.splitlines() if line.startswith("2. Default to fast Legacy."))]
    course = json.loads((root / "tracker/public/course.json").read_text(encoding="utf8"))
    checks = [c for s in course["stages"] if s["id"] in ("motion", "combat") for c in s["checks"]]
    digest = hashlib.sha256(json.dumps([sections, checks], sort_keys=True).encode()).hexdigest()
    return {c["id"] for c in checks}, digest


def check_case(root, kind, case, anchor):
    tests = root / "tests/game"
    if kind == "gap":
        require(case == anchor == "-", "gap has evidence")
        return
    require(anchor != "-" and anchor.strip(), "missing case anchor")
    if kind == "script":
        src = (tests / "scripts.py").read_text(encoding="utf8")
        require(anchor in ('yield Case("'+case+'"', 'yield Case(f"'+case+'"') and
                any(line.lstrip().startswith(anchor) for line in src.splitlines()), "missing route")
        return
    require(re.fullmatch(r"(?:(?:rollback|host)/)?[a-z_]+\.[a-z_]+", case), "invalid case name")
    file, name = case.split(".")
    if kind == "review":
        require(file == "test_mechanic_coverage" and name in REVIEWS.values() and anchor == "def "+name+"(",
                "invalid review test")
        src = (root / "tests/test_mechanic_coverage.py").read_text(encoding="utf8")
        methods = [method for cls in ast.parse(src).body
                   if isinstance(cls, ast.ClassDef) and cls.name == "MechanicCoverage"
                   for method in cls.body if isinstance(method, ast.FunctionDef) and method.name == name]
        require(len(methods) == 1 and any(isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)
                and node.func.attr == "review" and isinstance(node.func.value, ast.Name)
                and node.func.value.id == "coverage" for node in ast.walk(methods[0])), "missing review validator")
        return
    if kind == "harness":
        classes = {"test_motion": "Motion", "test_move_routes": "MoveRoutes", "test_hitboxes": "HitboxRoutes"}
        require(file in classes and anchor == "def "+name+"(" and name.startswith("test_"),
                "invalid harness test")
        src = (tests / (file+".py")).read_text(encoding="utf8")
        methods = [method for cls in ast.parse(src).body
                   if isinstance(cls, ast.ClassDef) and cls.name == classes[file]
                   for method in cls.body if isinstance(method, ast.FunctionDef) and method.name == name]
        require(len(methods) == 1, "missing or duplicate harness")
        if file in ("test_move_routes", "test_hitboxes"):
            receiver, method = ("self", "reject_drift") if file == "test_move_routes" else ("hitboxes", "compare")
            require(any(isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute)
                        and node.func.attr == method and isinstance(node.func.value, ast.Name)
                        and node.func.value.id == receiver for node in ast.walk(methods[0])),
                    "missing route comparison")
        return
    require(kind == "fixture", "unknown evidence type")
    folder = root / "tests" if "/" in file else tests
    source = (folder / (file+".cpp")).read_text(encoding="utf8")
    # Mask comments and ordinary literals BEFORE extracting the function:
    # an entire /* ... */ fixture could otherwise count as a live test.
    # This is a source audit, not a preprocessor or an execution receipt.
    source = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"',
                    lambda m: " " + "\n"*m[0].count("\n"), source, flags=re.S)
    body = re.search(r"^(?:static )?(?:bool|void|int) "+name+r"\([^{};]*\)\s*\{(.*?)^\}",
                     source, re.M | re.S)
    require(body is not None, "missing fixture "+case)
    code = body[1]
    # A setup value alone cannot prove that its effect was checked.
    if case == "dash_dance.scenario":
        require("CHECK(f.turn == want)" in code, "missing dash result assertion")
    if case == "gesture_fixture.switches":
        require("e.cancel = actions[j]" in code and
                "CHECK(bool(f.press.buttons) == bool(mask & (1u<<j)))" in code,
                "missing cancel switch result assertion")
    require(anchor in code and (re.search(r"\b(?:CHECK|REQUIRE|check)\(", code) or
                                "if (fx[i].landing_lag != expect) return false;" in code),
            "missing assertion or anchor in "+case)


def routes(source):
    # Section 10 calls for separate input scripts for five additional techniques.
    required = ("dash-run-stop", "short-hop", "full-hop", "double-jump", "wavedash-", "fall",
                "fast-fall", "launch-{damage}", "land-", "perfect-pivot", "rar", "b-reverse",
                "wavebounce", "dacus")
    for name in required:
        require(len(re.findall(r'^ +yield Case\(f?"' + re.escape(name) + '"', source, re.M)) == 1,
                "missing or duplicate input route "+name)
    return len(required)


def audit(root=ROOT, mapping=MAPPING):
    expected, digest = scope(root)
    require(digest == SCOPE, "course or design changed, review mapping before updating SCOPE")
    route_count = routes((root / "tests/game/scripts.py").read_text(encoding="utf8"))
    seen = {}
    with mapping.open(encoding="utf8", newline="") as file:
        table = csv.reader(file, delimiter="\t")
        require(next(table, []) == ["checks", "evidence", "case", "anchor", "scope"], "invalid header")
        for ids, kind, case, anchor, limit in table:
            require(ids.split() and limit.strip(), "empty row")
            check_case(root, kind, case, anchor)
            for key in ids.split():
                require(key in expected and key not in seen, "unknown or duplicate check "+key)
                if key in REVIEWS or kind == "review":
                    require(key in REVIEWS and kind == "review" and case == "test_mechanic_coverage."+REVIEWS[key],
                            "wrong player review")
                if key in SWITCHES:
                    require(kind == "fixture" and case == "gesture_fixture.switches" and
                            anchor == "Cancel::"+SWITCHES[key], "wrong cancel switch")
                if key in MOVE_HARNESS:
                    require(kind == "harness" and case == "test_move_routes."+MOVE_HARNESS[key],
                            "wrong move harness")
                if key == "hitboxes":
                    require(kind == "harness" and case == "test_hitboxes.test_geometry_windows_and_contacts",
                            "wrong hitbox harness")
                seen[key] = kind
    require(seen.keys() == expected, "unmapped checks "+str(sorted(expected-seen.keys())))
    return dict(route_templates=route_count, mapped=len(seen), gaps=sorted(k for k in seen if seen[k] == "gap"),
                pending_reviews=sorted(REVIEWS),
                counts={k: list(seen.values()).count(k) for k in sorted(set(seen.values()))},
                gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--review", type=Path, help="check one private player comparison sheet")
    args = parser.parse_args()
    try:
        report = audit() if args.review is None else review(json.loads(args.review.read_text(encoding="utf8")))
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(report, sort_keys=True))
