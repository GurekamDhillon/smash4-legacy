"""Compare the paired Legacy and Vanilla session_trial reports, offline.

This audits the synthetic actions and controller inputs in pair.py output.
It cannot verify an actual title, audio contents, launchers or a WAN game.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

from pair import Failed, MASKS, REFUSALS, compare_runs, summary, validate_predictions, validate_timing


def require(ok, message):
    if not ok:
        raise Failed(message)


def landing_counts(rows, mask, frames):
    require(len(rows) == 2, "missing landing counts")
    for slot, row in enumerate(rows):
        manual = bool(mask & (1 << slot))
        require(row["manual"] is manual, "unexpected landing mode")
        auto, good, bad = row["automatic"], row["successes"], row["misses"]
        require(all(type(n) is int and n >= 0 for n in (auto, good, bad)) and
                auto + good + bad == (frames + 7) // 12 and
                (auto == 0 and good and bad if manual else good == bad == 0),
                "landing schedule mismatch")


def collect(report, profile):
    require(report["profile"] == profile and report["compare"] is True and
            report["quick"] is False and report["task10_accepted"] is False and
            report["scope"] == "synthetic two-process ENet loopback with wall-clock delay",
            "need full synthetic --compare reports")
    require(re.fullmatch("[0-9a-f]{40}", report["revision"]) and
            report["protocol"] == "0x5304" and report["descriptor_format"] == 4 and
            type(report["off_first"]) is bool and type(report["listener"]) is int and
            report["listener"] in (0, 1), "unexpected build or listener")
    refused = set(REFUSALS) if profile == "legacy" else {"profile_mismatch", "desync"}
    result = {}
    by_delay = {}
    by_seat = {}
    for run in report["runs"]:
        mode = run["test"]
        if mode in REFUSALS:
            require(mode in refused and run["refused_by_both"] is True, "unexpected rejection")
            refused.remove(mode)
            continue
        ms, game = run["one_way_ms"], run["game"]
        key = (ms, game, mode)
        require(type(ms) is int and ms in MASKS and type(game) is int and key not in result
                and mode in ("play", "noearly"), "bad trial or duplicate")
        mask = MASKS[ms] if profile == "legacy" else 0
        peers = run["peers"]
        require(all(type(run[k]) is int for k in ("manual_mask", "listener", "differences")) and
                run["profile"] == profile and run["listener"] == report["listener"] and
                run["manual_mask"] == mask and len(peers) == 2 and run["differences"] == 0
                and run["transcripts_equal"] is True, "unmatched trial")
        frames = peers[0]["count"]
        require(type(frames) is int and 60 <= frames <= 10000, "invalid frame count")
        for p in peers:
            require((p["count"], p["game"], p["manual_mask"]) == (frames, game, mask),
                    "peer settings differ")
            validate_timing(p)
            validate_predictions(p, mode)
            require(p["checksums"] and 5 * frames <= p["audio_blocks"] <= 6 * frames,
                    "missing checksum or incomplete audio")
        if ms:
            require(any(p["rewinds"] for p in peers), "no delayed correction")
            require(mode != "play" or any(p["early"] for p in peers), "unused provisional input")
        require(run["summary"] == summary(peers), "trial totals differ")
        scripts = run["script_sha256"]
        actions = run["actions_sha256"]
        require(isinstance(scripts, list) and len(scripts) == 2 and
                all(re.fullmatch("[0-9a-f]{64}", x) for x in scripts + [actions]),
                "missing scripts or actions")
        empty = hashlib.sha256(bytes(4 * frames)).hexdigest()
        if profile == "vanilla":
            require(actions == empty and run["synthetic_landings"] == [],
                    "Legacy action or landing in Vanilla")
        else:
            require(actions != empty, "missing Legacy actions")
            landing_counts(run["synthetic_landings"], mask, frames)
            for slot, counts in enumerate(run["synthetic_landings"]):
                condition = slot, counts["manual"]
                require(by_seat.setdefault(condition, counts) == counts,
                        f"slot {slot} landings changed with delay or partner settings")
        outcome = (actions, run["synthetic_landings"])
        require(by_delay.setdefault(ms, outcome) == outcome, "actions or landings changed on replay")
        result[key] = (frames, tuple(scripts), "channels_sha256" in run)
    modes = ("noearly", "play") if report["off_first"] else ("play", "noearly")
    order = [(ms, game, mode) for ms in MASKS for mode in modes
             for game in ((1, 2) if ms == 80 else (1,))]
    require(not refused and list(result) == order, "missing or out of order trial")
    require(compare_runs(report["runs"]) == report["comparisons"], "mismatched pairs")
    for mode in ("play", "noearly"):
        group = [p for r in report["runs"] if r["test"] == mode for p in r["peers"]]
        require(report["summary"][mode] == summary(group), "aggregate totals differ")
    return result


def compare(legacy, vanilla):
    for k in ("revision", "listener", "off_first", "platform"):
        require(legacy[k] == vanilla[k], "different " + k)
    left = collect(legacy, "legacy")
    right = collect(vanilla, "vanilla")
    require(left == right and len(set(left.values())) == 1, "different frame counts or scripts")
    return dict(revision=legacy["revision"], listener=legacy["listener"],
                action_channels_checked=all(v[2] for v in left.values()),
                games_per_profile=len(left), confirmed_frames_per_profile=sum(v[0] for v in left.values()),
                scope="synthetic profile isolation", gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("legacy", type=Path)
    parser.add_argument("vanilla", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(compare(*(json.loads(p.read_text("utf8")) for p in (args.legacy, args.vanilla)))))
    except (OSError, Failed, KeyError, ValueError, TypeError, IndexError) as exc:
        sys.exit("Profile comparison failed: " + str(exc))
