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

## Seven steps on the CPU match route after a1cba17

The partial archive route has a scripted two-player fight visible in the CPU
preview. Rebuilding its headless reference matched 220 consecutive frames
from 2940 and all 31 restores. This test has no live pads, network or display.
Windows x64 on an i9-9900K used Clang 23.1.7, optimized code, checked
returns, source slots and WATCH. Starts were 3000, 3060 and 3120, both ports,
one warmup and five measured repeats per port. Each correction checked
eight outputs including the forward step against the straight run.

The extra step profiler showed a distributed cost. On the paired RAM run,
median step times in order were 8.77, 9.52, 9.69, 9.99, 9.45, 8.28 and
8.91 ms. These are separate position medians. The 30 observed sums with
restore had a median of 68.95 ms. Every instrumented configuration missed.

Two separate uninstrumented comparisons ran in baseline, candidate,
candidate, baseline order. Values are nearest-rank milliseconds over 60
trials per row. The first three times include one restore and seven steps.
The full tick includes the checkpoint and hash work and the forward step.

| Comparison | Configuration | Median | P95 | Maximum | Full tick median | Misses |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| RAM | Standard | 99.66 | 158.93 | 472.18 | 168.59 | 60 |
| RAM | Paired RAM only | 114.46 | 148.49 | 184.63 | 201.55 | 60 |
| Combined | Standard | 128.81 | 229.88 | 276.20 | 221.56 | 60 |
| Combined | Local CPU, paired RAM and rounding | 81.23 | 122.65 | 148.30 | 142.46 | 60 |

All 1,920 compared points agreed. Host load varied. The fastest standard
sample in the combined comparison was 54.14 ms, faster than the fastest
candidate at 57.67 ms. The second comparison changes CPU flags as well
as the helpers. Neither comparison isolates a reliable production gain.
Both local options remain off by default. See [profiling](PROFILING.md)
for the opt-in build. A complete title, independent peers and the real
10,000-correction test are still outstanding.

Recompiling just the seven affected objects with the final CMake flags
and linking against the unchanged optimized objects matched another 240
points. That separate run measured 152.32 ms median, 208.22 ms p95 and
255.30 ms maximum. It missed in all 30 cases. The lower combined median
above did not hold across runs.
