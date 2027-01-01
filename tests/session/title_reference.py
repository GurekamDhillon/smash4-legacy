"""Check single, paired or four-delay title runs against one uninterrupted trace.

This is an offline diagnostic. The trace revision is checked, but a receipt
alone does not attest the peer binary, live input, rendering or remote play.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory

import title_pair
from direct_session import check, offline_digest
import review_seats
import verify


def packed(fields):
    """Independent host/pad_wire.h encoding of one validated script record."""
    kind, held, *values = fields
    buttons = 0
    if held != "none":
        for name in held.removesuffix("+").split("+"):
            buttons |= 1 << review_seats.BUTTONS.index(name)
    value = (("none", "gamepad", "pro", "gamecube").index(kind) << 17) | buttons
    for x in map(int, values[:4]):
        value = value * 201 + abs(2*x) - (x < 0)
    for x in map(int, values[4:]):
        value = value * 101 + x
    return value.to_bytes(8, "little")


def controls(recording, frames, *, gesture=False, legacy_landing_pilot=False):
    with TemporaryDirectory() as folder:
        seats = title_pair.split_recording(recording, frames, Path(folder),
                                           legacy_landing_pilot=legacy_landing_pilot)
        changes = []
        for seat in seats:
            rows = map(str.split, seat.read_text().splitlines()[1:])
            final = {int(row[0]): row[2:] for row in rows}
            if gesture:
                stride = min(80, (frames - 1) // 3)
                for i in (3, 2, 1):
                    target = frames - stride*i
                    before = final[max(t for t in final if t < target)]
                    current = final.get(target, before)
                    check(before[0] == current[0] and
                          all("x" not in pad[1].split("+") for pad in (before, current)),
                          "gesture needs X released on one connected device")
            changes.append({t: packed(fields) for t, fields in final.items()})
    h = hashlib.blake2b(digest_size=32)
    last = [b"", b""]
    for tick in range(frames):
        for slot, updates in enumerate(changes):
            last[slot] = updates.get(tick, last[slot])
            h.update(last[slot])
    return h.hexdigest()


def checked_runs(receipt, frames, *, legacy_landing_pilot=False):
    """Yield every pair in its recorded mode, checking both comparison arms."""
    title_pair.check_landing_profile(receipt)
    if legacy_landing_pilot:
        # Only review_direct constructs this single-pair envelope. Never
        # reuse the pilot switch for a loopback comparison or a matrix.
        check(set(receipt) == {"peers", "delay_ms", "stress", "overlap_input"},
              "expected a single direct Legacy landing pair")
    stress = receipt["stress"]
    overlap = receipt.get("overlap_input", False)
    check(type(overlap) is bool, "invalid capture mode")
    check(type(stress) is bool, "invalid stress flag")
    matrix = "runs" in receipt
    gesture = receipt.get("gesture_probe", False)
    check(type(gesture) is bool and (not gesture or (overlap and not stress and not matrix)),
          "invalid gesture mode")
    if matrix:
        check(not stress and not {"baseline", "peers", "comparison", "delay_ms"}.intersection(receipt),
              "mixed or stressed delay matrix")
        runs = receipt["runs"]
        check(isinstance(runs, list) and len(runs) == len(title_pair.DELAYS), "incomplete delay matrix")
    else:
        runs = [receipt]
    for i, run in enumerate(runs):
        delay = run["delay_ms"]
        check(type(delay) is int and delay in title_pair.DELAYS, "invalid delay")
        if matrix:
            check(set(run) == {"baseline", "peers", "comparison", "delay_ms"}
                  and delay == title_pair.DELAYS[i], "unexpected delay matrix row")
        early = run["peers"]
        if matrix or "baseline" in run or "comparison" in run:
            check("baseline" in run and "comparison" in run, "incomplete comparison")
            baseline = run["baseline"]
            for pair, full in ((baseline, True), (early, False)):
                games = title_pair.validate(pair, frames, "headless-title", full, delay,
                                            stress=stress, overlap=overlap and not full, gesture=gesture and not full)
                yield delay, full, games
            # Recompute from each raw pair. JSON comparison also rejects e.g.
            # true in place of a count of one, unlike Python dict equality.
            calculated = title_pair.compare(baseline, early, stress=stress, overlap=overlap, gesture=gesture)
            check(json.dumps(run["comparison"], sort_keys=True) == json.dumps(calculated, sort_keys=True),
                  "comparison summary disagrees with receipts")
        else:
            full = early[0]["games"][0]["early_inputs"] is False
            yield delay, full, title_pair.validate(early, frames, "headless-title", full, delay,
                                                   stress=stress, overlap=overlap, gesture=gesture,
                                                   legacy_landing_pilot=legacy_landing_pilot)


def replay_ranges(games, fight):
    """Pool observations, never ranks. Exclude any following forward step."""
    groups = {"before": [], "crossing": [], "from_fight": []}
    for game in games:
        for head, advanced, call, *phases in game["depth7_windows"]:
            key = "before" if head <= fight else "crossing" if head - 7 < fight else "from_fight"
            groups[key].append(sum(phases))
    return {key: title_pair.timing_distribution(values) for key, values in groups.items()}


def review(receipt, trace, recording, revision, frames, fight):
    check(receipt["scope"] == "headless loopback" and receipt["gameplay_accepted"] is False,
          "expected a headless loopback result")
    for run in receipt.get("runs", [receipt]):
        check(isinstance(run, dict), "invalid loopback report")
        for side in ("peers", "baseline"):
            for peer in run.get(side, []):
                check(isinstance(peer, dict), "invalid game receipt")
                check(peer.get("transport", "loopback") == "loopback",
                      "unexpected transport in loopback report")
    return compare_reference(receipt, trace, recording, revision, frames, fight)


def review_direct(peers, trace, recording, revision, frames, fight, *, delay_ms=0,
                  legacy_landing_pilot=False):
    """Check two raw direct stdout records. No claim of remote provenance."""
    check(isinstance(peers, (tuple, list)) and len(peers) == 2, "need both direct peers")
    check(type(delay_ms) is int and delay_ms in title_pair.DELAYS, "invalid expected direct delay")
    check(re.fullmatch("[a-f0-9]{40}", revision) and int(revision, 16), "invalid direct revision")
    for slot, peer in enumerate(peers):
        check(isinstance(peer, dict) and peer.get("transport") == "direct" and
              peer.get("source_revision") == revision, "wrong direct transport or revision")
        games = peer.get("games")
        check(isinstance(games, list) and len(games) == 1 and isinstance(games[0], dict)
              and isinstance(games[0].get("depth7_windows"), list), "missing direct timing record")
        # Fixed-delay direct sessions postdate both counters. Do not accept
        # older loopback recording shapes on this path. validate() below
        # checks each counter and the queue against the requested delay.
        if delay_ms:
            check("paced_stalls" in games[0] and
                  (not games[0].get("overlap_input") or "overlap_receive_polls" in games[0]),
                  "missing direct delay counters")
        check(peer.get("slot") == slot and isinstance(games[0].get("transcript"), str)
              and re.fullmatch("[a-f0-9]{64}", games[0]["transcript"])
              and int(games[0]["transcript"], 16), "missing slot or direct session transcript")
    receipt = dict(peers=peers, delay_ms=delay_ms, stress=False,
                   overlap_input=peers[0]["games"][0]["overlap_input"])
    result = compare_reference(receipt, trace, recording, revision, frames, fight,
                               legacy_landing_pilot=legacy_landing_pilot)
    # delay_ms is the local fault injector setting, never measured network lag.
    result["injected_delay_ms"] = result.pop("delay_ms")
    result.update(scope="headless direct", independent_machines_verified=False)
    if legacy_landing_pilot:
        result.update(profile="legacy", legacy_landing_pilot=True)
    return result


def compare_reference(receipt, trace, recording, revision, frames, fight, *, legacy_landing_pilot=False):
    check(16 <= frames <= 65535 and 0 < fight < frames, "invalid reference interval")
    pairs = list(checked_runs(receipt, frames, legacy_landing_pilot=legacy_landing_pilot))
    meta, rows = verify.read_trace(trace, 0, frames, 0, boot_until=fight-1,
                                   legacy_landing_pilot=legacy_landing_pilot)
    check(re.fullmatch("[0-9a-f]{40}", revision) and meta["revision"] == revision and
          meta["system_functions_missing"] == "0", "wrong reference build or unresolved services")
    pads = controls(recording, frames, gesture=receipt.get("gesture_probe", False),
                    legacy_landing_pilot=legacy_landing_pilot)
    records = [s for line in recording.read_text(encoding="utf8").splitlines()
               if (s := line.partition("#")[0].strip())]
    check(review_seats.script_id(records) == meta["script"], "reference recording differs")
    check(all(0 <= int(row[1]) < 2**32 for row in rows), "invalid reference swap counter")
    state, output = offline_digest(rows)
    swaps = int(rows[-1][1])
    result = dict(frames=frames, peers=2, stress=receipt["stress"], reference_revision=revision,
                  swaps=swaps, gameplay_accepted=False)
    if receipt.get("overlap_input"):
        result["overlap_input"] = True
    if receipt.get("gesture_probe"):
        result["gesture_probe"] = True
    modes = []
    located = "depth7_windows" in pairs[0][2][0]
    for delay, full, games in pairs:
        for game in games:
            check(("depth7_windows" in game) == located, "inconsistent window coverage across delays")
            for key, value in (("controls_digest", pads), ("swaps", swaps), ("state_digest", state),
                               ("output_digest", output), ("tv_blocks", pairs[0][2][0]["tv_blocks"]),
                               ("pad_blocks", pairs[0][2][0]["pad_blocks"])):
                check(game[key] == value, "reference mismatch on " + key)
        mode = dict(delay_ms=delay, early_inputs=not full)
        if located:
            mode.update(fight_from=fight, depth7_replay_ranges_ns=replay_ranges(games, fight))
        modes.append(mode)
    result.update(modes[0] if len(modes) == 1 else {"runs": modes})
    return result


def load_receipt(path):
    def unique(fields):
        record = dict(fields)
        check(len(fields) == len(record), "duplicate receipt field")
        return record
    data = json.loads(path.read_text(encoding="utf8"), object_pairs_hook=unique)
    check(isinstance(data, dict), "expected one receipt object")
    return data


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    for arg in ("receipt", "trace", "recording"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--frames", type=int, required=True)
    parser.add_argument("--fight", type=int, required=True)
    parser.add_argument("--direct-peer", type=Path, metavar="P2",
                        help="read the receipt argument as P1 stdout and this file as P2 stdout")
    parser.add_argument("--delay-ms", action="append", choices=tuple(map(str, title_pair.DELAYS)),
                        help="expected one-way injection for --direct-peer (default 0)")
    parser.add_argument("--legacy-landing-pilot", action="count", default=0,
                        help="scripted direct Legacy automatic landing only, X and zero windows on both seats")
    args = parser.parse_args(argv)
    if args.legacy_landing_pilot and (args.direct_peer is None or args.legacy_landing_pilot != 1):
        parser.error("--legacy-landing-pilot requires --direct-peer and may be given only once")
    if args.delay_ms and (args.direct_peer is None or len(args.delay_ms) != 1):
        parser.error("--delay-ms requires --direct-peer and may be given only once")
    try:
        receipt = load_receipt(args.receipt)
        inputs = (args.trace, args.recording, args.revision, args.frames, args.fight)
        if args.direct_peer is not None:
            result = review_direct([receipt, load_receipt(args.direct_peer)], *inputs,
                                   delay_ms=int(args.delay_ms[0]) if args.delay_ms else 0,
                                   legacy_landing_pilot=bool(args.legacy_landing_pilot))
        else:
            result = review(receipt, *inputs)
        print(json.dumps(result))
    except (OSError, ValueError, KeyError, IndexError, TypeError, OverflowError, RuntimeError,
            verify.Failed) as exc:
        parser.exit(1, str(exc) + "\n")


if __name__ == "__main__":
    main()
