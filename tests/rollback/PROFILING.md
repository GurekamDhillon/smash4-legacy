# Locating slow seven-frame replays

## Windows scheduling measurement on 1 January 2027

The archived Windows WATCH host with a private scheduler observer
replayed six starting points, two seats and five trials per seat.
All 60 changed forecasts matched through 420 corrected steps and
the 60 following steps. All 60 missed the strict 12 ms deadline.
Restore plus seven steps took 42.302 ms at best, 52.557 ms at the
median, 64.371 ms at p95 and 68.201 ms at worst. This diagnostic
does not replace the 10,000-trial candidate check.

Out of 89,070 switches, 77,790 slices were observed. The reader
located all 74,200 poll returns in those slices. Slots 8, 18 and
25 accounted for 14,750, 21,150 and 38,300 respectively. In two
matched comparisons of frames 3143 and 3144, slot 25 ran 65 extra
polls and took about 1.57 ms longer. Frames 3152 and 3149 differed
by 38 polls and 1.16 ms in that slot.

Two compilation units accounted for 29,420 of the slot's poll
returns. The time belongs to the whole slice preceding each poll.
Attribution to its return address cannot isolate a particular guest
instruction. Keep the poll sequence and step boundaries intact when
testing a change and compare the same frames in both execution orders.

Diagnostic receipt SHA-256
`fd150f7eb21291bc5916c3eb02c8116bd63a3be99d1bf0c3df525a87a710e4a5`.

## Comparing free-list insertion

Use separate build folders with `-DS4_LOCAL_HEAP_TAIL=OFF` (default)
and `-DS4_LOCAL_HEAP_TAIL=ON`. The latter records `-heap-tail` in
the revision. Both check the final free extent and its predecessor
directly in guest memory. The optional path probes up to 15 additional
links before falling back to the forward scan. Run `tests/os/heap_order.cpp`
both ways first. High-address clusters can cost extra reads.
Compare the same title, inputs and seven-step windows in alternating
order, check all state hashes and compare timing tails. A reduction
in heap reads alone does not establish a faster correction.

## Timing a peer correction

Build the test guest first. Point both programs at the same build directory.

```powershell
cmake --build build/driver-fixture/out --target headless peer_trial
python tests/rollback/peers.py --frames 600 --time-corrections --report build/peer-ticks.json
```

Use `--bin-dir` to select other builds of the same fixture. Each peer times
`DriverPeer::tick` on the steady clock after packet receipt and before printing
results. This includes checking predictions, restoring, saving checkpoints,
replaying, hashing intermediate outputs, advancing when possible, and checking
the confirmed audio. Loopback transit, log writes, device output, graphics
presentation and real title workloads are outside the measurement.

Read `runs[].peers[].correction_ticks` by replay depth **and** forward step.
A depth of seven with one forward step means eight simulations in that tick.
The reader checks count, replay total and maximum depth against each peer's
counters. It compares confirmed states against the independent headless log.
An empty list means no corrections. The synthetic report cannot approve
the real-match budget.

For the optimized title build, pass the same switch to the checkpoint
runner. Use a two-controller input script that reaches the chosen start.

```powershell
python tests/rollback/checkpoint_pair.py --bins $bins --image $image --game $game --script $route --origin 3000 --frames 48 --ms 120 --time-corrections --report private/checkpoint-cost.json
```

The runner first records a straight reference, then boots two separate
peers from the same prefix. Each peer gets only its own future controls.
The early samples are scripted and the one-way delay is simulated.
Add `--partial-archives $loose` for an incomplete base diagnostic. To
compare the six paired schedules, replace `--ms 120` with `--matrix`.
Timing groups remain in the private report, including when using
`--record-progress`. Do not average percentiles across players or
combine the correction-tick distribution with the restore-only benchmark.

## Cost of a deep correction

Use `responsive_by_port` to see which player and checkpoint to reproduce.
Only trials where the wrong input changed memory or drawing enter these
groups. A missing port has no responsive samples. Each group reports the
number of distinct starts separately from the number of repeated trials.
The median (nearest rank) and worst rows are ranked by restore plus seven
steps. Each row keeps that trial's original stage times in nanoseconds.
If `steps_alone_at_or_over_12` equals the sample count, faster restores
alone cannot bring any of those corrections under budget. The overall
summary still includes inert trials and the real-match gate is unchanged.

The diagnostic parser reports `load_plus_seven_ms` for the budget comparison.
For each trial it adds the measured restore and seven simulation steps before
ranking the samples. P50, P95 and P99 use nearest rank. The threshold counts
every sample at or above 12,000,000 ns before formatting. Compare the same
inputs, build settings and checkpoint sequence in both orders. Keep the
inclusive `seven_ms` value too. A fast simulation can still miss a frame
after repeated saves, hashes or display work. A trial log must retain the
partial-title marker and must never be submitted for live acceptance when
the installation is incomplete.

The release clock in `rollback_trial` still measures one restore and seven
steps. A real peer can also cross six older checkpoints, save six new ones
and hash each corrected frame. Use `correction_cost` to time that driver
work separately. It also measures the eighth forward frame. No network
exchange, peripheral polling, presentation or live approval is involved.

Use the same optimized checkout, input, generator and private image in all
comparisons. Set `S4_REVISION` to the source commit when configuring CMake.
The following example uses an existing synthetic fixture build and its
straight headless log with restore checks. Run from the repository root.

```powershell
cmake -S tests/session -B build/session "-DS4_REVISION=$(git rev-parse HEAD)" -DS4_PAGE_DIGEST_MODE=VERIFY -DS4_PROFILE_SLICES=OFF
cmake --build build/session --target correction_cost
build/session/driver/correction_cost.exe build/driver-fixture/gen/image.bin build/driver-fixture/input.txt 10 4 20 3 | Set-Content -Encoding ascii build/cost-verify.txt
python tests/rollback/correction_cost.py build/cost-verify.txt build/driver-fixture/run1.txt 10 4 20 3
python tests/sched/hash_checks.py
```

The four numbers select the first checkpoint, window count, stride and
measured repeats per port. One warmup per port precedes measurement.
Append the game directory and loose archive directory to the executable
for an incomplete-title diagnostic. Keep both local. A partial trace can
only be compared with another partial trace. Use a fresh log per run.
Compare only runs whose independently checked reference rows match. Generate
the straight log with the matching revision. Pass `--allow-cross-revision`
only for a deliberate comparison. The reader labels differing or unknown
revisions. Inert trials contribute to timings and compared points, but only
windows where the wrong input changed memory or drawing count as corrected.

The executable checks each of eight points for each correction, including
frame, swap count, guest memory, threads, drawing and sound. The reader
compares the independent reference frames and rejects omitted samples,
reordered rows and impossible totals. The summary arrays show minimum,
median and maximum. `seven_ms` includes one restore from the oldest required
checkpoint, six captures, seven steps and seven hashes. `full_ms` adds the
next capture, step and hash. The separate phase medians need not add up.
`loaded` counts restored pages and `saved` counts captured pages.

### Testing a stale remote pad

Append `--hold-last` to keep the tested port's last pad from just before
the window for all seven predicted ticks. The other port follows the
script. Each corrected pass uses the actual script for both. Start at
tick one or later and preserve the device kind. The default still forces
the test port's horizontal axis to the opposite extreme. The reader
distinguishes `held` and `opposite_x` runs. Use `changed` to separate
windows with a visible or memory difference from inert replays.

The GamePad-Pro route presses A at 3010 and releases at 3016. Using
`3010 1 8 5` starts prediction at the press and spans both events.
With the default prediction, `3007 2 8 5` instead covers the edges in
separate windows while changing the horizontal input. Windows starting
at 3000, 3060 or 3120 never cross those two transitions. Compare runs
on matching routes. A difference in RAM does not identify an attack.

### Finding the expensive replay step

Append `--step-profile` after all positional arguments to `correction_cost`.
Use the same reader and independent straight log. Each measured cost row
now has a second row identifying the start, player and repeat, seven wall
times in nanoseconds and seven thread cycle counts. The reader checks the
identity, order and sum of the seven times. The eighth forward step stays
outside the profile. Each `step_profile` entry names the worst trial and
reports nearest-rank p50, p95, p99 and maximum for that position.

Pass `--match-sweep --hot-frames` to `correction_cost.py` when reading a
saved seven-step profile to rank recurring costs by nearest-rank p50 wall
time. The optional `hot_frames` list pools responsive trials across both
ports within each start and step. It includes the sample count and the ports
that actually responded. Frame 3011 reached from start 3007 stays separate
from frame 3011 reached with held prediction from 3010. A missing cycle
counter on any contributing trial makes that row's cycle p50 null.

`misses_avoided_if_free` counts corrections that would cross below 12 ms
if that one step took zero time. It retains each trial's own restore and
six other steps. Exactly 12 ms still misses. This is an optimistic bound
for prioritizing work common to several steps. Never skip simulation or
add these counts across rows, since several can cover the same trial.

Windows supplies thread cycles when available. A zero counter is omitted
from the cycle distribution and an empty distribution reports null.
Thread cycles are diagnostic evidence only. They do not replace wall time.
Extra clock reads also affect the other phases, including the save and
hash intervals. Compare instrumented runs separately and repeat without
the option to measure an optimization. Neither mode can certify a match
on a partial title.

### Local CPU comparison

Use separate optimized builds on one x86-64 PC. The normal build script
resets all three local options. `--local-hot-units` tunes the five profiled
units. `--local-step-math` also enables the two exact rounding helpers
on those units and a two-lane unquantized RAM transfer in the engine.
With CMake, set both `S4_LOCAL_HOT_UNITS` and `S4_LOCAL_STEP_MATH` to ON
for the latter experiment. Check for the `-localcpu-stepmath` suffix.
To compare load and store predicates against that build, use
`--local-single-transfer`. This implies the previous options. The equivalent
CMake configuration enables all three, including `S4_LOCAL_SINGLE_TRANSFER`.
Check for `-localcpu-stepmath-transfer`. The predicates move finite single
loads, including subnormals, onto the same cast as before. Exponent 255
still takes the bit path. Stores keep the original extraction for zero
and magnitude at least 2^-126, with both tiny-value flush modes unchanged.
Only the five local units use these replacements.

Keep all experimental configurations local. Preserve the original
reference, floating-point flags, return checks and page-digest mode.
Do not compare different revisions without explicitly checking the same
input and all reference rows.

For a load-only experiment, define `S4_LOCAL_INLINE_PSQ` alongside
`S4_LOCAL_STEP_MATH` on a selected generated unit only. Run
`python tests/oracle/test_inline_psq.py -v` with clang++ on PATH.
The SSE2 path converts two finite singles from ordinary RAM together.
Special values and mapped accesses still use the original helper.

Four profiled runs on the partial installation matched 1,920 points.
Median restore plus seven was 63.89 ms (candidate), 68.71 ms (control),
57.05 ms (control) and 65.47 ms (candidate). The candidate used fewer
cycles in 60 of 120 matched pairs. Median paired cycle change went from
−9.03% to +6.09% when run order reversed. Leave this option disabled.
Of 240 corrections, one missed budget on restore, 67 on the first
step and 172 on the second. None reached step three within budget.
These measurements do not establish full-match performance.

A separate partial run counted host thread cycles between scheduler
switches. Across six starts, both seats and seven steps, 96 state
comparisons passed. Timed slices covered 98.57% of step cycles. The
largest group by ending location accounted for 10.42% and the top five
for 27.98%. A location identifies the end of a slice and can represent
many operations. Even eliminating the entire largest group would leave
almost 90% of the measured cycles. Prioritize work common to many groups
and verify any improvement again with instrumentation off.

Run the three fast-path tests from the root, then repeat the diagnostic
without the step profiler in both orders on the same route.

```powershell
clang++ -std=c++20 -O3 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc tests/oracle/single_rounding.cpp -o private/rounding.exe
private/rounding.exe
clang++ -std=c++20 -DS4_LOCAL_STEP_MATH -O3 -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc tests/oracle/paired_memory.cpp runtime/ppc/ppc_runtime.cpp -o private/pairs.exe
private/pairs.exe
clang++ -std=c++20 -DS4_LOCAL_STEP_MATH -O3 -march=native -ffp-contract=off -fno-strict-aliasing -Iruntime/ppc tests/oracle/single_transfer.cpp -o private/transfer.exe
private/transfer.exe
```

* FULL is the default. It scans all used or dirty pages.
* VERIFY compares both paths and exits 86 on disagreement. A deliberately
  unmarked write to a previously cached page must trigger that failure.
* CACHED reuses digests for clean pages. Check VERIFY on the same workload
  before timing CACHED. A write that bypasses dirty tracking can invalidate
  a cached digest, and neither path can identify writes to a never-marked
  page. Keep this experimental until full sessions and rematches agree.

* WATCH adds Windows write tracking to the cache. It can notice stores
  to previously used pages that bypassed the software dirty map. It does
  not repair the undo map or bring never-marked pages into the digest.
  WATCH_VERIFY compares the result with FULL on every call. Verification
  fails if tracking is unavailable, and the timer rejects fallback runs.
  The first hash of a newly marked page can now populate the WATCH cache
  before capture. The rollback dirty bit stays set until capture. Run
  `python tests/sched/hash_checks.py` on Windows to exercise a repeated
  hash, an intervening write and undo against the independent scan.
  Always exercise WATCH_VERIFY on the same route before timing WATCH.

After a successful restore, WATCH and WATCH_VERIFY keep the Windows write
set for at most seven calls to the memory hash. Each call still reads the
set and recomputes every reported used page. A query that also resets the
set ends the interval. A nested restore cannot extend it. Forgetting the
checkpoint forces the next query to drain a pending set even if a new
checkpoint is restored before that query. Forward simulation outside the
interval still resets on every query.

Measure these two paths separately. The checked sweep in `correction_cost`
hashes between replay steps. Resetting on every step makes repeated writes
to the same pages more expensive there. The timer in `rollback_trial` runs
all seven steps before any endpoint hash. Only that uninterrupted timer
can establish the 12 ms result across 10,000 corrections.

Set `S4_ROLLBACK_PROGRESS=1` for local diagnostics. The trial writes one
line to stderr (`rollback.log` under verify.py) per 250 confirmed windows
and for a final shorter group. Each line identifies the slowest starting
tick and the number of misses within that group. Logging happens after
confirmation, outside the timer. Only the final report and a successful
exit establish a complete trial. Keep progress logs private.

Inspect one snapshot without keeping a watcher running. Match the first
frame and count to your own invocation.

```powershell
python -B tests/rollback/replay_progress.py private/run/rollback.log --first 3132 --count 10000
```

The reader ignores an unfinished line during a run. It checks group
boundaries, the slowest tick, the reported maximum and the miss count.
A failed endpoint leaves the previous group intact. If the raw trial
stdout was retained separately, add `--summary PATH` after exit to check
all groups against its two summary lines. This mode rejects incomplete
records. The JSON result from verify.py is a different file. Neither
mode checks the underlying title, control inputs or executable identity.

`tools/build_game.py --page-digests full|verify|cached|watch|watch_verify` selects the same
mode and resets profiling on normal builds. For an exploratory build only,
`-DS4_PROFILE_SLICES=ON` records elapsed time between fiber switches for
the seven corrected steps. Buckets identify the thread, its entry and the
last return register at yield. A bucket may cover many different calls.
Keep these details private. Use an uninstrumented build for comparisons.

### Matched partial-title diagnostic at 68c55b3

Optimized Windows build with return checks, identical two-pad route, no
fiber instrumentation. Each arm ran three checkpoints starting at 3000,
stride 60, one warmup and two measured corrections per port. All 24
independent reference rows and 96 corrected points matched per arm.

| Mode | Seven hashes, median ms | Seven steps, median ms | With restore, captures and hashes, median ms | Maximum ms | At or over 12 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| WATCH_VERIFY | 892.93 | 123.09 | 1037.87 | 1436.71 | 12/12 |
| FULL | 736.59 | 108.03 | 851.98 | 1009.01 | 12/12 |
| WATCH | 34.34 | 114.36 | 163.12 | 218.21 | 12/12 |

These are sequential samples on a shared machine. The combined median
improved 5.22 times. The simulation alone still missed budget even at
its fastest. Repeat on a complete interactive match before drawing
conclusions about online play. FULL remains the default.

Build the profile_replay, rollback_trial and headless targets together with
the same runtime, generated image and options. Run verify.py first. Keep its
two complete reference traces, result.json and input script together locally.

For a synthetic check, use the completed trial directory from the combined
suite. Pick an unused report filename.

```text
python tests/rollback/profile_replay.py --trial build/check-01/trial --frames 1000 --report build/check-01/profile-1000.json
```

Omit --frames to profile the entire verified interval. The shorter run starts
at the original first confirmation after the same warmup. It includes six
additional frames for the last replay. If the original fixture run supplied
its own script, pass it with --script.

For an external run, point to its completed private proof and supply the
same local inputs, including --archive when the original run used one.

```text
python tests/rollback/profile_replay.py --trial private/check-01 --bin-dir BIN_DIR --image IMAGE --archive ARCHIVE --script SCRIPT --report private/profile-01.json
```

The reference revision identifies the original traces. Build the profiler in
that same checkout. An image from a different runtime may fail even when its
script and guest source look identical. In particular, the owner callback
registration fixes changed the boot hash between the two Windows worktrees.
A boot mismatch means the comparison stopped before the first measurement.
Rebuild the matching combination. Keep the original evidence intact.

## Profiling a partial title

Only use this route after verify.py completed with both --preview-probe and
--probe-base-files. Reuse the same image, update parent and loose files.
Supply the generated probe-input.txt in the trial directory.

~~~text
python tests/rollback/profile_replay.py --trial private/probe-01 --bin-dir BIN_DIR --image IMAGE --archive UPDATE_PARENT --script private/probe-01/probe-input.txt --probe-base-files LOOSE_DIR --report private/profile-probe-01.json
~~~

Both complete traces must carry the incomplete title marker and agree over
the entire verified interval, even for a short --frames prefix. The input and
six lookahead ticks must fit within frames 3000 through 3160 inclusive.
The worker requires the marker on stdin and repeats it on stdout. Unmarked
profiles use the original protocol. The report keeps the partial-title-diagnostic
scope and task7_accepted stays false. These measurements cannot approve a
match, a full title or the performance target.

## Reading the report

The wrapper checks both full traces against each other and the trial metadata.
The worker checks input identity and initial memory, probes both players, then
compares frame, swap count, memory, threads, draw commands and sound on every
replay endpoint and confirmation. It returns timings only after finishing all
requested windows. The report excludes hash values, input data and file paths.

- load_plus_seven sums restore and step_1 through step_7 for each window before
  computing percentiles. steps_7 excludes the restore. Times are milliseconds.
  The threshold counts every window at or above 12 ms. A zero restore or
  step duration invalidates the profile. Repeat with a working clock.
- `budget.first_crossing` counts where the elapsed time first reached 12 ms
  in each window. `within` counts the windows that stayed below it.
  `budget.projected_misses_at_10x_steps` keeps each measured restore and
  divides the seven steps from that same window by ten. It is an estimate.
- capture, predict_7, predict_hash, replay_hash and the three confirm fields
  are separate costs outside that interval. The initial controller probe and
  warmup also stay outside the replay measurements.
- largest_part_at_or_over_12ms counts the longest single component in each
  missed window. slowest shows up to five starting frames for local follow-up.
  Each entry includes its eight measured intervals in `split_ns` and
  the minimum `required_savings_ns` to meet the strict budget. Exactly
  12,000,000 ns requires saving at least one nanosecond.
- On Windows, thread_cycles samples QueryThreadCycleTime around the whole
  replay. Compare the under-budget and over-budget groups. High wall time
  with similar cycle counts can justify investigating scheduling, but the
  counts alone cannot diagnose contention. Missing measurements are null.

The additional clock samples change the timing workload. Keep this diagnostic
separate from the original uninstrumented trial and its acceptance decision.

## Short controller diagnostic

Build the input_window target in the same directory as headless. Run
`input_window IMAGE SCRIPT GAME` with a local image, the GamePad-Pro route
and a complete archive. For a diagnostic-only partial boot use
`input_window IMAGE SCRIPT UPDATE_PARENT PARTIAL_ARCHIVES`. The final argument
selects the four loose archives. Omit both game arguments for the synthetic
driver fixture with its own two-controller script.

At frames 3000, 3060 and 3120 the tool records a straight seven-step endpoint.
It goes back, changes one player's left stick for seven steps, restores again
and times a corrected replay of the original inputs. It repeats for the other
port. Any correction mismatch in frame, swaps, RAM, threads, drawing or audio
fails the run. A zero draw_changed is a diagnostic finding, even on exit 0.
An input-dependent command stream is insufficient to prove visible control
of a fighter. These six samples cannot replace two independent runs or the
10,000-window check. Do not use a boot build for performance acceptance.

For a warm measurement, append options after the positional arguments.

```text
input_window IMAGE SCRIPT GAME --start 3000 --windows 2 --stride 60 --warmup 2 --repeat 5
```

At each starting frame, the first two correction pairs still check both
endpoints but print only on mismatch (sample 0). Five measured pairs follow,
numbered from 1 per frame and player. This example emits 20 measured lines.
Defaults are start 3000, three windows, stride 60, zero warmups and one pair.
Each window finishes seven ticks beyond its start, so stride must be at least
seven. Warmup plus measured pairs across all windows cannot exceed 100,000.

`restore_ms` measures the corrected restore and `steps_7_ms` measures the
seven corrected steps. Their combined wall time appears in `replay_ms`.
Use `at_or_over_12` for the threshold because printed times are rounded.
Hash comparisons, the wrong-input run and the straight reference stay
outside the timed interval. Repeated pairs reuse one capture and reference
at that frame and do not count as additional independent confirmations.

### Default paired memory path on Windows x64

The runtime handles unquantized two-word RAM transfers directly. Other
accesses use the lane loop. Run `tests/oracle/test_inline_psq.py -v` with
Clang on PATH to compare against the loop and independent scalar reads
and writes before timing. The suite checks 524,288 unquantized paired
stores across sign, exponent, fraction and page offset combinations
for each starting page mark, clear or previously seen.
Compare the bytes and dirty marks, including both pages of a crossing
store. The fast path uses one mark per endpoint of the eight-byte range.
These checks cover the memory operation. The seven-step deadline still
requires a full correction run.

For a local comparison, link the same `tests/oracle/paired_memory.cpp`
object separately against the runtime from 9285d82 (A) and the new
runtime (B). Use Clang C++20 with `-O3 -march=x86-64-v3 -ffp-contract=off
-fno-strict-aliasing` and no local math switches. Run each binary with
`--bench` in A B B A order. These are the individual run medians in
nanoseconds per operation on a busy machine.

| Loads / stores | A | B | B | A |
| --- | ---: | ---: | ---: | ---: |
| 10 / 1 | 9.042 | 5.386 | 4.649 | 8.704 |
| 3 / 2 | 9.585 | 8.629 | 5.321 | 11.783 |
| 8 / 8 | 12.973 | 6.387 | 6.168 | 12.490 |

This exercises synthetic RAM only. Rebuild the full host, compare matching
state and draw digests, then time seven-step corrections in a real match
before making any claim about rollback cost.

### Four-argument paired transfers on Windows x64

Use a separate optimized build with `-DS4_LOCAL_PSQ_ZERO=ON` and all
other local CPU experiments off. The revision ends in `-psq00` and the
build records `local-psq-zero`. Keep the compiler, floating-point flags,
return checks, page digest mode and generated inputs identical in both
builds. Run `python -B tests/oracle/test_inline_psq.py -v` with Clang on
PATH first. A skipped test provides no evidence.

The experiment changes eight profiled translation units. When both
instruction operands W and I are zero, four arguments fit in registers
on the Windows x64 ABI. The guest can still change GQR0. The helper
reads the current type on each call and uses the ordinary path for
quantized transfers and accesses outside the contiguous RAM span.
Both 32-bit stores retain their ordering and existing page tracking.

Check the full route against an independent reference before comparing
timings in A/B/B/A order. On the original local full-scan diagnostic,
1,920 reference points agreed. The candidate reduced median restore plus
seven steps by 11.18% across 120 pairs but its maximum increased 1.275%.
All 240 corrections missed the budget. Keep this option off by default.

### One-object comparison on the full title

On Windows x64 we kept 1,525 generated objects, the historical
`ec1c6c0` diagnostic host and the input script fixed. Of 1,563 link
arguments only the paired transfer object differed, from `6944ccd` (A)
or `35a43be` (B). Both used Clang Release at O3 with x86-64-v3 and
return checks. No heap index or four-argument specialization was enabled.

Run the match sweep with step profiling and arguments 3132 3 78 5.
This covers starts 3132, 3139, 3142, 3147, 3210 and 3288 with five
repeats per port. Each process must match all 480 corrected points
against both straight and restored references. Check the changed-input
flag, every per-step sum and the sequence of checkpoint work against
the control. Pair by start frame, port and trial within each run order.

| Order | Samples | Median ms | p95 ms | Worst ms | At least 12 ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| A1 | 60 | 48.6107 | 58.0066 | 59.2243 | 60 |
| B1 | 60 | 50.3820 | 59.5686 | 71.6982 | 60 |
| B2 | 60 | 50.2411 | 58.4766 | 99.9224 | 60 |
| A2 | 60 | 52.0161 | 69.8595 | 106.9807 | 60 |

All four processes matched 1,920 corrected points against both references.
None of the 240 timed corrections met the deadline. Across the two control
runs the median was 50.2532 ms and p95 was 66.1004 ms. The candidate median
was 50.3820 ms and p95 was 59.5686 ms. B was faster on 64 of 120 pairs.
The paired median ratio B/A was 1.0145 in the forward order and 0.9728 in
reverse, or 0.9963 overall. The lower observed p95 warrants another test.
The median difference reversed with order, so no speedup is established.

Across both B runs the median restore was 1.720 ms. The median of the
per-window average step durations was 6.957 ms. Simulation took a median
96.51% of the measured sum. For the window starting at 3139, step 3143
took longer than 3144 in all 40 trials and more cycles in 39. For the
window starting at 3147, step 3152 took longer than 3149 in 37 of 40
trials, with 37 also showing higher cycle counts. Profile the simulation
work specific to these steps before further restore tuning.

The timed total adds restore and seven step durations. Validation work
between steps is excluded from the sum, but can affect subsequent steps.
This is a diagnostic. Neither the release configuration nor a continuous
online correction was timed here. The deadline still requires every
correction below 12 ms on the separate uninstrumented trial.

The opt-in four-argument store now shares the RAM-only conversion with
the default path. Keep the dispatch guard for quantized inputs and
addresses spanning the RAM boundary. Run the scalar, lane and page
comparisons before a separate timing experiment with this option.
The measurements above predate that change. With the same compiler
and flags, the rebuilt default object was byte-identical to B after
excluding the four-byte COFF timestamp. Both dispatch paths passed
1,048,576 synthetic stores each, covering clear and previously marked
pages. No match speedup is attributed to the optional path.

### Shared finite check on paired loads

Configure a separate native Windows x64 Release directory with
`-DS4_LOCAL_PAIRED_LOAD=ON` to test the shared finite check. Keep this
switch off for the control. Build both with the same title inputs, Clang
and return checks. The experimental build appends `-paired-load` to its
revision and labels the option in its build description. The normal
launcher build script clears this option on reconfiguration.

The experiment reads both unquantized RAM words before committing a
destination. Dropping each sign bit puts all finite magnitudes below
0xff000000, including subnormals and either zero. A single unsigned
maximum tests both values. If either input is special, use the original
conversions for both lanes so the payload and signaling bit survive.
Mapped, single-word, out-of-range and quantized accesses retain the
original lane handling.

Run `python tests/oracle/test_inline_psq.py -v`. The load oracle exercises
every pair of binary32 exponent fields with four rounding modes, varying
signs and fractions, destination registers and page offsets. It compares
the exact bits against two independent scalar conversions. It also checks
for an invalid-operation exception. The mapped access test checks the
order and number of reads.

In an isolated helper benchmark on Windows x64, compile the same
`tests/oracle/paired_memory.cpp` object and link it once per runtime
variant. Run with `--bench` in control, candidate, candidate, control
order. These are the medians of eleven samples in ns per synthetic
load or store on the test host.

| Loads / stores | Control 1 | Candidate 1 | Candidate 2 | Control 2 |
| --- | ---: | ---: | ---: | ---: |
| 10 / 1 | 2.694 | 2.247 | 2.243 | 2.685 |
| 3 / 2 | 2.877 | 2.549 | 2.551 | 2.827 |
| 8 / 8 | 2.804 | 2.545 | 2.543 | 2.768 |

The helper uses ordinary finite words.

The follow-up full-title diagnostic replaced only the paired memory
object in the same 1,563 link inputs as the earlier comparison. The
Windows x64 Clang Release objects at c5eca1d used identical flags
apart from the local paired load switch. The default object matched the paired store
version from the earlier experiment except for its timestamp.
Use the same six starts, ports, five trials and step profiler described
above. Both reference comparisons matched at all 1,920 corrected points.

| Variant | Trials | Median ms | p95 ms | p99 ms | Worst ms | At least 12 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Default | 120 | 48.4673 | 55.8124 | 58.1404 | 59.7446 | 120 |
| Shared check | 120 | 46.3476 | 54.6543 | 56.6125 | 60.3683 | 120 |

The shared check was faster in 74 of 120 matched pairs. The median
ratio of candidate to control was 0.9624 with the control first
and 0.9842 with the candidate first. The overall paired ratio was
0.9741. The candidate used fewer cycles in 79 pairs. Its worst case
was 0.6237 ms slower. These are instrumented timings under variable host load.
Keep this option off for release pending stable machine testing.

## Compare several input routes from one boot

Build the `compare_routes` target alongside `headless`. Give it the local
image, complete install, first divergent tick, exclusive end and two to
sixteen ordinary two-player input scripts. Both controllers must be
connected from tick zero. Example with a 161-tick window

    compare_routes IMAGE GAME 3000 3161 CONTROL ATTACK_P1 ATTACK_P2 BOTH

The runner first resolves held controls and repeated changes on each tick.
It rejects different prefixes and identical input histories before starting
the title. It plays the common prefix once, captures at the start of the
window, then checks each route twice, reversing their order on the second
pass. Every restore must reproduce the checkpoint. Every repeated frame must
match memory, threads, draws, sound and swap count.

`comparisons` uses zero-based script indices. Each field reports the first
different tick and number of differences between two distinct scripts.
A first tick of -1 means the field never differed. The top-level
`differences` instead counts mismatches on a repeat of the same script.
Any such mismatch stops the run without a success report.

For 16 routes after 3,000 shared ticks this reduces the scheduled work
from 101,152 steps for two separate boots per route to 8,152. Wall time
depends on the cost of each tick. Use this to select interesting inputs.
Verify selected scripts in separate uninterrupted runs and compare both
peers with those references. A draw difference alone cannot prove damage,
and these shared checkpoints cannot qualify for the rollback timing gate.

For a loss and reordering run, use `--stress` on all three `title_pair.py`
captures and on `tests/session/compare_combat.py`. Omit fixed delay.
Each peer must report both fault types. The fault counts cover the whole
recording, even when the timing rows cover a shorter combat interval.
