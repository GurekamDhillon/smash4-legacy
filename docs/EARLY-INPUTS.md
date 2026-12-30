# Subframe networking • design history and measurement

## Original intent

The [original project plan](PLAN.md) assigns early inputs to task 10. [Hero's later decisions](VISION.md) also require correction, impaired connections, mixed landing settings and a stick change during hitlag. Keep authoritative game simulation at its original tick rate. Extra render poses are a presentation feature. An early report is a hint about the next authoritative poll. A late contradiction can also change an outstanding prediction before its commit arrives. These are separate effects.

[Arte's Kristal proposal](https://github.com/project-slippi/Ishiiruka/pull/285), the [pinned prototype](https://github.com/JulienBernard3383279/Kristal/tree/d392dd5a454e78e01382cf2572d20b2bd6698168) and [Input Integrity](https://www.input-integrity.com/) are the primary references. The original YouGame plan in `melee-sourceport/docs/YOUGAME_P2P_RANKED_PLAN.md` starts with independent P2P Direct, then timestamped input selection and an early-input experiment. Capture changes on actual device events. Bind samples to actual simulation polls. A fixed 16.68 ms prediction of the next wall-clock deadline can be wrong when either peer adjusts pace. Keep the final poll authoritative. [Slippi 3.7](https://github.com/project-slippi/Ishiiruka/releases/tag/v3.7.0) also ships this idea as Input Suggestions.

## What shipped in Melee Unlocked

* Native early input arrived in [9f7a1053](https://github.com/Hero88go/melee-unlocked/commit/9f7a1053). Slippi compatibility in e6478b84 uses a distinct path. Defaults changed more than once. d1cb9fc2 enabled early correction when a meaningful hint contradicts a simulated prediction. df947caf suppressed stick noise in the Melee dead zone. Keep exact S4 inputs for authoritative gameplay.
* The older December 23 audit found a reversed press after a newer release could leave a stale prediction. 452502fc added ordering. c165712b scored harm against the repeat-last baseline, supported small steps and bound the playing port at start. The old exact-stick trust rule had reportedly disabled hints in 70 of 123 logs. The old documentation about disabling after 24 guesses is outdated.
* [Current reviewed source](https://github.com/Hero88go/melee-unlocked/tree/731db08f8dec66045f43dcf21c7c2e7767278993) includes `port/runtime/host/early_input.cpp`, `early_input_rules.h`, `port/runtime/mu_net/input_transport.cpp`, `port/runtime/hle/slippi_input_suggestions.h` and `sourceport/game/shim/mu_online_prediction.inc`. Keep the roles of the native and Slippi paths separate. The original MU payload and dead zones cannot represent the S4 button, kind and trigger contract unchanged.

The archived YouGame October 28 staging report lists 39,520 matching checks across 24 client runs, with 13.7% fewer rewind events under fixed delay and 37.5% fewer with jitter. An earlier bot experiment was confounded by inputs tied to screen refresh. Historical results describe particular builds and links. They do not establish an advantage over Slippi in online play.

## Reproduced locally

Rebuilt the MU 3e6920df and 731db08f filters against saved axes from 42 games and the archived Slippi Rust filter 934f373d (Dolphin 79e04fe2). Of 715,372 adjacent pairs the MU threshold predicate selected 62,524 and Slippi selected 33,501. MU selected 29,023 additional pairs including 13,705 returns to neutral. Numbered MU and Slippi both retained the release on reordered delivery. The unnumbered MU test reproduced the stale press. A replay pair cannot show reports that happened between polls. The comparison excludes network latency, intervening samples and player response.

Run `tests/netplay/axis_coverage.cpp` on a locally supplied four-axis pair stream. At S4 hundredth scaling, the independent first-report probe offered 108,913 changes and covered 62,346 MU edges. The 178 missed edges were outside the original radius. Applying the MU clamp first covered every MU edge with 108,164 sends. Preserve the S4 range until real input traces establish safe normalization. No recordings are distributed here.

## S4 implementation and tests

* `host/subframe.h` uses actual committed boundaries, ordered serials and monotonic arrival times. It covers both directions, releases, tap jump, shield drop, C-stick, triggers and radial SDI. Edge changes bypass the analog timer. Subsequent movement can refine the same target at 2 ms intervals. Small in-zone reports have 4 ms spacing and a cap of three per target.
* `host/input_events.h` binds one port and separates the late read from the committed frame. Events between them can revise the following prediction. A stalled frame cannot advance the poll number. The direct session uses the same boundary for scripted and simulated pads. Raw GameCube adapter callbacks have been exercised with fabricated reports only. No physical controller claim.
* `net/driver_peer.h` can correct outstanding work at the next tick. Only confirmed inputs publish sound, checksums and results. First-use predictions are scored once at confirmation against repeating the latest real pad available at first use. Existing session transport orders revisions, bounds the window, resends commit history and distrusts repeatedly harmful guesses. Never make a provisional packet authoritative.
* Build `subframe link_matrix session_trial s4_direct_session headless` with [the session harness](../tests/session/README.md). Run CTest and `python tests/session/direct_session.py`. Run `python tests/session/pair.py --compare --profile legacy --frames 300 --report build/legacy-ab.json` and repeat with Vanilla and a fresh report. Run `python -m unittest discover -s tests/session -p "test_*.py"` as well.
* The virtual matrix holds commit and ACK bytes and arrival times fixed across ignored, unfiltered and filtered hints. All 50,400 confirmations matched a synthetic reference. The held-input case sent 239 of 2,400 possible hints and the continuously changing case sent 1,125. At 120 ms round trip with faults, held-input replay work fell from 874 to 758 frames. Rewind events rose from 212 to 215. At 300 ms both configurations incurred 446 stalled peer ticks.
* On independent localhost UDP clients with a synthetic guest, two profiles and early inputs on and off, 12,000 confirmed peer frames matched the reference. One 300-frame-per-case run rescued 171 first guesses in Legacy and 193 in Vanilla relative to holding each peer's last pad. No previously exact guess was lost on those traces. Total replay work increased from 3,693 to 3,825 frames for Legacy and from 3,743 to 3,989 for Vanilla. Socket timing varies. Measure several alternating orders before tuning.
* Build 065a505 on incomplete title data matched 120 seven-step endpoints. All missed 12 ms, with 99.258 ms median, 258.065 ms p95 and 497.137 ms maximum. A separate instrumented run put the cost primarily in seven game steps. Prediction-only draw hash access avoids redundant memory digests outside the timed interval. Keep independent full hashes for confirmation and replay.

* A second 12,000-frame localhost comparison under CPU contention rescued 118 and 183 first guesses in Legacy and Vanilla and introduced seven and six errors respectively. Stalled ticks rose from 747 to 1,151 and from 490 to 2,042 even as replay work fell. Treat these runs as correctness and scheduling observations. They cannot establish a speedup.
* The optimized partial-title rerun at `7a71bca` matched 220 frame rows across 31 restores for swaps, memory, threads, drawn output and sound. The 30 timed corrections changed RAM in every case and drawing in 25. Median restore took 1.056 ms, median seven steps 101.279 ms and median total 102.189 ms. All missed the 12 ms target, including the fastest at 74.179 ms. Profile game step cost before drawing performance conclusions from the hash change.

## Late stick comparison

Each line below combines the six links in [the comparison procedure](../tests/rollback/PAIR.md).
Both players send independent scripted inputs. Each arm reuses the same authoritative packet
bytes and impairment schedule. Only eligible late left-stick hints can wait for a correction.
Button edges and authoritative changes stay immediate. Each run used a Python UDP relay on one PC.

| Workload | Early setting | Rewinds | Replayed frames | Stalls |
| --- | --- | ---: | ---: | ---: |
| Partial title | Off | 105 | 489 | 8 |
| Partial title | Immediate | 148 | 567 | 8 |
| Partial title | Group late hints | 132 | 481 | 8 |
| Synthetic | Off | 1,750 | 8,260 | 8 |
| Synthetic | Immediate | 2,051 | 8,809 | 8 |
| Synthetic | Group late hints | 1,905 | 7,901 | 8 |

At 76dd3a1 the optimized partial-title run used 36 ticks per link after the same
3,000-frame prefix. It matched all 1,296 peer rows across 3,461 relayed datagrams.
The third arm used fresh peers with the existing experimental flag and a newly
checked linear reference. Against off, its replay counts changed by 0, -7, -2,
+3, -2 and 0 at 0, 40, 80, 120, 40/120 and 120/40 ms respectively.
Fewer replayed frames still came with more rewinds than off.

At dde23d7 the synthetic comparison used 600 ticks per link and matched all
21,600 peer rows. Each early setting made 519 correct first guesses out of
6,000, versus 260 for repeating the last pad. Early hints rescued 269 and
introduced 10 mistakes. These fast-changing scripts include deliberate
contradictions. Neither these counts nor the shorter partial route establish
human response time. Keep the immediate default while testing real inputs.

## Measuring provisional changes inside a full-title run

Use a muted headless pair with a known two-seat recording and an independent
uninterrupted reference. Pass `--compare --overlap-input --gesture-probe` to
`tests/session/title_pair.py` with the normal recording, image, game,
frame-count and binary arguments. Review the JSON through
`tests/session/title_reference.py`. A successful process exit only means the
comparison ran. Inspect each receiver's `sample_lead.gestures` separately.

In the early arm the worker briefly presses X with positive horizontal tilt,
reverses direction, then returns to the original recorded input on commit.
There are three opportunities on each controller. Both preceding and final
pads must have X released. Only strictly ordered receipts between adjacent
commits count. The receiver measures the first complete sequence in
`press_us` and `turn_us` relative to receipt of the target commit. Do not
interpret those times as device latency or as time saved on the display.

A long loading frame can leave both sample deadlines in the past. Only the
probe recovers a whole missed interval. The worker polls the session once per
read on the zero-delay link. Fixed-delay queues stay on their owner thread.
The ordinary launcher keeps its original clock and polling behavior.

On a 3,360-frame full-title recording the first build recorded zero complete
sequences at both receivers. With recovery and worker polling the two counts
were 2 and 3. The first press led commit receipt by 10,495 and 12,297
microseconds. The corresponding turns led by 3,997 and 6,481 microseconds.
All four pairs matched the same committed controls, state and output.
Total replayed frames for the early arm rose from 50 to 65 across both
clients. This single local comparison changes several things together.
Repeat in alternating order before drawing performance conclusions.

## Remaining acceptance

Compare three arms on the same timestamped capture and impairment trace. Use ordinary prediction, timestamped selection with hints off, then selection with hints on. Split early-only correction from final correction. Try coalescing insignificant speculative changes with the next useful update. Never defer an authoritative mismatch. Check ordering across rematches, one-sided opt-out, skew, disconnection, duplicate frames, physical adapter generations, and traffic under noisy sticks. The original 250 optional packets per second was an experimental ceiling to evaluate. Measure packet costs and never throttle commits.

Record p50/p95/p99 and worst physical input-to-display time, sample-to-commit lead, prediction gains and regressions, rewind counts, depth, total replayed steps, stalls, frame pacing, bytes per second, presented frames and hashes. Require original assets on the owner machine, a real game to results and rematch, two independent computers, 0/40/80/120 ms one-way tests, asymmetric jitter and long-distance play. Verify the complete 10,000 correction target separately. Seven frames at 60 Hz span about 117 ms of simulation. Direct connections cannot eliminate transit time. No claim of zero latency, measured superiority or complete live integration is supported by these results.
