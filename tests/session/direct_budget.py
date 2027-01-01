"""Pool private scripted direct corrections against one uninterrupted reference.

Run once per profile and recording. Repeat --pair MS SLOT0 SLOT1 for each
distinct session. Both peers use the same one-way injection. --fight is
the first reviewed combat tick and --end is exclusive. The operator must
verify the interval and the origins of the records separately.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

from direct_session import check
import title_pair
import title_reference as ref


def fingerprint(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").digest()


def pool(pairs, trace, recording, revision, frames, fight, end, *, legacy_landing_pilot=False):
    """Each input is (expected delay, [raw slot 0, raw slot 1])."""
    check(all(type(n) is int for n in (frames, fight, end)) and
          0 < fight <= end - 7 and end <= frames, "invalid active fight interval")
    check(type(legacy_landing_pilot) is bool, "invalid landing mode")
    reference = fingerprint(trace), fingerprint(recording)
    seen = set()
    trials, measured, excluded = Counter(), Counter(), Counter()
    times = {ms: [[], []] for ms in title_pair.DELAYS}
    worst = None
    for trial, (delay, peers) in enumerate(pairs, 1):
        result = ref.review_direct(peers, trace, recording, revision, frames, fight,
                                   delay_ms=delay, legacy_landing_pilot=legacy_landing_pilot)
        check(result["scope"] == "headless direct" and result["reference_revision"] == revision
              and result["injected_delay_ms"] == delay and result["gameplay_accepted"] is False
              and result["independent_machines_verified"] is False, "unexpected review scope")
        check(reference == (fingerprint(trace), fingerprint(recording)), "changed reference inputs")
        # review_direct has checked slots, both source revisions, agreement
        # on a nonzero transcript and every timing summary against raw rows.
        transcript = peers[0]["games"][0]["transcript"]
        check(transcript not in seen, "duplicate direct transcript")
        seen.add(transcript)
        trials[delay] += 1
        sampled = False
        for slot, peer in enumerate(peers):
            for head, advanced, call, *phases in peer["games"][0]["depth7_windows"]:
                check(call > 0 and min(phases) > 0, "zero-duration correction phase")
                # head is exclusive. A forward step in the enclosing call
                # does not belong to the seven replayed ticks [head-7, head).
                if head - 7 < fight or head > end:
                    excluded[delay] += 1
                    continue
                duration = sum(phases)
                times[delay][slot].append(duration)
                sampled = True
                if worst is None or duration > worst["restore_plus_seven_ns"]:
                    worst = dict(trial=trial, slot=slot, injected_delay_ms=delay,
                                 first_tick=head-7, end_exclusive=head, call_ns=call,
                                 with_forward=bool(advanced), restore_ns=phases[0],
                                 steps_ns=phases[1:], restore_plus_seven_ns=duration)
        measured[delay] += int(sampled)
    check(seen, "need at least one direct pair")

    # Count corrections per seat, but count a pair only once as a trial.
    # Missing measurements keep null ranks even when a trial completed.
    groups = []
    combined = []
    for ms, slots in times.items():
        samples = slots[0] + slots[1]
        combined.extend(samples)
        groups.append(dict(injected_delay_ms=ms, trials=trials[ms], trials_with_samples=measured[ms],
                           excluded_windows=excluded[ms], replay_ns=title_pair.timing_distribution(samples),
                           per_slot_ns=[title_pair.timing_distribution(rows) for rows in slots],
                           missing_slots=[i for i, rows in enumerate(slots) if not rows]))
    return dict(scope="headless direct", profile="legacy" if legacy_landing_pilot else "vanilla",
                legacy_landing_pilot=legacy_landing_pilot, reference_revision=revision,
                frames=frames, fight=fight, end_exclusive=end, deadline_ns=title_pair.DEADLINE_NS,
                trials=len(seen), trials_with_samples=sum(measured.values()),
                excluded_windows=sum(excluded.values()), replay_ns=title_pair.timing_distribution(combined),
                shortfall_to_10000=max(0, 10_000 - len(combined)),
                worst=worst, delays=groups,
                missing_trial_delays_ms=[ms for ms in times if not trials[ms]],
                missing_sample_delays_ms=[ms for ms in times if not measured[ms]],
                gameplay_accepted=False, independent_machines_verified=False, release_accepted=False)


def load_pairs(entries):
    for delay, left, right in entries:
        check(delay in tuple(map(str, title_pair.DELAYS)), "invalid expected delay")
        yield int(delay), [ref.load_receipt(Path(left)), ref.load_receipt(Path(right))]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--pair", nargs=3, action="append", required=True, metavar=("MS", "SLOT0", "SLOT1"))
    for name in ("trace", "recording"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--revision", required=True)
    for name in ("frames", "fight", "end"):
        parser.add_argument("--" + name, required=True, type=int)
    parser.add_argument("--legacy-landing-pilot", action="count", default=0)
    args = parser.parse_args(argv)
    if args.legacy_landing_pilot > 1:
        parser.error("supply --legacy-landing-pilot only once")
    try:
        report = pool(load_pairs(args.pair), args.trace, args.recording, args.revision, args.frames,
                      args.fight, args.end, legacy_landing_pilot=bool(args.legacy_landing_pilot))
        print(json.dumps(report, allow_nan=False, indent=2))
    except (OSError, ValueError, KeyError, IndexError, TypeError, OverflowError,
            RuntimeError, ref.verify.Failed):
        parser.exit(1, "Incomplete, repeated or inconsistent direct evidence. Review both slots of each trial.\n")


if __name__ == "__main__":
    main()
