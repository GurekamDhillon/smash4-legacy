"""Pair complete PC match receipts. Never launch a runner or authorize release."""
import argparse
import json
import re
import statistics
from pathlib import Path

# Required Windows controls. A new independently runnable build must be added
# here as well as to the signed discovery inventory. An installer alone is not
# evidence that an advertised second runtime is available.
CONTROLS = {"smash4pc": "stock", "cemu": "stock", "4glory-poyo": "stock",
            "4glory-4xm": "mod"}
CACHE = ("cold", "warm")
ROUNDS = 14
MIN_TICKS = 3600
TARGET = 20
PIN = re.compile(r"[a-f0-9]{64}")
MIN_VERSION = (0, 3, 18)
MOD_VERSION = "1.8.2"


def need(condition, reason):
    if not condition:
        raise ValueError(reason)


def obj(value, keys):
    need(type(value) is dict and set(value) == set(keys.split()), "record fields")
    return value


def pin(value):
    need(type(value) is str and PIN.fullmatch(value) and int(value, 16), "missing evidence digest")
    return value


def number(value):
    return type(value) is int and 0 < value <= 1_000_000_000


def version(value):
    need(type(value) is str and re.fullmatch(r"(?:0|[1-9][0-9]{0,4})(?:\.(?:0|[1-9][0-9]{0,4})){2}", value),
         "invalid 4Glory version")
    return tuple(map(int, value.split(".")))


def match_partner(controls, interop):
    """Bind the actual timed runtimes to tested peers before the live release check."""
    for key, data in controls.items():
        if key.startswith("4glory-"):
            need(data["version"] == interop["version"] and data["exe"] == interop["builds"][data["backend"]],
                 "benchmark and crossplay require identical 4Glory versions and executables")


def percentile(hist, q, expected):
    """Nearest rank on a compact, sorted [microseconds, count] histogram."""
    need(type(hist) is list and hist, "empty measurement")
    count = last = 0
    answer = None
    for row in hist:
        need(type(row) is list and len(row) == 2 and all(map(number, row)), "invalid measurement")
        us, n = row
        need(last < us, "unordered timings")
        last = us
        count += n
        if answer is None and 100 * count >= q * expected:
            answer = us
    need(count == expected, "sample count")
    return answer


def sample(row, mode, cache, machine, seen):
    obj(row, "exe machine settings scene input output trace mode cache rendered ticks presses "
             "correct interpolated speed_percent work_us present_us button_us")
    need(row["rendered"] is True and row["correct"] is True and row["interpolated"] is False
         and type(row["speed_percent"]) is int and row["speed_percent"] == 100, "invalid match scope")
    need(row["mode"] == mode and row["cache"] == cache and row["machine"] == machine,
         "unmatched host, profile or cache")
    for key in ("exe", "settings", "scene", "input", "output", "trace"):
        pin(row[key])
    need(row["trace"] not in seen, "reused trace")
    seen.add(row["trace"])
    ticks, presses = row["ticks"], row["presses"]
    need(number(ticks) and ticks >= MIN_TICKS and number(presses) and 30 <= presses <= ticks,
         "short match or missing input probes")
    return [percentile(row["work_us"], 95, ticks), percentile(row["present_us"], 99, ticks),
            percentile(row["button_us"], 95, presses)]


def grade(doc, revision):
    obj(doc, "schema revision scope machine candidate inventory controls")
    need(doc["schema"] == 1 and type(doc["schema"]) is int and doc["scope"] == "real-pc-match"
         and doc["revision"] == revision and type(revision) is str and
         re.fullmatch("[a-f0-9]{40}", revision) and int(revision, 16), "wrong candidate")
    host = pin(doc["machine"])
    candidate = pin(doc["candidate"])
    inventory = doc["inventory"]
    controls = doc["controls"]
    need(type(inventory) is dict and type(controls) is dict and inventory.keys() == controls.keys()
         and CONTROLS.keys() <= inventory.keys(), "missing PC comparator")
    seen = set()
    results = []
    partner_version = None
    for key, kind in inventory.items():
        need(type(key) is str and re.fullmatch(r"[a-z0-9-]{1,48}", key) and kind in ("stock", "mod")
             and CONTROLS.get(key, kind) == kind, "invalid comparator")
        fields = "version exe package rounds"
        if key.startswith("4glory-"):
            fields += " backend"
        if key == "4glory-4xm":
            fields += " modVersion"
        data = obj(controls[key], fields)
        if key.startswith("4glory-"):
            need(version(data["version"]) >= MIN_VERSION and partner_version in (None, data["version"]),
                 "obsolete or inconsistent 4Glory benchmark version")
            partner_version = data["version"]
            need(data["backend"] in ("native", "cemu-poyo") and
                 (key != "4glory-poyo" or data["backend"] == "cemu-poyo") and
                 (key != "4glory-native" or data["backend"] == "native"), "wrong 4Glory backend")
            if key == "4glory-4xm":
                need(data["modVersion"] == MOD_VERSION, "wrong 4xM version")
        need(type(data["version"]) is str and data["version"].strip(), "missing release version")
        pin(data["package"])
        need(pin(data["exe"]) != candidate, "self comparison")
        # A mod or changed ruleset is a workload comparison only. Same-rules
        # comparisons require equal checkpoints and only use the Vanilla profile.
        profile = "vanilla" if kind == "stock" else "legacy"
        rounds = data["rounds"]
        need(type(rounds) is list and len(rounds) == ROUNDS * len(CACHE), "missing paired rounds")
        signature = None
        outcomes = {}
        for cache_index, cache in enumerate(CACHE):
            deltas = [[], [], []]
            for i in range(ROUNDS):
                pair = rounds[cache_index * ROUNDS + i]
                need(type(pair) is list and len(pair) == 2, "missing peer")
                ours, other = pair if i % 2 == 0 else reversed(pair)
                a = sample(ours, profile, cache, host, seen)
                b = sample(other, kind, cache, host, seen)
                need(ours["exe"] == candidate and other["exe"] == data["exe"], "binary changed")
                for row in pair:
                    current = tuple(row[k] for k in ("settings", "scene", "input", "ticks", "presses"))
                    if signature is None:
                        signature = current
                    need(current == signature, "different workload")
                    need(outcomes.setdefault(row["mode"],row["output"]) == row["output"],
                         "inconsistent gameplay across runs")
                if kind == "stock":
                    need(ours["output"] == other["output"], "different confirmed gameplay")
                for series, ours_us, theirs_us in zip(deltas, a, b):
                    series.append(100 * (theirs_us - ours_us) / theirs_us)
            medians = list(map(statistics.median, deltas))
            # For 14 independent pairs the third and twelfth ordered differences
            # give a conservative (>95%) distribution-free median interval.
            low, high = sorted(deltas[0])[2], sorted(deltas[0])[-3]
            won = medians[0] >= TARGET and low > 0 and min(medians[1:]) >= 0
            results.append(dict(control=key, cache=cache, profile=profile, paired=ROUNDS,
                                p95_work_reduction=medians[0], work_interval=[low, high],
                                p99_present_reduction=medians[1], p95_button_reduction=medians[2],
                                target_met=won, same_rules=kind == "stock"))
    return {"target_met": all(r["target_met"] for r in results), "results": results,
            "revision": revision, "scope": doc["scope"], "same_machine": True}


def unique(items):
    data = dict(items)
    need(len(data) == len(items), "duplicate field")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("--revision", required=True)
    args = parser.parse_args()
    try:
        result = grade(json.loads(args.file.read_bytes(), object_pairs_hook=unique), args.revision)
    except (ValueError, OSError, RecursionError):
        raise SystemExit("Missing or invalid PC benchmark evidence")
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if result["target_met"] else 1)
