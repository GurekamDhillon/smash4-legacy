"""Coordinate two muted scripted title peers on loopback. No real-match acceptance."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import asyncio
from contextlib import ExitStack
import json
from pathlib import Path
import re
import secrets
from tempfile import TemporaryDirectory

from direct_session import EXT, FLAGS, check, local_ports

DELAYS = (0, 40, 80, 120)
DEADLINE_NS = 12_000_000
# Corrected output is shared across seats, input modes and network delays.
# Only the session transcript is expected to change with a fresh invitation.
CONFIRMED = ("frames", "controls_digest", "state_digest", "output_digest",
             "swaps", "tv_blocks", "pad_blocks")


def split_recording(path, frames, folder, *, legacy_landing_pilot=False):
    """Materialize the final pad state per seat per tick, as Script::at does."""
    check(path.is_file() and path.stat().st_size <= 16*1024**2, "invalid recording size")
    header = "s4 input script 1"
    buttons = set("a b x y l r zl zr plus minus home up down left right sl sr".split())
    rows = [{}, {}]
    previous = -1
    started = False
    with path.open(encoding="utf-8") as source:
        for line in source:
            body = line.partition("#")[0]
            check(body.isascii(), "non-ASCII input record")
            fields = body.split()
            if not fields:
                continue
            if not started:
                check(fields == header.split(), "invalid recording header")
                started = True
                continue
            check(len(fields) == 10 and re.fullmatch(r"[+]?[0-9]+", fields[0])
                  and re.fullmatch(r"[+]?0*[12]", fields[1]), "invalid frame or player")
            tick, slot = int(fields[0]), int(fields[1])-1
            check(previous <= tick < 2**63, "out-of-order or invalid frame")
            previous = tick
            kind, held = fields[2:4]
            check(kind in ("none", "gamepad", "pro", "gamecube") and
                  (held == "none" or all(b in buttons for b in held.removesuffix("+").split("+"))),
                  "invalid controller or buttons")
            check(all(re.fullmatch(r"[+-]?[0-9]+", v) and (-100 if i < 4 else 0) <= int(v) <= 100
                      for i, v in enumerate(fields[4:])), "invalid pad axis")
            if tick < frames:
                rows[slot][tick] = fields[2:]
    check(all(0 in seat for seat in rows), "both pads required on frame zero")
    kinds = [None, None]
    for tick in sorted(rows[0].keys() | rows[1].keys()):
        for i, seat in enumerate(rows):
            if tick in seat:
                kinds[i] = seat[tick][0]
        check("none" not in kinds and kinds.count("gamepad") < 2, "unaddressable or disconnected pad")
        if legacy_landing_pilot:
            check(tuple(kinds) in (("gamepad", "pro"), ("pro", "pro"), ("gamecube", "gamecube")),
                  "unsupported Legacy landing controller pair")
    paths = []
    for player, seat in enumerate(rows, 1):
        path = folder / f"slot{player}.txt"
        with path.open("x", encoding="ascii", newline="\n") as out:
            print(header, file=out)
            for tick, fields in seat.items():
                print(tick, player, *fields, file=out)
        check(path.stat().st_size <= 4*1024**2, "peer script too large")
        paths.append(path)
    return paths


def commands(binary, image, roots, scripts, frames, stress, full_ticks=False, delay_ms=0, *, overlap=False):
    check(not (full_ticks and overlap), "overlap needs provisional input")
    check(type(delay_ms) is int and delay_ms in DELAYS, "unsupported one-way delay")
    check(not (stress and delay_ms), "fixed delay and stress are separate tests")
    ports = local_ports()
    return [[binary, "--session", "--profile", "vanilla", "--games", "1",
             "--frames", str(frames), "--slot", str(i), "--loopback",
             "--port", str(ports[i]), "--peer", f"127.0.0.1:{ports[1-i]}",
             "--image", image, "--game", roots[i], "--script", scripts[i]]
            + (["--stress"] if stress else []) + (["--full-ticks"] if full_ticks else [])
            + (["--overlap-input"] if overlap else [])
            + (["--delay-ms", str(delay_ms)] if delay_ms else [])
            for i in range(2)]


def validate_delay(game, delay_ms):
    keys = ("delay_ms", "delayed_queued", "delayed_delivered", "delayed_peak")
    check(all(type(game.get(k)) is int and game[k] >= 0 for k in keys),
          "missing or invalid delay counters")
    configured, queued, delivered, peak = (game[k] for k in keys)
    # Older receipts predate heartbeat pacing. The count belongs to the
    # sender, so it is not bounded by that same peer's inbound queue.
    waits = game.get("paced_stalls", 0)
    check(type(waits) is int and waits >= 0 and (delay_ms or not waits), "invalid paced stall count")
    check(type(delay_ms) is int and configured == delay_ms and configured in DELAYS,
          "incorrect one-way delay")
    if delay_ms:
        # Acknowledgement can finish while redundant input packets are still
        # in flight. The undelivered tail cannot exceed the peak queue length.
        check(0 < delivered <= queued and max(1, queued - delivered) <= peak <= min(queued, 256),
              "inconsistent input delay queue")
        check(game["dropped"] == game["reordered"] == 0, "unexpected faults during fixed delay")
    else:
        check(queued == delivered == peak == 0, "unexpected delayed traffic")


def timing_sum_bounds(ranks, on_time):
    """Bound a sorted series' sum using its known ranks and deadline count."""
    low = high = previous = floor = 0
    for rank, value in sorted(ranks.items()):
        # Unreported samples between two ranks lie between their values.
        # Split that gap at the last strictly-under-deadline sample.
        fast = max(0, min(rank - 1, on_time) - previous)
        slow = rank - previous - 1 - fast
        low += fast * floor + slow * max(floor, DEADLINE_NS) + value
        high += fast * min(value, DEADLINE_NS - 1) + slow * value + value
        previous, floor = rank, value
    return low, high


def can_contain(ranks, on_time, total, ns):
    """Can one of the measured samples be ns without changing the summary?"""
    if type(ns) is not int or ns < 0 or ns > ranks[max(ranks)]:
        return False
    if ns in ranks.values():
        return True
    first = max((r for r, v in ranks.items() if v < ns), default=0) + 1
    last = min(r for r, v in ranks.items() if v > ns) - 1
    if ns < DEADLINE_NS:
        last = min(last, on_time)
    else:
        first = max(first, on_time + 1)
    if first > last:
        return False
    # A later slot leaves more room for small values. Adjacent placements
    # overlap since both slots can hold ns. Only test the two extremes.
    low, _ = timing_sum_bounds({**ranks, last: ns}, on_time)
    _, high = timing_sum_bounds({**ranks, first: ns}, on_time)
    return low <= total <= high


def timing_distribution(samples):
    """Nearest-rank nanosecond summary, using the peer's strict deadline."""
    times = sorted(samples)
    n = len(times)
    def rank(p):
        return times[(n*p - 1)//100] if n else None
    return dict(samples=n, sum=sum(times), misses_12ms=sum(t >= DEADLINE_NS for t in times),
                p50=rank(50), p95=rank(95), p99=rank(99), max=rank(100))


def validate_windows(game):
    """Rebuild all reported timing statistics from chronological observations."""
    windows = game["depth7_windows"]
    frames = game.get("frames")
    check(type(frames) is int and 16 <= frames <= 65535 and isinstance(windows, list)
          and len(windows) == game["depth7_call_ns"]["samples"] <= frames - 6,
          "incorrect depth-seven window count")
    previous = 6
    for row in windows:
        check(isinstance(row, list) and len(row) == 11 and
              all(type(n) is int and 0 <= n < 2**63 for n in row), "invalid depth-seven window")
        head, advanced, call, *phases = row
        # A stalled full horizon returns before replay. Only the final
        # confirmation drain can correct at depth seven without advancing.
        check(previous < head <= frames and advanced == int(head < frames)
              and sum(phases) <= call, "invalid replay range or duration")
        previous = head
    calls = timing_distribution(r[2] for r in windows)
    calls["with_forward"] = sum(r[1] for r in windows)
    slowest = max(windows, key=lambda r: sum(r[3:]), default=None)
    computed = [calls, timing_distribution(sum(r[3:]) for r in windows),
                [timing_distribution(r[i] for r in windows) for i in range(3, 11)],
                slowest[3:] if slowest else None]
    reported = [game[k] for k in ("depth7_call_ns", "depth7_replay_ns", "depth7_phases_ns",
                                  "depth7_worst_phases_ns")]
    check(json.dumps(reported, sort_keys=True) == json.dumps(computed, sort_keys=True),
          "depth-seven windows disagree with timing summaries")


def validate_timing(game):
    """Require one restore and seven replay intervals per full correction."""
    outer = game.get("depth7_call_ns")
    inner = game.get("depth7_replay_ns")
    phases = game.get("depth7_phases_ns")
    check(isinstance(outer, dict) and isinstance(inner, dict) and
          isinstance(phases, list) and len(phases) == 8, "missing depth-seven timings")
    count = outer.get("samples")
    check(all(type(n) is int and n >= 0 for n in
              (count, outer.get("with_forward"), game.get("depth"), game.get("rewinds"),
               game.get("replayed"), game.get("timed_rewinds"))) and
          game["rewinds"] == game["timed_rewinds"] and
          outer["with_forward"] <= count <= game["rewinds"] and
          game["depth"] <= 7 and bool(count) == (game["depth"] == 7) and
          bool(game["rewinds"]) == bool(game["depth"]),
          "inconsistent rewind counts")
    # Exactly count full-depth corrections. Each other correction is shorter
    # and at least one must attain the stated maximum when count is zero.
    rest = game["rewinds"] - count
    minimum = 7*count + rest + (game["depth"]-1 if rest and not count else 0)
    maximum = 7*count + rest*min(game["depth"], 6)
    check(minimum <= game["replayed"] <= maximum, "inconsistent replay depth")
    ranks = ("p50", "p95", "p99", "max")
    worst = game.get("depth7_worst_phases_ns")
    check("depth7_worst_phases_ns" in game and
          (isinstance(worst, list) and len(worst) == 8 if count else worst is None),
          "missing or unexpected worst correction")
    for index, row in enumerate((outer, inner, *phases)):
        check(isinstance(row, dict) and type(row.get("samples")) is int and row["samples"] == count
              and type(row.get("misses_12ms")) is int and 0 <= row["misses_12ms"] <= count
              and type(row.get("sum")) is int and all(key in row for key in ranks),
              "inconsistent timing samples")
        values = [row[key] for key in ranks]
        if not count:
            check(values == [None]*4 and row["sum"] == 0, "empty timing series must use null")
            continue
        check(all(type(v) is int and v >= 0 for v in values) and values == sorted(values),
              "invalid timing distribution")
        ranks_seen = {}
        for percent, value in zip((50, 95, 99, 100), values):
            rank = (count*percent + 99)//100
            check(ranks_seen.setdefault(rank, value) == value, "conflicting timing ranks")
            check((value >= DEADLINE_NS) == (rank > count-row["misses_12ms"]),
                  "inconsistent deadline count")
        low, high = timing_sum_bounds(ranks_seen, count - row["misses_12ms"])
        check(low <= row["sum"] <= high, "impossible timing sum")
        if index >= 2:
            check(can_contain(ranks_seen, count - row["misses_12ms"], row["sum"], worst[index - 2]),
                  "impossible phase in worst correction")
    for key in ("misses_12ms", *ranks):
        if count:
            check(all(row[key] <= inner[key] <= outer[key] for row in phases),
                  "timing intervals escaped their parent")
    if count:
        check(inner["max"] <= sum(row["max"] for row in phases), "unaccounted replay time")
        # The restore and seven steps partition each replay. Their sums
        # across all corrections must agree even if slow steps occur on
        # different frames. Only the outer call can include forward work.
        check(sum(row["sum"] for row in phases) == inner["sum"] <= outer["sum"],
              "inconsistent replay time across measured phases")
        check(sum(worst) == inner["max"], "inconsistent worst correction")
    if "depth7_windows" in game:
        validate_windows(game)


def validate_sample_lead(game, *, script):
    """Validate the receiver's retained hints. Never infer scanout or application."""
    row = game.get("sample_lead")
    fields = {"earlier", "same_poll", "clock_errors", "max_us", "gestures",
              "first_target", "press_us", "turn_us"}
    check(isinstance(row, dict) and set(row) == fields and
          all(type(n) is int and 0 <= n < 2**64 for n in row.values()), "invalid sample lead fields")
    earlier, gestures = row["earlier"], row["gestures"]
    total = earlier + row["same_poll"]
    check(not row["clock_errors"] and total <= game["frames"] and
          total + gestures <= game["samples"] and gestures <= earlier and
          bool(row["max_us"]) == bool(earlier), "inconsistent sample lead counts")
    if gestures:
        # A script supplies one immutable value per target. Changing reports
        # for the same target require a device or a dedicated test source.
        check(not script and 2 <= row["first_target"] <= game["frames"] - gestures + 1 and
              0 < row["turn_us"] < row["press_us"] and row["turn_us"] <= row["max_us"] and
              (earlier > 1 or row["turn_us"] == row["max_us"]),
              "impossible sample lead gesture")
    else:
        check(row["first_target"] == row["press_us"] == row["turn_us"] == 0,
              "sample lead witness without a gesture")


def check_landing_profile(record, *, pilot=False):
    """The pilot marker belongs only on both raw direct peer records."""
    fields = {key for key in record if isinstance(key, str) and key.startswith("legacy_")}
    if pilot:
        check(fields == {"legacy_landing_pilot"} and record["legacy_landing_pilot"] is True
              and record.get("profile") == "legacy", "missing Legacy landing pilot profile")
    else:
        check(not fields and record.get("profile", "vanilla") == "vanilla",
              "unexpected Legacy landing profile")


def validate(receipts, frames, status, full_ticks=False, delay_ms=0, *, stress=False, overlap=False,
             gesture=False, legacy_landing_pilot=False):
    check(type(legacy_landing_pilot) is bool and
          (not legacy_landing_pilot or (status == "headless-title" and not stress and not gesture)),
          "invalid Legacy landing pilot mode")
    check(type(gesture) is bool and (not gesture or (overlap and not stress)), "invalid gesture mode")
    check(type(overlap) is bool and not (full_ticks and overlap), "invalid overlap mode")
    check(type(stress) is bool and type(delay_ms) is int and delay_ms in DELAYS
          and not (stress and delay_ms), "invalid fault or delay mode")
    check(isinstance(receipts, (list, tuple)) and len(receipts) == 2
          and type(frames) is int and 16 <= frames <= 65535,
          "need two receipts for a valid title frame range")
    games = []
    for slot, report in enumerate(receipts):
        check(isinstance(report, dict) and isinstance(report.get("games"), list)
              and len(report["games"]) == 1 and isinstance(report["games"][0], dict),
              f"invalid game receipt at slot {slot}")
        check_landing_profile(report, pilot=legacy_landing_pilot)
        if legacy_landing_pilot:
            source = report.get("source_revision")
            check(report.get("transport") == "direct" and isinstance(source, str) and
                  re.fullmatch("[a-f0-9]{40}", source) and int(source, 16) and
                  source == receipts[0]["source_revision"], "invalid Legacy direct source or transport")
        check(type(report.get("slot")) is int and report["slot"] == slot and report["status"] == status and
              "profile" in report and report["input"] == "script"
              and report["playable"] is False, "incorrect peer or diagnostic mode")
        game, = report["games"]
        check_landing_profile(game)
        check(all(type(game.get(k)) is int for k in ("number", "frames", "commits", "acknowledged",
                  "confirmed", "checksums", "presented", "swaps", "tv_blocks", "pad_blocks")) and
              game["number"] == 1 and game["frames"] == game["commits"] ==
              game["acknowledged"] == game["confirmed"] == frames and
              game["checksums"] > 0 and game["agreement"] is True and
              game["presented"] == 0, f"unconfirmed or incomplete peer at slot {slot}")
        # title::Confirmed accepts zero or more swaps, and at most sixteen
        # audio blocks per frame in strictly alternating TV/GamePad pairs.
        check(0 <= game["swaps"] < 2**32 and
              0 <= game["tv_blocks"] == game["pad_blocks"] <= 8*frames,
              f"invalid confirmed output at slot {slot}")
        check(game["early_inputs"] is (not full_ticks), "incorrect early input mode")
        validate_delay(game, delay_ms)
        validate_timing(game)
        check(all(type(game.get(k)) is int and game[k] >= 0 for k in
                  ("rescued", "introduced", "first_early", "first_predictions", "early", "early_polls",
                   "revisions", "samples", "dropped", "reordered", "speculative",
                   "revised_changes", "final_changes")) and
              game["first_early"] <= game["early"] <= game["speculative"] <= frames + game["replayed"] and
              game["first_predictions"] <= game["speculative"] and
              game["rescued"] + game["introduced"] <= game["first_early"] <=
              game["first_predictions"] <= frames, "invalid prediction counters")
        changes = 3 if gesture else 0
        check(game.get("overlap_input") is overlap and game.get("gesture_probe", False) is gesture and
              game["revised_changes"] == game["final_changes"] == changes,
              "unexpected live device changes in recording")
        check(stress or game["dropped"] == game["reordered"] == 0,
              "unexpected injected faults in control")
        if full_ticks:
            check(all(game[k] == 0 for k in ("early_polls", "revisions", "samples", "early", "first_early")),
                  "unexpected early traffic")
        else:
            if overlap:
                # Two reads per next frame, even if the send is deferred.
                check(game["early_polls"] == game["revisions"] == frames - 1,
                      "missing overlapped script read")
            else:
                check(0 < game["early_polls"] < frames and game["revisions"] == 0,
                      f"slot {slot} at {delay_ms} ms has invalid scripted early polls")
            check(not game["early"] or game["samples"],
                  "early prediction without a received sample")
        if "sample_lead" in game:
            validate_sample_lead(game, script=not gesture)
        # Older probes predate window recovery. If present, both peers
        # must report both counters. Fixed-delay links use the owner thread.
        if "probe_rebases" in game or "probe_worker_polls" in game:
            check(gesture and type(game.get("probe_rebases")) is int and
                  0 <= game["probe_rebases"] < 2**31 and
                  type(game.get("probe_worker_polls")) is int and
                  game["probe_worker_polls"] == (0 if delay_ms else 2 * (frames - 1)),
                  "invalid gesture cadence counters")
        # Older recordings have neither field. These count service calls,
        # not packets received or changes in the recorded inputs.
        if "overlap_receive_polls" in game:
            check(overlap and not gesture and type(game["overlap_receive_polls"]) is int and
                  game["overlap_receive_polls"] == (0 if stress or delay_ms else 2 * (frames - 1)),
                  "invalid overlap receive polls")
        if gesture:
            lead = game.get("sample_lead")
            check(lead is not None and lead["gestures"] <= changes, "missing or excessive gesture evidence")
            if lead["gestures"]:
                stride = min(80, (frames - 1) // 3)
                targets = [frames - stride*i + 1 for i in (3, 2, 1)]
                check(lead["first_target"] in targets[:4-lead["gestures"]], "unscheduled gesture")
        games.append(game)
    check(("overlap_receive_polls" in games[0]) == ("overlap_receive_polls" in games[1]),
          "inconsistent overlap receive coverage across peers")
    check(("probe_rebases" in games[0]) == ("probe_rebases" in games[1]),
          "inconsistent gesture cadence coverage across peers")
    check(("sample_lead" in games[0]) == ("sample_lead" in games[1]),
          "inconsistent sample lead coverage across peers")
    check(("depth7_windows" in games[0]) == ("depth7_windows" in games[1]),
          "inconsistent window coverage across peers")
    for slot, game in enumerate(games):
        # Identical reads coalesce. Each changed revision permits one extra SAMPLE.
        remote = games[1-slot]
        if "sample_lead" in game:
            lead = game["sample_lead"]
            check(lead["earlier"] + lead["same_poll"] <= remote["early_polls"],
                  "more sample leads than sampled targets")
        check(game["samples"] <= remote["early_polls"] + remote["revised_changes"],
              f"slot {slot} received more samples than remote polls")
        check(not delay_ms or game["samples"] < game["delayed_delivered"],
              f"slot {slot} lacks delayed deliveries for samples and commits")
    for field in ("transcript", "controls_digest", "state_digest", "output_digest"):
        check(re.fullmatch("[a-f0-9]{64}", games[0][field]), "invalid " + field)
    for field in ("transcript", *CONFIRMED):
        check(games[0][field] == games[1][field], "peer disagreement on " + field)
    return games


def compare(baseline, early, *, stress=False, overlap=False, gesture=False):
    # The session transcript intentionally changes between invitations.
    # Also validate pairs supplied by a matrix callback outside run().
    delay_ms = baseline[0]["games"][0]["delay_ms"]
    frames, status = baseline[0]["games"][0]["frames"], baseline[0]["status"]
    validate(baseline, frames, status, True, delay_ms, stress=stress)
    games = validate(early, frames, status, False, delay_ms, stress=stress, overlap=overlap, gesture=gesture)
    check(("depth7_windows" in baseline[0]["games"][0]) == ("depth7_windows" in games[0]),
          "inconsistent window coverage across modes")
    for slot, game in enumerate(games):
        # Unchanged controls can suppress sends. A quiet single run is
        # valid, but cannot establish a two-way early-input comparison.
        # A retained sample need not win the race against the final input.
        check(game["samples"] > 0,
              f"slot {slot} at {delay_ms} ms received no early samples for comparison")
    for field in CONFIRMED:
        check(baseline[0]["games"][0][field] == early[0]["games"][0][field],
              "full ticks and early inputs disagree on " + field)
    def counts(reports):
        totals = {key: sum(r["games"][0][key] for r in reports)
                  for key in ("rewinds", "replayed", "early_polls", "early", "first_predictions", "first_early",
                              "rescued", "introduced", "samples", "dropped", "reordered",
                              "delayed_queued", "delayed_delivered")}
        totals["delay_ms"] = delay_ms
        totals["delayed_peak"] = max(r["games"][0]["delayed_peak"] for r in reports)
        # Both seats contribute individual corrections. Never average ranks.
        calls = [r["games"][0]["depth7_call_ns"] for r in reports]
        replays = [r["games"][0]["depth7_replay_ns"] for r in reports]
        totals["depth7"] = dict(samples=sum(r["samples"] for r in replays),
                                with_forward=sum(r["with_forward"] for r in calls),
                                replay_misses=sum(r["misses_12ms"] for r in replays),
                                call_misses=sum(r["misses_12ms"] for r in calls),
                                worst_replay_ns=max((r["max"] for r in replays if r["samples"]),
                                                    default=None))
        worst = max((i for i, r in enumerate(replays) if r["samples"]),
                    key=lambda i: replays[i]["max"], default=None)
        totals["depth7"]["worst_slot"] = worst
        totals["depth7"]["worst_phases_ns"] = (
            reports[worst]["games"][0]["depth7_worst_phases_ns"] if worst is not None else None)
        return totals
    return {"full_ticks": counts(baseline), "early_inputs": counts(early)}


def delay_matrix(pair, *, overlap=False):
    """Run both input modes at each delay against a common confirmed result."""
    runs = []
    first = None
    for delay in DELAYS:
        baseline = pair(True, delay)
        early = pair(False, delay)
        comparison = compare(baseline, early, overlap=overlap)
        check(comparison["full_ticks"]["delay_ms"] == delay, "wrong matrix delay")
        game = baseline[0]["games"][0]
        if first is None:
            first = game
        check(("depth7_windows" in first) == ("depth7_windows" in game),
              "inconsistent window coverage across delays")
        for field in CONFIRMED:
            check(game[field] == first[field], f"delay {delay} ms changed {field}")
        runs.append(dict(delay_ms=delay, comparison=comparison, baseline=baseline, peers=early))
    return runs


def check_tracking(stderr, slot):
    check(b"Guest write tracking unavailable, using full memory scans." not in stderr,
          f"slot {slot} lost page tracking, rerun timing with a known digest mode")


async def ready(peer, slot):
    while line := await peer.stderr.readline():
        check_tracking(line, slot)
        if line.rstrip(b"\r\n") == b"S4_TITLE_READY":
            return
        if b"no base game" in line:
            raise RuntimeError(f"slot {slot} has the update but no base game")
    raise RuntimeError(f"slot {slot} failed title preflight")


def command_delay(cmd):
    if "--delay-ms" not in cmd:
        return 0
    index = cmd.index("--delay-ms") + 1
    check(cmd.count("--delay-ms") == 1 and index < len(cmd) and cmd[index] in tuple(map(str, DELAYS)),
          "unsupported one-way delay")
    value = int(cmd[index])
    check(not (value and "--stress" in cmd), "fixed delay and stress are separate tests")
    return value


def peer_failure(slot, code, stderr):
    # Only return fixed labels, never echo a path, invitation or unknown log line.
    labels = {
        b"Timed out waiting for confirmed frames.": "confirmed frame timeout",
        b"The title or profile differs from this build.": "title or profile mismatch",
        b"The title peer or confirmed stream failed.": "confirmed stream failure",
        b"Input exchange, state comparison or driver step failed.": "exchange or simulation failure",
        b"Missing or out-of-order rewind timing.": "rewind timing failure",
        b"Input delay simulation failed or did not run.": "delay simulation failure",
        b"CPU rollback graphics binding failed.": "CPU bridge binding failure",
        b"Incomplete CPU graphics stream.": "CPU graphics stream failure",
        b"Missing or inconsistent final CPU graphics evidence.": "missing confirmed CPU image or swap",
    }
    message = f"slot {slot} exited with {code}"
    for line in stderr.splitlines():
        if re.fullmatch(rb"S4_CPU frame=\d{1,5} confirmed=\d{1,5} last_swap=\d{1,5} fresh=[01] "
                        rb"attached=[01] redraw=[01] stream=[01] render=[01] unrendered=(?:-1|\d{1,4}) "
                        rb"omissions=\d{1,8} assumptions=\d{1,8} approximate=\d{1,16}", line):
            message += " " + line.decode("ascii")
            break
    for line in stderr.splitlines():
        if re.fullmatch(rb"S4_STOP local=\d{1,5} remote=\d{1,5} confirmed=\d{1,5} simulated=\d{1,5} "
                        rb"rewind=[0-7] mismatch=[01] gone=[01] stream=[01] audio=[01] rejected=[01] peak=\d{1,3}", line):
            message += " " + line.decode("ascii")
            break
    for line in stderr.splitlines():
        prefix = b"Peer simulation stopped. "
        if line.startswith(prefix) and line[len(prefix):] in labels:
            return message + " (" + labels[line[len(prefix):]] + ")"
    return message


async def run(cmds, frames, status="headless-title", startup=900):
    peers = []
    pipe = asyncio.subprocess.PIPE
    check(len(cmds) == 2, "need exactly two commands")
    delay_ms = command_delay(cmds[0])
    check(command_delay(cmds[1]) == delay_ms, "peers must use the same one-way delay")
    stress = "--stress" in cmds[0]
    overlap = "--overlap-input" in cmds[0]
    gesture = "--gesture-probe" in cmds[0]
    check(("--gesture-probe" in cmds[1]) == gesture and (not gesture or (overlap and not stress)),
          "incompatible gesture settings")
    check(("--overlap-input" in cmds[1]) == overlap and
          not (overlap and any("--full-ticks" in cmd for cmd in cmds)), "incompatible capture modes")
    check(("--stress" in cmds[1]) == stress, "peers must use the same stress mode")
    try:
        for cmd in cmds:
            check("--loopback" in cmd and "--direct" not in cmd, "loopback only")
            peers.append(await asyncio.create_subprocess_exec(
                *cmd, stdin=pipe, stdout=pipe, stderr=pipe, creationflags=FLAGS))
        # A full mount may take minutes. No peer starts its short network
        # deadline until both local mounts have finished.
        await asyncio.wait_for(asyncio.gather(*(ready(p, i) for i, p in enumerate(peers))), startup)
        invite = secrets.token_hex(32).encode("ascii")
        outputs = await asyncio.wait_for(asyncio.gather(*(
            p.communicate(invite + b"\n") for p in peers)), 90 + frames / 10)
        failures = []
        for i, (out, err) in enumerate(outputs):
            check(invite not in out + err, "unexpected private data in peer output")
            check_tracking(err, i)
            if peers[i].returncode != 0:
                failures.append(peer_failure(i, peers[i].returncode, err))
        check(not failures, ", ".join(failures))
        receipts = [json.loads(out) for out, _ in outputs]
        validate(receipts, frames, status, "--full-ticks" in cmds[0], delay_ms, stress=stress, overlap=overlap, gesture=gesture)
        return receipts
    finally:
        for peer in peers:
            if peer.returncode is None:
                try:
                    peer.kill()
                except ProcessLookupError:
                    pass
        await asyncio.gather(*(peer.wait() for peer in peers))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("bin-dir", "image", "game"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--left", type=Path)
    parser.add_argument("--right", type=Path)
    parser.add_argument("--recording", type=Path, help="One combined script in place of --left and --right.")
    parser.add_argument("--frames", type=int, required=True)
    parser.add_argument("--stress", action="store_true")
    parser.add_argument("--overlap-input", action="store_true",
                        help="Poll provisional script inputs during simulation in the early arm only.")
    parser.add_argument("--gesture-probe", action="store_true",
                        help="Vary three early reads during --overlap-input. Keep recorded commits unchanged.")
    delays = parser.add_mutually_exclusive_group()
    delays.add_argument("--delay-ms", type=int, choices=DELAYS, default=0,
                        help="One-way input delay on each peer in milliseconds (default 0).")
    delays.add_argument("--delay-matrix", action="store_true",
                        help="Compare both modes at all four delays and require agreement across runs.")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--full-ticks", action="store_true", help="Disable provisional samples on both peers.")
    modes.add_argument("--compare", action="store_true", help="Check full ticks and early inputs on identical scripts.")
    args = parser.parse_args(argv)
    if args.gesture_probe and (not args.overlap_input or args.stress or args.delay_matrix):
        parser.error("--gesture-probe requires --overlap-input with one fixed delay and no stress")
    if args.overlap_input and args.full_ticks:
        parser.error("--overlap-input requires early inputs")
    if (args.recording and (args.left or args.right)) or (not args.recording and not (args.left and args.right)):
        parser.error("supply --recording alone or both --left and --right")
    if not 16 <= args.frames <= 65535:
        parser.error("expected 16 to 65535 frames")
    if args.stress and args.delay_ms:
        parser.error("--stress cannot be combined with nonzero --delay-ms")
    if args.delay_matrix and (args.stress or args.full_ticks):
        parser.error("--delay-matrix requires both modes without random stress")
    scripts = [args.left, args.right]
    def pair(full_ticks, delay=args.delay_ms):
        cmds = commands(args.bin_dir.resolve() / ("s4_direct_title" + EXT), args.image,
                        [args.game]*2, scripts, args.frames, args.stress,
                        full_ticks, delay, overlap=args.overlap_input and not full_ticks)
        if args.gesture_probe and not full_ticks:
            for cmd in cmds:
                cmd.append("--gesture-probe")
        return asyncio.run(run(cmds, args.frames))
    result = dict(scope="headless loopback", gameplay_accepted=False, stress=args.stress,
                  delay_ms=args.delay_ms)
    if args.overlap_input:
        result["overlap_input"] = True
    if args.gesture_probe:
        result["gesture_probe"] = True
    try:
        with ExitStack() as stack:
            if args.recording:
                folder = Path(stack.enter_context(TemporaryDirectory(prefix="s4-pads-")))
                scripts = split_recording(args.recording, args.frames, folder)
            if args.delay_matrix:
                del result["delay_ms"]
                result["runs"] = delay_matrix(pair, overlap=args.overlap_input)
            elif args.compare:
                baseline = pair(True)
                early = pair(False)
                result.update(comparison=compare(baseline, early, stress=args.stress, overlap=args.overlap_input,
                                                 gesture=args.gesture_probe),
                              baseline=baseline, peers=early)
            else:
                result.update(peers=pair(args.full_ticks))
    except (RuntimeError, OSError, ValueError, KeyError, TypeError, asyncio.TimeoutError) as exc:
        parser.exit(1, f"Title pair stopped ({type(exc).__name__}). " +
                    (str(exc) if isinstance(exc, RuntimeError) else "Check both local inputs.") + "\n")
    print(json.dumps(result))


if __name__ == "__main__":
    main()
