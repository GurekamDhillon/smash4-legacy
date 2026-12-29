"""Coordinate two muted scripted title peers on loopback. No real-match acceptance."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import asyncio
import json
from pathlib import Path
import re
import secrets

from direct_session import EXT, FLAGS, check, local_ports

DELAYS = (0, 40, 80, 120)


def commands(binary, image, roots, scripts, frames, stress, full_ticks=False, delay_ms=0):
    check(type(delay_ms) is int and delay_ms in DELAYS, "unsupported one-way delay")
    check(not (stress and delay_ms), "fixed delay and stress are separate tests")
    ports = local_ports()
    return [[binary, "--session", "--profile", "vanilla", "--games", "1",
             "--frames", str(frames), "--slot", str(i), "--loopback",
             "--port", str(ports[i]), "--peer", f"127.0.0.1:{ports[1-i]}",
             "--image", image, "--game", roots[i], "--script", scripts[i]]
            + (["--stress"] if stress else []) + (["--full-ticks"] if full_ticks else [])
            + (["--delay-ms", str(delay_ms)] if delay_ms else [])
            for i in range(2)]


def validate_delay(game, delay_ms):
    keys = ("delay_ms", "delayed_queued", "delayed_delivered", "delayed_peak")
    check(all(type(game.get(k)) is int and game[k] >= 0 for k in keys),
          "missing or invalid delay counters")
    configured, queued, delivered, peak = (game[k] for k in keys)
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
          game["rewinds"] + count*6 <= game["replayed"] <= game["rewinds"]*game["depth"],
          "inconsistent rewind counts")
    ranks = ("p50", "p95", "p99", "max")
    for row in (outer, inner, *phases):
        check(isinstance(row, dict) and type(row.get("samples")) is int and row["samples"] == count
              and type(row.get("misses_12ms")) is int and 0 <= row["misses_12ms"] <= count
              and all(key in row for key in ranks), "inconsistent timing samples")
        values = [row[key] for key in ranks]
        if not count:
            check(values == [None]*4, "empty timing series must use null")
            continue
        check(all(type(v) is int and v >= 0 for v in values) and values == sorted(values),
              "invalid timing distribution")
        for percent, value in zip((50, 95, 99, 100), values):
            rank = (count*percent + 99)//100
            check((value >= 12_000_000) == (rank > count-row["misses_12ms"]),
                  "inconsistent deadline count")
    for key in ("misses_12ms", *ranks):
        if count:
            check(all(row[key] <= inner[key] <= outer[key] for row in phases),
                  "timing intervals escaped their parent")
    if count:
        check(inner["max"] <= sum(row["max"] for row in phases), "unaccounted replay time")


def validate(receipts, frames, status, full_ticks=False, delay_ms=0):
    check(len(receipts) == 2, "need two receipts")
    games = []
    for slot, report in enumerate(receipts):
        check(report["slot"] == slot and report["status"] == status and
              report["profile"] == "vanilla" and report["input"] == "script"
              and report["playable"] is False, "incorrect peer or diagnostic mode")
        game, = report["games"]
        check(game["number"] == 1 and game["frames"] == game["commits"] ==
              game["acknowledged"] == game["confirmed"] == frames and
              game["checksums"] > 0 and game["agreement"] is True and
              game["presented"] == 0, "unconfirmed or incomplete peer")
        check(game["early_inputs"] is (not full_ticks), "incorrect early input mode")
        validate_delay(game, delay_ms)
        validate_timing(game)
        check(0 <= game["rescued"] + game["introduced"] <= game["first_early"] <=
              game["first_predictions"] <= frames, "invalid prediction counters")
        if full_ticks:
            check(all(game[k] == 0 for k in ("early_polls", "revisions", "samples", "early", "first_early")),
                  "unexpected early traffic")
        games.append(game)
    for field in ("transcript", "controls_digest", "state_digest", "output_digest"):
        check(re.fullmatch("[a-f0-9]{64}", games[0][field]) and
              games[0][field] == games[1][field], "peer disagreement on " + field)
    return games


def compare(baseline, early):
    # The session transcript intentionally changes between invitations.
    # Each pair has already agreed on its own transcript in validate().
    delay_ms = baseline[0]["games"][0]["delay_ms"]
    for report in (*baseline, *early):
        validate_delay(report["games"][0], delay_ms)
    for field in ("frames", "controls_digest", "state_digest", "output_digest"):
        check(baseline[0]["games"][0][field] == early[0]["games"][0][field],
              "full ticks and early inputs disagree on " + field)
    def counts(reports):
        totals = {key: sum(r["games"][0][key] for r in reports)
                  for key in ("rewinds", "replayed", "first_predictions", "first_early",
                              "rescued", "introduced", "samples", "dropped", "reordered",
                              "delayed_queued", "delayed_delivered")}
        totals["delay_ms"] = delay_ms
        totals["delayed_peak"] = max(r["games"][0]["delayed_peak"] for r in reports)
        return totals
    return {"full_ticks": counts(baseline), "early_inputs": counts(early)}


async def ready(peer, slot):
    while line := await peer.stderr.readline():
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


async def run(cmds, frames, status="headless-title", startup=900):
    peers = []
    pipe = asyncio.subprocess.PIPE
    check(len(cmds) == 2, "need exactly two commands")
    delay_ms = command_delay(cmds[0])
    check(command_delay(cmds[1]) == delay_ms, "peers must use the same one-way delay")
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
        receipts = []
        for i, (out, err) in enumerate(outputs):
            check(invite not in out + err, "unexpected private data in peer output")
            check(peers[i].returncode == 0, f"slot {i} exited with {peers[i].returncode}")
            receipts.append(json.loads(out))
        validate(receipts, frames, status, "--full-ticks" in cmds[0], delay_ms)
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
    for flag in ("bin-dir", "image", "game", "left", "right"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--frames", type=int, required=True)
    parser.add_argument("--stress", action="store_true")
    parser.add_argument("--delay-ms", type=int, choices=DELAYS, default=0,
                        help="One-way input delay on each peer in milliseconds (default 0).")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--full-ticks", action="store_true", help="Disable provisional samples on both peers.")
    modes.add_argument("--compare", action="store_true", help="Check full ticks and early inputs on identical scripts.")
    args = parser.parse_args(argv)
    if not 16 <= args.frames <= 65535:
        parser.error("expected 16 to 65535 frames")
    if args.stress and args.delay_ms:
        parser.error("--stress cannot be combined with nonzero --delay-ms")
    def pair(full_ticks):
        cmds = commands(args.bin_dir.resolve() / ("s4_direct_title" + EXT), args.image,
                        [args.game]*2, [args.left, args.right], args.frames, args.stress,
                        full_ticks, args.delay_ms)
        return asyncio.run(run(cmds, args.frames))
    result = dict(scope="headless loopback", gameplay_accepted=False, stress=args.stress,
                  delay_ms=args.delay_ms)
    try:
        if args.compare:
            baseline = pair(True)
            early = pair(False)
            result.update(comparison=compare(baseline, early), baseline=baseline, peers=early)
        else:
            result.update(peers=pair(args.full_ticks))
    except (RuntimeError, OSError, ValueError, KeyError, TypeError, asyncio.TimeoutError) as exc:
        parser.exit(1, f"Title pair stopped ({type(exc).__name__}). " +
                    (str(exc) if isinstance(exc, RuntimeError) else "Check both local inputs.") + "\n")
    print(json.dumps(result))


if __name__ == "__main__":
    main()
