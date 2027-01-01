# Coverage and pacing after PR 173

Tested runtime 2f1486c8e8ec628a25e9c87966cb464e592cc642 on Windows
x64 and Intel UHD 630. All runs used the same local optimized Clang
build with the PSQ zero setup, US base plus update, tick zero, recorded
GamePad and Pro input, no save folder, no scene clears and heap indexing
off. All game data, input and captures stayed local.

## Default versus fixed coverage

Two fresh processes ran from boot through 13430. Only S4_FIXED_COVERAGE
changed from 0 to 1. Native dimensions, no warm-up, scanout tracing on.
Both exited successfully with zero missing system functions and issued
2820 of 2820 draws, none approximate. Each rendered 13345-13351 and
13427-13430. Both screens were fresh on all 11 rendered frames.

The command below compared all 86 logged state rows and the six nonblank
TV and GamePad pairs. All matched. The same six RGB images also matched
the earlier native reference from the [continuous review](continuous-match-review.md).

```text
python -B tools/audit_replay.py DEFAULT FIXED --window 13345 13430 --samples 13349 13351 13430
```

This is a window comparison. The launcher checked both exit codes.
The log audit did not independently verify executable fingerprints.
No differing output was found to trace to a draw or attachment.
Intermediate attachments were not compared. The [older eight differences](uhd630-handoff.md)
among 32 pairs at one-third scale with wide blend prompted the separate repeat below. That test
compared default against default, with a different draw schedule.
Neither comparison establishes Cemu parity.

## Continuous timing

This separate process used fixed coverage, one-third scenes, wide blend,
and a warm pipeline cache (543 of 545 known). It drew 2570960 of 2570960
draws. The final state at 14600 matched the [earlier indexed run](heap-and-register-review.md).
Only the final state was logged for this timing run.

```text
--frames 14601 --from 14600 --draw card --draw-from-to 2490-14600 --warm-up 60
python -B tools/match_pacing.py RUN
```

| Range | Mean FPS | p95 ms | Above 1000/60 ms | Longest late streak | TV / pad changes |
| --- | ---: | ---: | ---: | ---: | ---: |
| 2490-14600 | 54.05 | 33.103 | 5460/12111 | 1176 | 11649 / 11648 |
| 2673-10580 | 59.45 | 24.199 | 2991/7908 | 17 | 7582 / 7582 |
| 11201-12378 | 29.79 | 50.382 | 1176/1178 | 1176 | 1178 / 1178 |
| 13163-14600 | 59.67 | 19.826 | 615/1438 | 23 | 1438 / 1438 |

The three subsets use the same windows as the earlier review. The
headless signature counts are changes from the previous fresh sample.
No physical presentation was measured. This does not clear stable
60 Hz or distinct presentation above 120 FPS.

| Range | Mean game incl. driver ms | Drawing ms | Waiting ms |
| --- | ---: | ---: | ---: |
| Combat | 11.414 | 5.139 | 0.269 |
| Results | 26.491 | 7.074 | 0.004 |
| Rematch | 10.002 | 6.517 | 0.241 |

The longest late streak started at 11203. Game plus bookkeeping alone
exceeded the budget on average during results. GPU work overlaps CPU
work. Full-route GPU p95 was 27.33 ms. Further profiling should isolate
game and driver cost during results and split GPU transfers from render
passes during combat. The earlier run used another revision and heap
setting. The difference between runs cannot isolate a single change.

## Other checks on the same base

The [single-tag regression](../presentation/host.cpp) added in c7b78a6
passed 328 checks including temporary profile reload, simultaneous claims,
both initial owners, independent claims, button mapping, buffer and landing.
All 13 presentation programs passed. The existing mirror swap case covers
reconnection and rematch. Two mode runs agreed across seeds 0, 71 and
4294967295 with 64 draws each, including reversed enumeration and
restart. Synthetic timing and video grouping passed 11 checks and the
save destination test passed seven. Physical rumble, opening playback
with sound, in-title edits and discard, and independent hardware remain
unverified. These checks used synthetic controls, not physical pads.

## Repeat of the old scaled capture schedule

Two more fresh processes on 2f1486c used the original 13e6a35 test
input, default coverage, one-third scenes and wide blend. Both used
the same executable fingerprint, recomputed input ID and tick zero.
Both exited with code zero and reported no missing system functions.

```text
--draw card --frames 14601 --from 14599 --sample-only --pictures 2490,2940,3050,3700,5500,8500,10580,11480,11800,12600,12980,13351,13430,13540,13763,14600
```

Each process issued 10656 of 10656 draws. All 48 drawn frames were
fresh on both screens. All 32 nonblank TV and GamePad pairs agreed
between the two runs, including 13430. The former eight mismatches
did not recur in this pair. No divergent output was available to
trace to an attachment. The two state rows at 14599 and 14600 agreed
with each other and the old reference. This deliberately limited
state logging, so the result is a picture comparison only.

Across revisions, 28 of 32 RGB pairs differed against each of the old
runs, first on both screens at 2940. The older build is not a visual
reference for correctness. Compare with independent Cemu captures
before deciding whether these changes improve fidelity.

The separate stage identity test in d6c6ae0 checked both controllers
with a reordered catalog. The selected stage, variant and preview
survived rematch. All 1030 session checks passed. The stage harness
also accepted two controls and rejected 25 malformed synthetic cases.
