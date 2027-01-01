# Seven-step correction experiments

## Matched whole-game comparison

The host at `8c86978` ran the optimized Windows x64 WATCH workload with the user-supplied full US title. The control used the unchanged guest translation. The second executable changed only the two generated units containing the three word-reversal sites. A third private experiment changed only one stereo filter unit. Each had its own binary and input manifest. The revision in the log identifies the common host. It cannot distinguish these three binaries by itself.

Each launch ran six seven-step windows, both input seats and five repetitions per seat. The runs used control, reversal, filter, filter, reversal, control order. Each run had 60 changed predictions and 480 checked correction points including the following frame. Every result agreed with the restored reference. The independent uninterrupted trace also agreed at all 48 reference frames per launch. Both reference recordings predate this host revision. Simulation work counts and scheduler switch totals agreed across the three binaries. No renders, sound playback or network timing enter this measurement.

| Variant | Samples | Simulation median | Restore + seven median | p95 | p99 | Worst | Below 12 ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| Control | 120 | 44.77 ms | 46.42 ms | 53.11 ms | 57.31 ms | 59.29 ms | 0 |
| Locked-cache reversal | 120 | 41.89 ms | 43.55 ms | 52.88 ms | 57.23 ms | 58.66 ms | 0 |
| Stereo filter | 120 | 43.21 ms | 44.76 ms | 51.11 ms | 52.90 ms | 56.36 ms | 0 |

Restore plus seven excludes capture, hashing, the following step and presentation. Each statistic is calculated on the individual summed samples. Matched by window, seat, repetition and run, the reversal was faster on 94 of 120 wall-time pairs and 107 of 120 simulation cycle pairs. The median paired wall-time ratio was 0.939. The filter was faster on 84 of 120 wall-time pairs with a ratio of 0.978. These are diagnostics on one machine. The previous full 10,000-trial result and the release deadline both remain in force.

## Reproduction

Build two private generated directories using the same compiler, input files, layout and optimization flags. Add [`--batch-reverse`](../../recomp/README.md) only to the second generator invocation. Check the per-unit differences and retain local hashes of both executables. The filter was a private experiment and is excluded from the distributed source. For each binary run the following with the same input recording and a fresh output directory.

```text
correction_cost IMAGE PADS 3132 3 78 5 GAME --step-profile --match-sweep
python -B tests/rollback/correction_cost.py --match-sweep OUT REFERENCE 3132 3 78 5
```

Use a matching revision for qualification. The historical comparison above explicitly used `--allow-cross-revision` for diagnostics. Reject mismatched inputs, work counters, predictions, frame hashes or output counts. Keep the change opt-in until the full uninterrupted and rollback suites pass on a release candidate.

The generator limits each batch to a single locked-cache bank, stops before a scheduler poll and executes the final iteration normally. It retains the scalar path when the final load could fault. Nine oracle tests passed, including 882 scalar-versus-batched cases across the three banks, unaligned starts, page boundaries, changed memory on resume and partial faults. Separate controls covered main RAM, other address spaces, empty loops and invalid patterns.

## How much work can a corrected frame reuse?

A separate instrumented run recorded 88,475 predicted and 89,070 corrected scheduler switches over 60 changed predictions. All 480 reference points matched. It executed every switch. The observer paired corresponding slots and checked thread identity, entry and exit CPU state, backedge counts, poll boundaries and elapsed guest time. It found 34,300 candidate switches, accounting for 33.1% of observed slice time. The busiest simulation slot spent only 5.72% of its time in that set.

Applying those proportions per step to the first control run and assuming every candidate costs zero gives a modeled 36.18 ms median and 44.64 ms worst case. No window meets the deadline even under this assumption. The model addresses only this particular reuse scheme. Matching CPU registers cannot prove that memory reads, writes, host calls, stack continuations or outputs are interchangeable. No cache or skipped guest work was enabled.

## Which frames account for the spikes?

Reanalysis of the same six historical launches at `8c86978` compared two pairs of frames selected on earlier runs. Use the following options on the sweep reader above. The historical reference requires `--allow-cross-revision`.

```text
--compare-frames 3143 3144 --compare-frames 3152 3149
```

Each comparison uses two steps from a single changed prediction, preserving start, seat and repetition. Overlapping starts stay separate. For each metric the reader reports the count of higher target costs, the median paired difference and the median target/control ratio. A missing cycle counter removes only that cycle pair. The final column gives the range of the six run medians.

| Start | Target / control | Target slower by wall time | Higher thread cycles | Wall ratio |
|---|---|---:|---:|---:|
| 3139 | 3143 / 3144 | 59/60 | 59/60 | 1.42–1.49 |
| 3142, held prediction | 3143 / 3144 | 60/60 | 60/60 | 1.42–1.47 |
| 3147 | 3152 / 3149 | 58/60 | 58/60 | 1.25–1.31 |

In all 180 comparisons, replacing just the target time with its control time would still miss the strict deadline after charging the actual restore and other six steps. No execution was altered.

The separate scheduler observer gives ten paired samples per start. Frame 3143 in slot 25 took 128 poll-ending slices against 63 on the control, with 1.52 and 1.54 ms of extra median slot time across the two starts. Slot 8 took 36 against 34 but added 0.78 and 0.82 ms. At frame 3152, slot 25 took 139 against 101 (+0.89 ms), and slot 8 took 39 against 32 (+0.72 ms). Slot 18 had a slightly lower median paired cost for all three windows.

Profile the extra work between waits in slot 25 and the duration of individual slices in slot 8, especially at 3143. Check slot 18 separately for recurring cost. A poll-ending slice includes guest work up to the poll. These measurements cannot isolate the cost of polling itself, identify a specific guest function, or justify skipping any work.
