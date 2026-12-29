"""Audit named mechanic test references only. No gameplay or tracker writes."""
# SPDX-License-Identifier: GPL-3.0-or-later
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


def require(ok, why):
    if not ok:
        raise ValueError(why)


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
                counts={k: list(seen.values()).count(k) for k in sorted(set(seen.values()))},
                gameplay_accepted=False)


if __name__ == "__main__":
    print(json.dumps(audit(), sort_keys=True))
