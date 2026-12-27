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
