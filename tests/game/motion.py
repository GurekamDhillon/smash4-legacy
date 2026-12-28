"""Generate section 10 scripts or compare private reference and candidate captures.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import math
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

from scripts import cases, encode, identifier, integer, require

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from melee_stats import FILES

PILOTS = {FILES[n] for n in ("Fox", "Falco", "Marth", "Sheik", "Captain Falcon", "Mario")}
VETERANS = set(FILES.values())
SCHEMA = "s4-motion-1"
NUMBERS = ("x", "y", "vx", "vy", "damage")
LABELS = ("action", "phase", "events", "grounded", "actionable", "facing")
FIELDS = {"frame", "pads", *LABELS, *NUMBERS}


def read(path):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            require(key not in result, f"duplicate JSON key {key}")
            result[key] = value
        return result

    def invalid(value):
        raise ValueError(f"invalid number {value}")

    require(path.stat().st_size <= 16 * 1024 * 1024, "file size")
    return json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique, parse_constant=invalid)


def validate(plan):
    keys = {"scope", "candidate", "frames", "stage", "fixed_hit", "fighters", "references"}
    require(isinstance(plan, dict) and set(plan) - {"mirror_dash"} == keys, "plan fields")
    require(type(plan.get("mirror_dash", False)) is bool, "mirror_dash must be boolean")
    require(integer(plan["frames"], 60, 3600), "invalid duration")
    require(identifier(plan["stage"]) and identifier(plan["fixed_hit"]), "stage or hit id")
    rev = plan["candidate"]
    require(isinstance(rev, str) and re.fullmatch("[0-9a-f]{40}", rev) and int(rev, 16), "candidate revision")
    # A full revision written in upper/mixed case is still the same build.
    # Preserve case-sensitive opaque labels and the original header spelling.
    def identity(label):
        return label.lower() if re.fullmatch("[0-9a-fA-F]{40}", label) else label

    refs = plan["references"]
    require(isinstance(refs, dict) and set(refs) == {"movement", "moves", "tech", "newcomer"} and
            all(identifier(x) and identity(x) != rev for x in refs.values()), "reference ids")
    require(identity(refs["movement"]) != identity(refs["tech"]), "pin a separate technique reference")
    fighters = plan["fighters"]
    require(isinstance(fighters, dict) and all(identifier(c) for c in fighters), "fighter ids")
    ids = set(fighters)
    require(len({c.lower() for c in ids}) == len(ids), "fighter filename collision")
    mode = plan["scope"]
    require((mode == "pilots" and ids == PILOTS) or (mode == "veterans" and ids == VETERANS) or
            (mode == "extended" and ids > VETERANS), "roster does not match scope")


def schedule(plan, folder):
    validate(plan)
    for code, fighter in sorted(plan["fighters"].items()):
        for case in cases(fighter, mirror_dash=plan.get("mirror_dash", False)):
            name = f"{code}/{case.name}"
            text, checksum, pads = encode(case.changes, plan["frames"])
            reference = case.source if code in VETERANS else "newcomer"
            header = dict(schema=SCHEMA, fighter=code, case=case.name, frames=plan["frames"],
                          setup=case.setup, stage=plan["stage"], damage=case.damage,
                          fixed_hit=plan["fixed_hit"] if case.setup == "fixed-hit" else None,
                          script=checksum)
            yield folder / name, case, text, pads, header, plan["references"][reference]


def prepare(plan, folder):
    validate(plan)
    folder.mkdir(parents=True, exist_ok=False)
    for base, case, text, _, header, ref in schedule(plan, folder):
        base.mkdir(parents=True)
        (base / "input.txt").write_bytes(text.encode("ascii"))
        guide = dict(header=header, reference=ref, candidate=plan["candidate"], expected_events=case.events)
        (base / "request.json").write_text(json.dumps(guide, indent=2) + "\n", encoding="utf-8")


def frame(row, t, held, role):
    at = f"frame {t} {role}"
    require(isinstance(row, dict) and set(row) == FIELDS, f"{at} fields")
    require(integer(row["frame"], t, t), f"{at} frame number")
    require(row["pads"] == held and all(type(v) is int for v in row["pads"]), f"{at} applied pads")
    for field in NUMBERS:
        v = row[field]
        require(type(v) in (int, float) and math.isfinite(v), f"{at} {field} must be finite")
    require(row["damage"] >= 0, f"{at} negative damage")
    require(integer(row["facing"], -1, 1) and row["facing"], f"{at} facing")
    for field in ("grounded", "actionable"):
        require(type(row[field]) is bool, f"{at} {field}")
    require(identifier(row["action"]) and row["phase"] in ("ready", "startup", "active", "recovery"),
            f"{at} action or phase")
    events = row["events"]
    require(isinstance(events, list) and all(identifier(e) for e in events) and len(set(events)) == len(events),
            f"{at} events")


def dash_evidence(rows, start):
    # Applied inputs are already checked against the generated script.
    sign = 1 if rows[start]["pads"][1] > 0 else -1
    release = next(r["frame"] for r in rows[start:] if not r["pads"][1])
    require(all(r["grounded"] for r in rows), "dash left ground")
    # One stick hold and release requests exactly one of each transition.
    # A matching pair can otherwise hide stale events or reuse a second dash.
    edges = [[r["frame"] for r in rows if e in r["events"]] for e in ("dash", "run", "stop")]
    require(all(len(edge) == 1 for edge in edges), "dash/run/stop timing: repeated transition")
    dash, run, stop = (edge[0] for edge in edges)
    require(start <= dash < run < release <= stop, "dash/run/stop timing")
    require(rows[start - 1]["actionable"] and all(r["facing"] == sign and r["vx"] == 0
            and r["x"] == rows[0]["x"] for r in rows[:start]), "dash setup")
    # Permit delayed startup, but count only the reported dash as dash motion.
    for begin, end in ((dash, run), (run, release)):
        segment = rows[begin:end]
        require(all(r["vx"] * sign >= 0 for r in segment) and
                any(r["vx"] * sign > 0 and (r["x"] - rows[r["frame"] - 1]["x"]) * sign > 0
                    for r in segment) and
                (segment[-1]["x"] - rows[begin - 1]["x"]) * sign > 0, "dash/run direction")
    require(all(r["vx"] * sign >= 0 for r in rows[start:dash]), "reversed before dash")
    require(all(row["vx"] * sign >= 0 for row in rows[release:]), "reversed after release")
    require(all((b["x"] - a["x"]) * sign >= 0 for a, b in zip(rows, rows[1:])),
            "position reversed during grounded run")
    require(rows[release - 1]["vx"] * sign > 0 and rows[-1]["vx"] == 0 and
            rows[-1]["x"] == rows[-2]["x"] and rows[-1]["actionable"], "incomplete stop")


def fixed_hit(rows, case, trigger):
    # One attack against a neutral target. Contact and launch can share a
    # tick, or hitlag can separate them. Do not use motion before launch.
    hits = [r["frame"] for r in rows if "hit" in r["events"]]
    launches = [r["frame"] for r in rows if "launch" in r["events"]]
    require(len(hits) == len(launches) == 1 and trigger <= hits[0] <= launches[0],
            "expected one hit and one launch after attack")
    hit, launch = hits[0], launches[0]
    require(all(r["damage"] == case.damage for r in rows[:hit]) and
            rows[hit]["damage"] > case.damage and
            all(r["damage"] == rows[hit]["damage"] for r in rows[hit:]),
            "fixed hit did not connect exactly once at contact")
    require(all(r["x"] == rows[0]["x"] and r["y"] == rows[0]["y"] and
                not r["vx"] and not r["vy"] for r in rows[:hit]),
            "target moved before fixed hit")
    # As with slides, accept movement on the event or first physics tick.
    # Displacement must agree with the velocity on at least one axis.
    require(any((r[axis] - rows[r["frame"]-1][axis]) * r["v" + axis] > 0
                for r in rows[launch:launch+2] for axis in ("x", "y")),
            "no motion at launch")
    return hit


def evidence(rows, case):
    # Only run this after comparing both sides. Errors in a changed candidate
    # must identify the first mismatching field, even if that breaks an event.
    first_input = next(r["frame"] for r in rows if any(r["pads"]))
    events = (ev for row in rows[first_input:] for ev in row["events"])
    for event in case.events:
        require(event in events, f"missing ordered event {event}")
    require(rows[0]["damage"] == case.damage, "initial damage")
    if case.source == "moves":
        phases = [r["phase"] for r in rows]
        require(phases[0] == phases[-1] == "ready" and "active" in phases and rows[-1]["actionable"],
                "move has no complete timing window")
        first = next(i for i, p in enumerate(phases) if p != "ready")
        last = max(i for i, p in enumerate(phases) if p != "ready")
        require(first >= first_input and "ready" not in phases[first:last] and
                any(case.events[0] in r["events"] for r in rows[first:last + 1]), "unrelated action window")
        return
    after = rows[first_input:]
    origin = rows[first_input - 1]
    horizontal = any(r["x"] != origin["x"] for r in after) and any(r["vx"] for r in after)
    vertical = any(r["y"] != origin["y"] for r in after) and any(r["vy"] for r in after)
    require(horizontal or vertical, "stationary movement trace")
    if case.name in {"dash-run-stop", "dash-run-stop-left"} and case.setup != "standing":
        dash_evidence(rows, first_input)
    if case.setup == "fixed-hit":
        return fixed_hit(rows, case, first_input)
    if case.name in {"dash-run-stop", "dash-dance", "perfect-pivot", "rar", "run-jump", "waveland"}:
        require(horizontal, "no horizontal motion")
    if case.name.startswith(("land-", "wavedash-")) or case.name in {
            "short-hop", "full-hop", "double-jump", "fall", "fast-fall", "waveland", "run-jump", "rar"}:
        require(vertical and any(not r["grounded"] for r in after), "no airborne interval")
        if case.name != "rar":
            require(any(not a["grounded"] and b["grounded"] for a, b in zip(after, after[1:])),
                    "no landing observed")
    if case.name == "fast-fall":
        # This script has one downward pulse. A jump alone cannot establish
        # a successful fast fall, even if both exporters emit identical labels.
        down = next(r["frame"] for r in after if r["pads"][2] < 0)
        fast, land = (next(r["frame"] for r in after if e in r["events"])
                      for e in ("fast-fall", "land"))
        require(down <= fast < land, "fast-fall before down input or after contact")
        require(all(not r["grounded"] for r in rows[down:land]) and rows[land]["grounded"],
                "fast-fall landing transition")
        require(rows[fast]["vy"] < 0, "fast-fall not descending")
    if case.name.startswith("wavedash-") or case.name == "waveland":
        sign = -1 if case.name.endswith("left") else 1
        require(horizontal and (rows[-1]["x"] - origin["x"]) * sign > 0, "wrong slide direction")
        # These scripts press the right trigger once while aiming diagonally.
        # A completed jump followed by walking in the right direction is not
        # a wavedash. A dodge and its contact may share an exported tick.
        trigger = next(r["frame"] for r in after if r["pads"][6] > 0)
        dodge, slide = (next(r["frame"] for r in after if e in r["events"])
                        for e in case.events[-2:])
        require(trigger <= dodge <= slide, "slide before diagonal dodge input")
        require(rows[slide]["grounded"] and all(not r["grounded"] for r in rows[dodge:slide]),
                "slide does not coincide with contact")
        require(slide > first_input and not rows[slide-1]["grounded"],
                "no air before slide")
        # Some exporters report movement on the first physics tick after
        # contact. A walk later in the recording cannot establish a slide.
        require(any(r["grounded"] and r["vx"] * sign > 0 and
                    (r["x"] - rows[r["frame"]-1]["x"]) * sign > 0 for r in rows[slide:slide+2]),
                "no grounded slide")


def check_case(case, header, ref, candidate, pads, traces):
    for role, build, trace in zip(("reference", "candidate"), (ref, candidate), traces):
        require(isinstance(trace, dict) and set(trace) == {"header", "rows"}, f"{role} trace fields")
        meta = trace["header"]
        expected = dict(header, role=role, build=build)
        require(isinstance(meta, dict) and set(meta) == set(expected), f"{role} header fields")
        for key, want in expected.items():
            require(type(meta[key]) is type(want) and meta[key] == want, f"{role} header {key}")
        require(isinstance(trace["rows"], list) and len(trace["rows"]) == header["frames"], f"{role} length")
    ref_rows, result = (x["rows"] for x in traces)
    for t, (a, b, held) in enumerate(zip(ref_rows, result, pads, strict=True)):
        frame(a, t, held, "reference")
        frame(b, t, held, "candidate")
        for key in (*NUMBERS, *LABELS):
            if a[key] != b[key]:
                raise ValueError(f"frame {t} field {key} expected {a[key]!r}, got {b[key]!r}")
    return evidence(ref_rows, case)


def compare(plan, folder):
    results = {}
    previous, baseline = None, None
    for base, case, text, pads, header, ref in schedule(plan, folder):
        try:
            require((base / "input.txt").read_bytes() == text.encode("ascii"), "changed script")
            pair = [read(base / f"{side}.json") for side in ("reference", "candidate")]
            hit = check_case(case, header, ref, plan["candidate"], pads, pair)
            if case.setup == "fixed-hit":
                # Both roles already matched exactly. Compare only the shared
                # part across percentages, never the resulting trajectories.
                before = [{k: v for k, v in r.items() if k != "damage"}
                          for r in pair[0]["rows"][:hit]]
                setup = (ref, header["stage"], header["fixed_hit"], text, before)
                if previous == header["fighter"]:
                    require(setup == baseline, "different fixed-hit setup or contact tick")
                else:
                    previous, baseline = header["fighter"], setup
        except (ValueError, OSError, OverflowError) as exc:
            raise ValueError(f"{header['fighter']}/{case.name} {exc}") from exc
        row = results.setdefault(header["fighter"], dict(movement=0, moves=0, move_ids=[], frames=0, differences=0))
        row["frames"] += len(pads)
        if case.source == "moves":
            row["move_ids"].append(case.name.removeprefix("move-"))
            row["moves"] += 1
        else:
            row["movement"] += 1
    return dict(schema=SCHEMA, scope=plan["scope"], candidate=plan["candidate"], fighters=results, accepted=False)


def fixture(executable, image):
    fighter = dict(timing=dict(jump=4, descent=24, attack=20, run=20, turn=3),
                   moves={"example": dict(setup="standing", changes=[[5, 1, "a", 0, 0, 0, 0, 0, 0],
                                                                    [6, 1, "none", 0, 0, 0, 0, 0, 0]])})
    with TemporaryDirectory() as folder:
        args = [executable, image, "120"]
        for case in cases(fighter, mirror_dash=True):
            text, checksum, _ = encode(case.changes, 120)
            path = Path(folder) / (case.name + ".txt")
            path.write_bytes(text.encode("ascii"))
            args.extend([path, checksum])
        subprocess.run(args, check=True, timeout=360)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    commands = ap.add_subparsers(required=True, dest="command")
    for name in ("prepare", "compare"):
        cmd = commands.add_parser(name)
        cmd.add_argument("plan", type=Path)
        cmd.add_argument("folder", type=Path)
    cmd = commands.add_parser("fixture")
    cmd.add_argument("executable", type=Path)
    cmd.add_argument("image", type=Path)
    args = ap.parse_args()
    if args.command == "fixture":
        fixture(args.executable.resolve(), args.image.resolve())
    elif args.command == "prepare":
        prepare(read(args.plan), args.folder)
    else:
        print(json.dumps(compare(read(args.plan), args.folder), indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, OverflowError, subprocess.SubprocessError) as exc:
        sys.exit(f"Motion check failed, {exc}")
