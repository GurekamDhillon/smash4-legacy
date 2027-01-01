"""Two independent ENet processes. No LAN, user identity, hardware or outbox.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from pathlib import Path
import argparse
import hashlib
import json
import re
import secrets
import subprocess
import sys
import tempfile
import threading

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "rollback"))
from peers import IMAGE, EXT, Failed, scripts, check_frame

OUT = HERE.parents[1] / "build/session"
REFUSALS = {"mismatch": "setup", "lcancel_mismatch": "lcancel",
            "profile_mismatch": "profile", "desync": "state"}
MASKS = {0: 0, 40: 3, 80: 1, 120: 2}
PREDICTIONS = ("first_predictions", "first_early", "prediction_matches", "repeat_matches",
               "rescued", "introduced", "both_missed")
FIELDS = ("game", "count", "rewinds", "replayed", "max_depth", "stalls", "early",
          "checksums", "samples", "ping_us", "audio_blocks", "ticks", "elapsed_us", "advance_us",
          "rewind_tick_us", "stalled_tick_us", "max_advance_us", "late_ticks", "late_stalls", "max_late_us",
          "manual_mask", "speculative") + PREDICTIONS + ("rewind_stalls", "rewind_stall_us", "max_streak")


def finish(child):
    if child.poll() is None:
        child.kill()
    child.wait(timeout=10)
    child.stdout.close()
    child.stderr.close()
    if child.stdin:
        child.stdin.close()


def terminal(child):
    """Read only the terminal control run. Keep both sockets alive until then."""
    records = []
    for line in child.stdout:
        records.append(line)
        if line.startswith("REFUSED "):
            break
    return "".join(records)


def open_pair(paths, delay, count, games, mode, revision, bins=OUT, profile="legacy", listener=0):
    if listener not in (0, 1):
        raise Failed("invalid listener seat")
    token = secrets.token_hex(16)
    content = hashlib.sha256(IMAGE.read_bytes()).hexdigest()
    with ExitStack() as stack:
        children, port = [], 0
        control = mode in REFUSALS
        for slot in (listener, 1-listener):
            path = paths[slot]
            p = subprocess.Popen([bins / ("session_trial" + EXT), IMAGE, path, str(slot), str(port),
                                  str(delay), str(count), str(games), mode, content, token, profile],
                                 stdin=subprocess.PIPE if control else subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="ascii")
            children.append(p)
            stack.callback(finish, p)
            timer = threading.Timer(60 + games * (30 + count * .05), p.kill)
            timer.daemon = True
            timer.start()
            stack.callback(timer.cancel)
            line = p.stdout.readline().strip()
            if (not re.fullmatch(r"PORT [0-9]+ [0-9a-f]{40} (legacy|vanilla) 5304 4", line)
                    or line.split()[2:4] != [revision, profile]):
                raise Failed(f"slot {slot} did not bind on the requested profile and headless revision")
            port = int(line.split()[1])
            if not 1 <= port <= 65535:
                raise Failed("invalid ephemeral port")
        # Keep all subsequent verification in player order, even when P2 listened.
        if listener == 1:
            children.reverse()
        with ThreadPoolExecutor(max_workers=2) as pool:
            prefix = list(pool.map(terminal, children)) if control else ["", ""]
            suffixes = list(pool.map(lambda p: p.communicate("Q" if control else None), children))
            results = [(a + b, err) for a, (b, err) in zip(prefix, suffixes)]
        for slot, (p, (data, err)) in enumerate(zip(children, results)):
            if p.returncode:
                raise Failed(f"{delay} ms {mode}, slot {slot}, exit {p.returncode}: "
                             + " | ".join(e[-300:] for _, e in results))
        return [data.splitlines() for data, err in results]


def validate_timing(r):
    """Reject impossible session timing summaries. Stall and rewind costs can overlap."""
    ticks, stalls, rewinds = r["ticks"], r["stalls"], r["rewinds"]
    elapsed, advance, peak = r["elapsed_us"], r["advance_us"], r["max_advance_us"]
    late, late_stalls, max_late = r["late_ticks"], r["late_stalls"], r["max_late_us"]
    depth, replayed = r["max_depth"], r["replayed"]
    if (any(type(r[k]) is not int or r[k] < 0 for k in FIELDS)
            or not r["count"] or r["count"] + stalls > ticks or rewinds > ticks
            or depth > 7 or bool(rewinds) != bool(depth)
            or not max(0, depth + rewinds - 1) <= replayed <= depth * rewinds
            or not peak <= advance <= min(elapsed, ticks * peak)
            or not max(0, stalls + late - ticks) <= late_stalls <= min(stalls, late)
            or late > ticks or max_late > elapsed
            or bool(late) != (max_late * 60 >= 1001000)):
        raise Failed("invalid timing measurements")
    streak = r["max_streak"]
    if streak > stalls or stalls > streak * (ticks - stalls + 1):
        raise Failed("impossible consecutive stall count")
    # Each advance belongs to exactly one cell. Checking just row and column
    # totals can hide impossible overlap or double-counted work.
    both, cost = r["rewind_stalls"], r["rewind_stall_us"]
    rewind_us, stall_us = r["rewind_tick_us"], r["stalled_tick_us"]
    cells = ((both, cost), (rewinds - both, rewind_us - cost),
             (stalls - both, stall_us - cost),
             (ticks - rewinds - stalls + both, advance - rewind_us - stall_us + cost))
    if any(n < 0 or not 0 <= us <= n * peak for n, us in cells) or max(us for _, us in cells) < peak:
        raise Failed("invalid timing overlap")


def validate_predictions(r, mode):
    """Count initial guesses exactly once. Replays can add work, never extra outcomes."""
    keys = PREDICTIONS + ("count", "speculative", "early", "replayed", "samples")
    if any(type(r.get(k)) is not int or r[k] < 0 for k in keys):
        raise Failed("missing or invalid prediction counters")
    total, early, hits, repeat, rescued, introduced, missed = (r[k] for k in PREDICTIONS)
    if (not total <= r["speculative"] <= total + r["replayed"] or total > r["count"]
            or not early <= r["early"] <= early + r["speculative"] - total
            or (r["replayed"] and not total)
            or early > total or rescued + introduced > early or hits < rescued or repeat < introduced
            or hits + introduced + missed != total or repeat + rescued + missed != total
            or (mode == "noearly" and (r["samples"] or r["early"]))
            or (mode == "play" and not r["samples"])):
        raise Failed("inconsistent confirmed prediction counts")


def summary(peers):
    """Aggregate counts, not per-peer percentages. No guesses means no rate."""
    if not peers:
        raise Failed("no peer data")
    keys = PREDICTIONS + ("count", "speculative", "early", "samples", "rewinds", "replayed", "stalls",
                          "advance_us", "rewind_tick_us", "late_ticks", "late_stalls", "rewind_stalls",
                          "stalled_tick_us", "rewind_stall_us")
    data = {k: sum(r[k] for r in peers) for k in keys}
    data["max_depth"] = max(r["max_depth"] for r in peers)
    data["max_streak"] = max(r["max_streak"] for r in peers)
    data["stalls_without_rewind"] = data["stalls"] - data["rewind_stalls"]
    data["stall_only_us"] = data["stalled_tick_us"] - data["rewind_stall_us"]
    data["net_rescued"] = data["rescued"] - data["introduced"]
    n = data["first_predictions"]
    data["prediction_match_rate"] = data["prediction_matches"] / n if n else None
    data["repeat_match_rate"] = data["repeat_matches"] / n if n else None
    return data


def action_channels(actions):
    """The trial packs two buffered presses followed by two landing/flash bytes."""
    packed = b"".join(x.to_bytes(4, "little") for x in actions)
    return [hashlib.sha256(packed[i::4]).hexdigest() for i in range(4)]


def check_channels(runs):
    """Compare the same seat across delays, including changes to its partner's setting."""
    seen = {}
    for run in runs:
        if run["test"] in REFUSALS:
            continue
        channels = run.get("channels_sha256")
        if not isinstance(channels, list) or len(channels) != 4 or not all(
                isinstance(h, str) and re.fullmatch("[0-9a-f]{64}", h) for h in channels):
            raise Failed("missing or invalid action channels")
        count = run["peers"][0]["count"]
        empty = hashlib.sha256(bytes(count)).hexdigest()
        automatic = hashlib.sha256(bytes(n % 12 == 5 for n in range(1, count+1))).hexdigest()
        for i, digest in enumerate(channels):
            if run["profile"] == "vanilla" and digest != empty:
                raise Failed("Legacy action channel in Vanilla")
            # The press buffer is constant. Only the landing byte depends
            # on this seat's manual mode, never on the other seat's mode.
            manual = i >= 2 and bool(run["manual_mask"] & (1 << (i-2)))
            if i >= 2 and run["profile"] == "legacy":
                if manual and digest in (empty, automatic):
                    raise Failed("missing manual landing action channel")
                if not manual and digest != automatic:
                    raise Failed("incorrect automatic landing action channel")
            key = i, manual
            if seen.setdefault(key, digest) != digest:
                raise Failed(f"slot {i%2} action channel {i} changed at {run['one_way_ms']}ms game {run['game']}")


def compare_runs(runs):
    """Use the same scripted input and offline reference. Wall-clock scheduling can differ."""
    pairs = {}
    for run in runs:
        mode = run["test"]
        if mode in REFUSALS:
            continue
        key = (run["one_way_ms"], run["game"])
        pair = pairs.setdefault(key, {})
        if mode not in ("play", "noearly") or mode in pair:
            raise Failed("unexpected or duplicate comparison run")
        pair[mode] = run
    if set(pairs) != {(ms, 1) for ms in MASKS} | {(80, 2)}:
        raise Failed("incomplete comparison matrix")
    comparisons = []
    for (ms, game), pair in sorted(pairs.items()):
        if set(pair) != {"play", "noearly"}:
            raise Failed("missing paired run")
        on, off = pair["play"], pair["noearly"]
        if len(on["peers"]) != 2 or len(off["peers"]) != 2:
            raise Failed("missing peer in comparison")
        for key in ("profile", "listener", "manual_mask", "script_sha256", "actions_sha256"):
            if on[key] != off[key]:
                raise Failed(f"comparison differs in {key} at {ms}ms game {game}")
        for a, b in zip(on["peers"], off["peers"]):
            if a["count"] != b["count"] or a["audio_blocks"] != b["audio_blocks"]:
                raise Failed("comparison output count differs")
        comparisons.append({"one_way_ms": ms, "game": game, "manual_mask": on["manual_mask"],
                            "on": on["summary"], "off": off["summary"],
                            "on_minus_off": {k: on["summary"][k] - off["summary"][k]
                                             for k in ("rewinds", "replayed", "stalls", "rewind_tick_us",
                                                       "rewind_stalls", "late_stalls", "max_streak",
                                                       "stalls_without_rewind", "rewind_stall_us", "stall_only_us")}})
    if any("channels_sha256" in r for r in runs):
        check_channels(runs)
    return comparisons


def tick_costs(rows, result):
    """Reconcile every native tick before describing the full advance cost by depth."""
    keys = ("ticks", "rewinds", "stalls", "replayed", "max_depth", "advance_us", "max_advance_us",
            "rewind_tick_us", "stalled_tick_us", "rewind_stalls", "rewind_stall_us", "max_streak",
            "late_ticks", "late_stalls", "max_late_us")
    totals = dict.fromkeys(keys, 0)
    groups = {}
    streak = 0
    for index, (game, tick, depth, stall, cost, late) in enumerate(rows, 1):
        if (game != result["game"] or tick != index or not 0 <= depth <= 7
                or stall not in (0, 1) or cost < 0 or late < 0):
            raise Failed("invalid session tick order or value")
        totals["ticks"] += 1
        totals["rewinds"] += depth > 0
        totals["replayed"] += depth
        totals["max_depth"] = max(totals["max_depth"], depth)
        totals["stalls"] += stall
        streak = streak + 1 if stall else 0
        totals["max_streak"] = max(totals["max_streak"], streak)
        totals["advance_us"] += cost
        totals["max_advance_us"] = max(totals["max_advance_us"], cost)
        totals["stalled_tick_us"] += cost * stall
        if depth:
            totals["rewind_tick_us"] += cost
            totals["rewind_stalls"] += stall
            totals["rewind_stall_us"] += cost * stall
        if late * 60 >= 1001000:
            totals["late_ticks"] += 1
            totals["late_stalls"] += stall
        totals["max_late_us"] = max(totals["max_late_us"], late)
        groups.setdefault(depth, []).append((cost, tick))
    for key in keys:
        if result[key] != totals[key]:
            raise Failed("tick records disagree with " + key)
    by_depth = {}
    for depth, samples in sorted(groups.items()):
        costs = sorted(cost for cost, tick in samples)
        n = len(costs)
        misses = [tick for cost, tick in samples if cost >= 12000]
        by_depth[str(depth)] = {
            "samples": n, "p50": costs[(n * 50 - 1) // 100], "p95": costs[(n * 95 - 1) // 100],
            "p99": costs[(n * 99 - 1) // 100], "max": costs[-1],
            "at_or_over_12000": len(misses), "first_miss_tick": misses[0] if misses else None}
    return by_depth


def verify(lines, expected, games, slot, mode):
    completed = []
    samples = []
    actions = []
    position = 0
    for line in lines:
        words = line.split()
        if not words:
            raise Failed("empty record")
        if words[0] == "H" and len(words) >= 3 and int(words[1]) == len(completed) + 1:
            check_frame(words[2:-1], expected, slot, position)
            if not re.fullmatch("[0-9A-F]{8}", words[-1]):
                raise Failed("missing action result")
            actions.append(int(words[-1], 16))
            position += 1
        elif words[0] == "T" and len(words) == 7 and position == len(expected):
            samples.append(tuple(map(int, words[1:])))
        elif words[0] == "DONE" and len(words) == len(FIELDS) + 3:
            result = dict(zip(FIELDS, map(int, words[1:-2])))
            validate_timing(result)
            validate_predictions(result, mode)
            if (position != len(expected) or result["count"] != position or result["game"] != len(completed) + 1
                    or not 0 <= result["max_depth"] <= 7 or not result["checksums"]
                    or not 5 * position <= result["audio_blocks"] <= 6 * position):
                raise Failed("incomplete or out-of-order report")
            if not re.fullmatch("[0-9a-f]{64}", words[-2]) or not re.fullmatch("[0-9a-f]{32}", words[-1]):
                raise Failed("missing transcript or game identity")
            result["advance_us_by_depth"] = tick_costs(samples, result)
            samples = []
            completed.append((result, words[-2:], actions))
            actions = []
            position = 0
        else:
            raise Failed("unrecognized session record")
    if samples or position or len(completed) != games or len({pair[1] for _, pair, _ in completed}) != games:
        raise Failed("wrong number of games or reused game identity")
    return completed


def check_landings(actions, ms):
    """Check both fighters' confirmed landing events and every flash sample."""
    mask = MASKS[ms]
    players = []
    for slot in range(2):
        manual = bool(mask & (1 << slot))
        counts = [0, 0, 0, 0]
        last = 0
        for n, action in enumerate(actions, 1):
            sample = (action >> (16 + slot * 8)) & 255
            event = sample & 3
            age = (n - 5) % 12
            if age == 0:
                if event not in ((2, 3) if manual else (1,)):
                    raise Failed(f"wrong L-cancel mode for slot {slot} at {n}")
                last = event
                counts[event] += 1
            elif event:
                raise Failed("extra L-cancel event")
            level = min(4, max(0, 10 - age)) if last in (2, 3) else 0
            expected = event | (level << 2) | (32 if level and last == 3 else 0)
            if sample != expected:
                raise Failed(f"wrong L-cancel flash for slot {slot} at {n}")
        if manual and not (counts[2] and counts[3]):
            raise Failed("missing manual success or miss")
        players.append(dict(manual=manual, automatic=counts[1], successes=counts[2], misses=counts[3]))
    return players


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--frames", type=int, default=300)
    ap.add_argument("--profile", choices=("legacy", "vanilla"), default="legacy")
    ap.add_argument("--listener", type=int, choices=(0, 1), default=0,
                    help="player slot that listens first on loopback (0=P1, 1=P2)")
    matrix = ap.add_mutually_exclusive_group()
    matrix.add_argument("--quick", action="store_true",
                    help="test profile rejection and one delayed two-game direct session")
    matrix.add_argument("--compare", action="store_true",
                        help="pair early inputs on and off at 0, 40, 80 and 120 ms, including the 80 ms rematch")
    ap.add_argument("--off-first", action="store_true", help="reverse the arm order of each --compare pair")
    ap.add_argument("--report", required=True, type=Path)
    ap.add_argument("--bin-dir", type=Path, default=OUT, help="folder with session_trial")
    ap.add_argument("--headless-dir", type=Path, help="folder with the reference headless program")
    args = ap.parse_args()
    if args.off_first and not args.compare:
        ap.error("--off-first requires --compare")
    if not 60 <= args.frames <= 10000 or args.report.exists():
        ap.error("use a new report and 60 to 10000 frames")
    runs = []
    with tempfile.TemporaryDirectory() as tmp:
        paths, meta, expected = scripts(Path(tmp), args.frames, args.headless_dir or args.bin_dir / "driver")
        cases = [(0, 1, "profile_mismatch")]
        if args.quick:
            cases.append((80, 2, "play"))
        else:
            if args.profile == "legacy":
                cases.extend([(0, 1, "mismatch"), (0, 1, "lcancel_mismatch")])
            cases.append((0, 1, "desync"))
            for ms in MASKS:
                games = 2 if ms == 80 else 1
                modes = ("play", "noearly") if args.compare else ("play",)
                for mode in (reversed(modes) if args.off_first else modes):
                    cases.append((ms, games, mode))
            if not args.compare:
                cases.append((80, 1, "noearly"))
        for ms, games, mode in cases:
            scripts_used = [hashlib.sha256(path.read_bytes()).hexdigest() for path in paths]
            logs = open_pair(paths, ms, args.frames, games, mode, meta["revision"], args.bin_dir,
                             args.profile, args.listener)
            if mode in REFUSALS:
                expected_msg = "REFUSED " + REFUSALS[mode]
                if not all(lines and lines[-1] == expected_msg and
                           (mode == "desync" or lines == [expected_msg]) for lines in logs):
                    raise Failed("a control did not reject its injected fault")
                runs.append({"test": mode, "refused_by_both": True})
                print(f"PASS both peers rejected {mode}", flush=True)
                continue
            left, right = [verify(log, expected, games, slot, mode) for slot, log in enumerate(logs)]
            if any(a[1] != b[1] for a, b in zip(left, right)):
                raise Failed("peer transcripts or game identities disagree")
            for (a, _, actions), (b, _, other_actions) in zip(left, right):
                if actions != other_actions:
                    raise Failed("peers reported different confirmed actions")
                mask = MASKS[ms] if args.profile == "legacy" else 0
                if a["manual_mask"] != mask or b["manual_mask"] != mask:
                    raise Failed("reported L-cancel settings differ from requested profile")
                if args.profile == "vanilla":
                    if any(actions):
                        raise Failed("Vanilla applied Legacy actions")
                    landings = []
                else:
                    landings = check_landings(actions, ms)
                if ms and not (a["rewinds"] + b["rewinds"]):
                    raise Failed("delay failed to exercise rollback")
                if ms and mode == "play" and not (a["early"] + b["early"]):
                    raise Failed("provisional input never used")
                runs.append({"test": mode, "one_way_ms": ms, "game": a["game"], "peers": [a, b],
                             "summary": summary([a, b]), "profile": args.profile, "listener": args.listener,
                             "manual_mask": mask,
                             "script_sha256": scripts_used,
                             "channels_sha256": action_channels(actions),
                             "actions_sha256": hashlib.sha256(b"".join(x.to_bytes(4, "little") for x in actions)).hexdigest(),
                             "synthetic_landings": landings, "transcripts_equal": True, "differences": 0})
                print(f"PASS {args.profile} {ms}ms {mode} game {a['game']}, 2 x {args.frames}, "
                      f"rewinds {a['rewinds']}/{b['rewinds']}, depth {a['max_depth']}/{b['max_depth']}", flush=True)
    comparisons = compare_runs(runs) if args.compare else []
    totals = {mode: summary([p for r in runs if r["test"] == mode for p in r["peers"]])
              for mode in ("play", "noearly") if any(r["test"] == mode for r in runs)}
    with args.report.open("x", encoding="utf-8") as f:
        json.dump({"scope": "synthetic two-process ENet loopback with wall-clock delay",
                   "revision": meta["revision"], "platform": meta["platform"],
                   "profile": args.profile, "listener": args.listener, "protocol": "0x5304", "descriptor_format": 4,
                   "quick": args.quick, "compare": args.compare, "off_first": args.off_first,
                   "comparisons": comparisons, "summary": totals,
                   "task10_accepted": False, "runs": runs}, f, indent=2)
        f.write("\n")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError, Failed) as exc:
        sys.exit(f"Session incomplete: {exc}")
