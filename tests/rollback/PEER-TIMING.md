# Timed checkpoint peers

Optimized Windows build c7ba2cc, WATCH, private partial-title input. The two peers used UDP loopback on one PC. Each comparison booted a separate linear reference and replayed the same prefix through tick 2999. All four runs agreed on the initial hashes, build, route and checkpoint. Each side then received its own scripted input for 48 ticks. Early samples are simulated one tick ahead with deliberate errors. No packet faults were injected.

| One-way delay (ms) | Early input | Confirmations | Corrections | Replayed frames | Ticks at least 12 ms | Worst correction tick (ms) |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 120 | Immediate | 96 | 39 | 234 | 39 | 165.83 |
| 80 | Immediate | 96 | 39 | 164 | 39 | 117.17 |
| 80 | Group late stick updates | 96 | 35 | 135 | 35 | 114.84 |
| 80 | Off | 96 | 28 | 137 | 28 | 128.54 |

All 384 confirmations matched, including the muted audio check. All 141 correction ticks missed 12 ms. At 120 ms each peer measured four seven-frame corrections with a forward step. The two median tick costs were 139.30 and 148.80 ms. The clock includes saves and hashes. These are different from [restore plus seven steps](TIMING-48.md).

At 80 ms the experimental policy replayed 29 fewer frames than immediate hints but only two fewer than disabling hints. It also triggered seven more corrections than disabling hints. No change of default or claim of a latency win is justified by this short route. Background load varied and the timing excludes network transit and display.

Follow [the profiling guide](PROFILING.md) to repeat with the same private route. For 80 ms use separate reports for default, `--coalesce-late-stick` and `--no-early`. A separate synthetic matrix confirmed 1,152 outputs across six schedules and two settings. None of these results replace full-match or two-PC validation.

## Local CPU comparison at e2c56cc

Partial title only. Median restore plus seven steps fell from 78.28 to 58.83 ms across 60 trials per build. All 960 comparisons agreed. The CMake rebuild matched another 240 outputs at 54.82 ms median. All 150 trials missed 12 ms. Real-match timing remains open.

With the same incomplete base and reference, compare local, portable, portable, local in order. Each block covers ticks 3000, 3060 and 3120, both player slots and five repeats. Each trial checks eight points. Pooled nearest-rank medians use 60 samples per configuration. The fastest trial in the comparison took 48.66 ms. These timings exclude the next forward frame, network and rendering. Host load varies.

Pass -DS4_LOCAL_HOT_UNITS=ON to CMake on the test host to tune five translation units. Keep this build local. The separate 30-trial rebuild had a p95 of 69.03 ms. Its revision carries the -localcpu suffix, so only allow cross-revision comparison when deliberately checking against the same portable reference. Use OFF for portable builds.

## Profile-guided compilation diagnostic after PR 56

Trained the five local units on a single partial-title window at 3000, then compared a separate profile-use build with the local CPU option across starts 3000, 3060 and 3120. Each build matched 240 reference points. All 60 restore-plus-seven samples missed 12 ms. Profile-use median and p95 were 115.17 and 304.04 ms. Local CPU median and p95 were 117.70 and 161.14 ms. Other work overlapped and the trial was sequential, so the small median difference does not establish an improvement. The first window overlaps training. Keep the experiment private and leave defaults unchanged.
