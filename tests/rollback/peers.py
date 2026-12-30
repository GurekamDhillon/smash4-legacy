"""Two isolated fixture simulations, one reference, two loopback UDP endpoints.

Delay is simulated in integer display ticks in each direction. No public
connection, matchmaking, encrypted session or physical controller is used.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from __future__ import annotations

import argparse
from collections import defaultdict
from contextlib import ExitStack
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading

from verify import FIXTURE, FIELDS, Failed, benchmark_environment, read_trace

EXT = ".exe" if sys.platform == "win32" else ""
IMAGE = FIXTURE / "gen/image.bin"
BINS = FIXTURE / "out"
STATS = ("confirmed", "ack", "rewinds", "replayed", "deepest", "stalls", "early_used",
         "predicted", "samples_judged", "samples_exact", "commits_received", "acks_received",
         "tv_blocks", "gamepad_blocks", "first_predictions", "first_early", "prediction_matches",
         "repeat_matches", "rescued", "introduced", "both_missed")


def validate_predictions(s, frames, early):
    # Only the first guess for each speculative frame counts. Replays can
    # use a later hint, and are charged to early_used and predicted instead.
    seen = s["first_predictions"]
    changed = s["rescued"] + s["introduced"]
    if (any(type(n) is not int or n < 0 for n in s.values()) or
            not changed <= s["first_early"] <= min(s["early_used"], seen) or
            changed + s["both_missed"] > seen or s["early_used"] > s["predicted"] or
            seen > min(frames, s["predicted"]) or
            s["prediction_matches"] + s["introduced"] + s["both_missed"] != seen or
            s["repeat_matches"] + s["rescued"] + s["both_missed"] != seen or
            (not early and s["first_early"])):
        raise Failed("inconsistent first-prediction counts")


def scripts(folder, frames, bins=BINS, *, env=None):
    files = [folder / name for name in ("left.txt", "right.txt", "both.txt")]
    rows = [["s4 input script 1"] for _ in files]
    for frame in range(frames):
        for slot, kind in enumerate(("gamecube", "pro")):
            if frame % (3 + slot):
                continue
            values = [(frame * k + 79 * slot) % 201 - 100 for k in (17, 29, 31, 13)]
            values.extend((frame % 101, (frame * 19) % 101) if not slot else (0, 0))
            # P1 Start intentionally deadlocks this fixture (guest.c).
            buttons = ("none", "a+sl", "b+sr", "zl+zr", "down+left")[(frame // (3 + slot)) % 5]
            row = f"{frame} {slot + 1} {kind} {buttons} " + " ".join(map(str, values))
            rows[slot].append(row)
            rows[2].append(row)
    for path, lines in zip(files, rows):
        path.write_text("\n".join(lines) + "\n", encoding="ascii")
    log = folder / "reference.txt"
    subprocess.run([bins / ("headless" + EXT), "--image", IMAGE, "--script", files[2],
                    "--frames", str(frames), "--log", log], check=True, timeout=600, env=env)
    meta, expected = read_trace(log, 0, frames, 0)
    return files[:2], meta, expected


def read(peer):
    words = peer.stdout.readline().split()
    if not words:
        raise Failed("peer closed its output prematurely")
    return words


def send(peer, line):
    peer.stdin.write(line + "\n")
    peer.stdin.flush()


def check_frame(words, expected, slot, position):
    if position >= len(expected) or len(words) != len(FIELDS):
        raise Failed(f"peer {slot} extra or malformed confirmation {position}")
    for field, a, b in zip(FIELDS, expected[position], words):
        if a != b:
            raise Failed(f"peer {slot} desync at frame {position} in {field}")


def shutdown(peer):
    if peer.poll() is None:
        peer.kill()
    peer.wait(timeout=15)
    peer.stdin.close()
    peer.stdout.close()


def correction_summary(rows, stats):
    """Cross-check every timed rewind against the engine's independent totals."""
    if (len(rows) != stats["rewinds"] or sum(d for _, d, _, _ in rows) != stats["replayed"] or
            max((r[1] for r in rows), default=0) != stats["deepest"]):
        raise Failed("correction timing does not cover all rewinds")
    groups = defaultdict(list)
    previous = -1
    for tick, depth, advance, ns in rows:
        if tick <= previous or not 1 <= depth <= 7 or advance not in (0, 1) or not 0 < ns < 2**63:
            raise Failed("invalid correction timing")
        groups[depth, advance].append(ns)
        previous = tick
    out = []
    for (depth, advance), times in sorted(groups.items()):
        times.sort()
        n = len(times)
        out.append(dict(replay_depth=depth, forward_steps=advance, samples=n,
                        p50_ns=times[(n*50+99)//100-1], p95_ns=times[(n*95+99)//100-1],
                        p99_ns=times[(n*99+99)//100-1], max_ns=times[-1],
                        at_or_over_12_ms=sum(ns >= 12_000_000 for ns in times)))
    return out


POLICIES = {"--coalesce-late-stick": "coalesce", "--coalesce-old-drift": "coalesce-old-drift"}


def policy_args(parser):
    flags = parser.add_mutually_exclusive_group()
    for option in POLICIES:
        flags.add_argument(option, dest="stick_flag", action="store_const", const=option,
                           help="experimental policy for early-enabled runs only")


def split_policy(checkpoint, early):
    flags = [str(x) for x in checkpoint if str(x) in POLICIES]
    if flags and (len(flags) != 1 or str(checkpoint[-1]) != flags[0] or not early):
        raise Failed("expected one trailing prediction policy with samples enabled")
    return (checkpoint[:-1] if flags else checkpoint), flags


def verify_old_drift(children):
    for slot, child in enumerate(children):
        if read(child) != ["P", "coalesce-old-drift"]:
            raise Failed(f"peer {slot} did not acknowledge old-drift policy")


def match(paths, expected, ms, early, faults, *, bins=BINS, image=IMAGE, checkpoint=(), scheduler=None,
          initial=None, time_corrections=False, env=None):
    """Optional scheduler(tick, source, bytes) returns a tuple of delay ticks per datagram.

    Empty drops, two delays duplicate. The fixed lag is the minimum in either
    direction. Only the default fault injector uses global datagram counts.
    """
    if env is None:
        env = benchmark_environment(diagnostic=True)
    if scheduler is not None and faults:
        raise Failed("choose only one packet scheduler")
    checkpoint, flags = split_policy(checkpoint, early)
    if bool(checkpoint) != bool(initial):
        raise Failed("checkpoint requires a checked revision and starting state")
    delivered = getattr(scheduler, "delivered", None)
    frames = len(expected)
    lag = (ms * 60 + 1000) // 1001
    queued = defaultdict(list)
    sent = dropped = repeated = delayed = carried = 0
    counts, acks = [0, 0], [0, 0]
    timings = [[], []]
    policy = POLICIES[flags[0]] if flags else None
    if time_corrections:
        flags.append("--time-corrections")
    last_row, longest_silence, largest_batch = [-1, -1], [0, 0], [0, 0]

    def queue(tick, source, packets):
        nonlocal sent, dropped, repeated, delayed
        for hexdata in packets:
            data = bytes.fromhex(hexdata)
            if not data or len(data) > 1100:
                raise Failed("unexpected datagram length")
            sent += 1
            if scheduler is not None:
                delays = scheduler(tick, source, data)
                if not isinstance(delays, tuple) or len(delays) > 2 or any(
                        type(d) is not int or not lag <= d <= 32 for d in delays):
                    raise Failed("invalid scheduled delivery")
                dropped += int(not delays)
                repeated += int(len(delays) == 2)
                for copy, delta in enumerate(delays):
                    queued[tick + delta].append((source, data, tick, copy))
                continue
            due = tick + lag
            if faults:
                if sent % 13 == 0:
                    dropped += 1
                    continue
                if sent % 19 == 0:
                    due += 2
                    delayed += 1
                if sent % 23 == 0:
                    queued[due].append((source, data, tick, 1))
                    repeated += 1
            queued[due].append((source, data, tick, 0))

    with ExitStack() as stack:
        udp = [stack.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM)) for _ in paths]
        for sock in udp:
            sock.bind(("127.0.0.1", 0))
            sock.settimeout(10)
        for i, sock in enumerate(udp):
            sock.connect(udp[1-i].getsockname())
        peers, timers = [], []
        def watchdog(peer):
            timer = threading.Timer(900, peer.kill)
            timer.daemon = True
            timer.start()
            stack.callback(timer.cancel)
            return timer
        for slot, path in enumerate(paths):
            p = subprocess.Popen([bins / ("peer_trial" + EXT), image, path, str(slot),
                                  str(frames), str(int(early)), *checkpoint, *flags], stdin=subprocess.PIPE,
                                 creationflags=(subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS)
                                 if sys.platform == "win32" else 0,
                                 stdout=subprocess.PIPE, text=True, encoding="ascii", env=env)
            stack.callback(shutdown, p)
            peers.append(p)
            timers.append(watchdog(p))
        if checkpoint:
            for slot, p in enumerate(peers):
                if read(p) != ["I", *initial]:
                    raise Failed(f"peer {slot} checkpoint state or build differs from the reference")
            for timer, p in zip(timers, peers):
                timer.cancel()
                watchdog(p)
        if policy == "coalesce-old-drift":
            verify_old_drift(peers)
        for tick in range(frames + 100):
            for slot, p in enumerate(peers):
                output = read(p)
                if output[0] != "S" or len(output) < 2:
                    raise Failed("missing COMMIT")
                queue(tick, slot, output[1:])
            inbound = [[], []]
            for source, data, sent_tick, copy in queued.pop(tick, []):
                dest = 1 - source
                if udp[source].send(data) != len(data):
                    raise Failed("short UDP send")
                packet = udp[dest].recv(2048)
                if packet != data:
                    raise Failed("unexpected loopback packet")
                if delivered is not None:
                    delivered(tick, source, data, sent_tick, copy)
                carried += 1
                inbound[dest].append(packet.hex())
            for slot, p in enumerate(peers):
                send(p, "R " + " ".join(inbound[slot]))
            for slot, p in enumerate(peers):
                words = read(p)
                before = counts[slot]
                if time_corrections and words[0] == "T":
                    if len(words) != 5 or words[1] != str(tick) or not all(s.isdecimal() for s in words[2:]):
                        raise Failed("invalid correction timing record")
                    timings[slot].append(tuple(map(int, words[1:])))
                    words = read(p)
                while words[0] == "H":
                    check_frame(words[1:], expected, slot, counts[slot])
                    counts[slot] += 1
                    words = read(p)
                if scheduler is not None and counts[slot] != before:
                    longest_silence[slot] = max(longest_silence[slot], tick - last_row[slot] - 1)
                    largest_batch[slot] = max(largest_batch[slot], counts[slot] - before)
                    last_row[slot] = tick
                if words[0] != "A" or len(words) < 2:
                    raise Failed("missing ACK phase")
                acks[slot] = int(words[1])
                queue(tick + int(lag == 0), slot, words[2:])
            if min(counts + acks) == frames:
                break
        else:
            raise Failed("both peers did not finish and acknowledge the complete run")
        results = []
        for slot, p in enumerate(peers):
            if read(p)[0] != "S":
                raise Failed("missing final heartbeat")
            send(p, "Q")
            words = read(p)
            if words[0] != "D" or len(words) != len(STATS) + 1 or p.wait(timeout=30) != 0:
                raise Failed(f"peer {slot} did not complete")
            s = dict(zip(STATS, map(int, words[1:])))
            validate_predictions(s, frames, early)
            if s["confirmed"] != frames or s["ack"] != frames or s["deepest"] > 7:
                raise Failed("invalid confirmation count or excessive rewind")
            if s["tv_blocks"] != s["gamepad_blocks"] or not 5 * frames <= s["tv_blocks"] <= 6 * frames:
                raise Failed("incomplete or duplicated output blocks")
            if ms and not (s["rewinds"] and s["predicted"] and s["replayed"]):
                raise Failed("delay did not exercise rollback")
            if ms and early and not (s["early_used"] and s["samples_judged"] > s["samples_exact"]):
                raise Failed("early input or correction path was inert")
            if not early and (s["early_used"] or s["samples_judged"]):
                raise Failed("samples unexpectedly enabled")
            if lag > 7 and not s["stalls"]:
                raise Failed("exceeded the replay budget without stalling")
            if not lag and (s["rewinds"] or s["predicted"]):
                raise Failed("unnecessary speculation with zero delay")
            if scheduler is not None:
                s.update(confirmed_rows=counts[slot], max_ticks_without_row=longest_silence[slot],
                         max_rows_in_tick=largest_batch[slot], last_row_tick=last_row[slot])
            if time_corrections:
                s["correction_ticks"] = correction_summary(timings[slot], s)
            results.append(s)
        if faults and not min(dropped, repeated, delayed):
            raise Failed("insufficient packet fault coverage")
        return {**({"late_stick": policy} if policy else {}),
                "heap_index": env.get("S4_HEAP_INDEX") == "1",
                "one_way_ms": ms, "scheduled_ticks": lag, "early": early,
                "faults": faults, "dropped": dropped, "duplicated": repeated,
                "held_two_extra_ticks": delayed, "loopback_datagrams": carried,
                "differences": 0, "peers": results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=int, default=600)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--bin-dir", type=Path, default=BINS)
    parser.add_argument("--time-corrections", action="store_true",
                        help="time complete DriverPeer ticks, grouped by rewind and forward step counts")
    policy_args(parser)
    args = parser.parse_args()
    if not 160 <= args.frames <= 10000:
        parser.error("use 160 to 10000 frames")
    env = benchmark_environment(diagnostic=True)
    with tempfile.TemporaryDirectory() as tmp:
        paths, meta, expected = scripts(Path(tmp), args.frames, args.bin_dir, env=env)
        runs = []
        for ms, early, faults in [(ms, True, False) for ms in (0, 40, 80, 120)] + [
                (80, False, False), (80, True, True)]:
            run = match(paths, expected, ms, early, faults, bins=args.bin_dir,
                        checkpoint=[args.stick_flag] if early and args.stick_flag else [],
                        time_corrections=args.time_corrections, env=env)
            runs.append(run)
            print(f"PASS {ms}ms ({run['scheduled_ticks']} ticks) early={early} faults={faults} "
                  f"2 x {args.frames} confirmed, 0 different", flush=True)
    report = {"scope": "synthetic, two child engines, UDP loopback, simulated one-way delay",
              "heap_index": env.get("S4_HEAP_INDEX") == "1",
              "task10_accepted": False, "reference": meta, "runs": runs}
    if args.stick_flag:
        report["late_stick"] = POLICIES[args.stick_flag]
    if args.report:
        with args.report.open("x", encoding="utf-8") as stream:
            json.dump(report, stream, indent=2)
            stream.write("\n")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, Failed, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Peer verification incomplete: {exc}")
