# Locating slow seven-frame replays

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
  The threshold counts every window at or above 12 ms.
- capture, predict_7, predict_hash, replay_hash and the three confirm fields
  are separate costs outside that interval. The initial controller probe and
  warmup also stay outside the replay measurements.
- largest_part_at_or_over_12ms counts the longest single component in each
  missed window. slowest shows up to five starting frames for local follow-up.
  Several moderate steps can add up to a miss.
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
