# Aerial landing and first usable input

## Two-player standalone input comparison on 1 January 2027

Two isolated headless runs used the same Windows mixed diagnostic based on
`fc2469a` with a local directional jump filter. Both used the full US v304
installation, Luigi and Meta Knight, and script `56707267E5AAB404`.
No external calibration or neutral overlay was loaded.

Each mode exercised five aerials at windows 0 and 10 on both seats.
A press at recovery, early tap, delayed press, hold and unselected Y
produced 50 cases per mode. Each mode matched 420 corrected steps across
60 segments, 50 with changed prediction. The reader checked 3,820 rows
per mode. All 1,725 archived control rows matched in each mode. The 370
differences per mode were confined to early or held X. All 185 unselected
Y rows per mode were unaffected.

| Landing mode | SHA-256 of the private receipt |
| --- | --- |
| Automatic | `2bea5809f7ab1821bdce2413cf5ab5d29162239f8c354aab9fc41fb0e590addd` |
| Stock | `721a1dbb8a71c19ed033cf524f33eb47110624dafccd1d1f732f1e02e283cb8e` |

This verifies the pilot under scripted input. The current combined host,
autocancel boundaries, physical input and correction time need separate runs.

## Directional input boundaries • 1 January 2027 UTC

A wider run used the same mixed Windows x64 build and the same
two-seat GamePad and Pro recording as the first directional test.
With automatic landing recovery and X on both seats, compare a press
exactly at the configured limit with the same press when the window is
one tick shorter. Only presses strictly after ground contact qualify.
The longest possible early press is ten ticks.

| Player | Aerial | Early ticks tested | Cases | Changed predictions | Suppressed inputs |
| --- | --- | --- | ---: | ---: | ---: |
| P1 | Forward | 1–10 | 22 | 11 | 11 |
| P1 | Back | 1–7 | 17 | 9 | 8 |
| P1 | Up | 1–5 | 13 | 7 | 6 |
| P1 | Down | 1–9 | 21 | 11 | 10 |
| P2 | Forward | 1–7 | 17 | 9 | 8 |
| P2 | Back | 1–8 | 19 | 10 | 9 |
| P2 | Up | 1–8 | 19 | 10 | 9 |
| P2 | Down | 1–10 | 22 | 11 | 11 |

All 64 boundary pairs behaved as expected. Eight immediate taps led to
jump startup at the first opportunity. Eight rejected holds stayed
suppressed. Six more taps used the maximum window on shorter recoveries.
The opposite fighter's observed state remained equal to the control.

The 78 changed predictions matched across all 546 corrected steps.
The reader checked 504 more steps for 72 suppressed controls and 497
follow-through rows. A separate reader rejected 20 altered samples.
These 150 cases include the earlier 24-case subset. Count that subset
only once. The result SHA-256 was
`bf07450a4159e19f310f2c4f61047387642af891e43b6216308977e218ea9c79`.

The initial approach used ten ticks on both seats. These results cover
per-seat input windows with automatic recovery on the locally calibrated
build. They leave the launcher startup at 0,0, controller hardware,
custom mappings, ownership changes and independent peers open.

### Stock recovery with the same input filter

Restore the longer stock landing recovery while keeping the same two
fighters, X/X inputs and per-seat window test. All eight seat and
direction combinations now have room for inputs one through ten ticks
early. Each combination passed 20 paired boundary cases, one immediate
tap and one held input. The stock recovery run therefore checked 176
cases and the automatic recovery run checked 150.

| Recovery | Pairs at the boundary | Changed predictions | Matched correction steps | Suppressed controls | Follow-through rows |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stock | 80 | 88 | 616 / 616 | 88 | 716 |
| Automatic | 64 | 78 | 546 / 546 | 72 | 497 |

The second reader checked all 1,948 stock rows, including 616 replay
steps for the suppressed controls. It rejected all 23 altered records.
The stock result SHA-256 was
`c142c00f8a3df2b071472419dca8ee8d7c72acb235ad5d0cf7bad362496b30f9`.

### X and Y on different seats

The smaller comparison used X for player one and Y for player two
after the initial X/X approach. Each seat accepted eight taps and
suppressed four early holds. All 112 corrected steps matched across
16 changed predictions. The reader also verified 56 suppressed control
steps and 104 follow-through rows. The result SHA-256 was
`25273b14ed18d96280b272561cf8e0bfbe7c32f46d3eb5f62a12eabd334455c9`.

Compared with the corresponding X/X run, 1,096 paired fighter samples
matched. Memory hashes differed on accepted P2 button presses and the
following ticks. Thread, drawing and audio hashes agreed. Within each
configuration the corrected branch matched its own uninterrupted run.
The independent readers rejected 23 altered X/Y records and 20 altered
X/X sweep records.

## Directional landing inputs • 1 January 2027 UTC

A full US v304 match on Windows x64 used the level-ground recording
from the paired runs below. It selected automatic recovery and X on
both seats. The private diagnostic linked the driver and renderer from
`11902f1` against the existing locally compiled host and game units.
It enabled the [local timing table](../../launcher/README.md) from
both checked recordings. This was a mixed diagnostic build.

For each of forward, back, up and down air, start with the same
uninterrupted 96-tick control. Restore each seat's pre-contact state.
Keep the other seat's window at ten. On the tested seat, compare
three branches against that control.

* With the window at zero, tap X at the first actionable tick.
* With the window at zero, hold X starting as early as possible after
  contact, up to ten ticks before the action.
* With the window at ten, tap X at that same early tick.

On each branch change the future setting and restore the checkpoint.
Omit the input for seven predicted ticks, restore again, then replay
the input. Compare both actors, picture count and all four game digests
to the uninterrupted branch at each tick. Check the host's held-input
state and window settings separately.

| Observed result | Count |
|---|---:|
| Seat and direction combinations | 8 |
| Branches checked | 24 |
| Predictions that diverged when the press was omitted | 16 |
| Matching corrected steps in those branches | 112 / 112 |
| Rejected holds that left the game identical to no input | 8 / 8 |

The process exited successfully with empty stderr. A second reader
rechecked the control actors against the two original recordings and
verified the corrected steps and the follow-through to takeoff. The
executable SHA-256 was `d7eb22ef5990fdedbdc2be8f32aeafb9944b22d03ff638d0e15a8f5ed270cce9`.
The result SHA-256 was `b969ba7ccf48ee7287ad664ced9793d575b1a7c6b85e5718399ea4711c8f30aa`.

The offline launcher at `e7524aa` selects automatic landing and
zero-frame windows for both seats by default. The launcher tests
captured those arguments and checked the saved opt-out. The directional
run started with both windows at ten and adjusted one at a time. It
does not cover a simultaneous 0,0 start, the standard build without
the table, every intermediate boundary, physical controllers, additional
fighters, peer agreement or correction speed.

## Matched automatic landing run • 1 January 2027 UTC

The second process used the same stock runner and level-ground route
below, replacing `stock` with `auto` in a fresh profile. The original
comparator and an independent reader both confirmed ten recovery windows.
Both plain hops, the approaches and the contact positions agreed. The
first allowed X press started a jump immediately in all ten cases.

| Attack | P1 recovery in ticks, stock → auto | P2 recovery in ticks, stock → auto |
|---|---|---|
| Neutral | 14 → 7 | 16 → 8 |
| Forward | 22 → 11 | 16 → 8 |
| Back | 16 → 8 | 18 → 9 |
| Up | 12 → 6 | 18 → 9 |
| Down | 20 → 10 | 22 → 11 |

All 87 earlier presses in the automatic run left both sampled actors
unchanged. The 174 stock and 87 automatic pre-action clock pairs followed
the expected single-precision progression. The two processes corrected
20 missed inputs over seven steps each with zero differences in 140
steps. The stock and automatic trace digests in that order are
`e9fb419149a4d1b41d0303797057884d06942f41e17db378bb31796bb4f44a38`
and `050929e16a59bb44d77104f14af4a1eaf8481d33bcef0e7e06496f9ae5480c6d`.

These controls explicitly chose the landing mode. Testing the default
profile, shoulder presses, flash suppression, odd durations, autocancels
and other fighters requires separate observations. The checks used
scripted controls and did not measure the 12 ms deadline.

### Use the private calibration in an offline diagnostic build

In a separate private directory save the two raw logs as `stock.txt`
and `auto.txt` and the matching local move report as `moves.json`.
Use a separate full-title build directory with
`-DS4_LOCAL_JUMP_TIMINGS=PRIVATE_DIRECTORY`. Configuration requires the
same two fighters, five aerials, both plain controls, unchanged actors
on early presses, an unchanged other player on accepted presses, and
exact timing and replay checks. It generates a private build header
containing just the measured directional timings. Keep this directory
and the resulting build local.

On that build only, select offline Legacy and `--legacy-jump-window 0,10`
or `10,0`. Choose X or Y with `--legacy-jump-buttons x,y` if applicable.
The neutral filter stays independent. A directional press is checked
after contact only if the observed fighter, motion, rate and adjacent
clocks match. For a recovery of D ticks, the earliest post-contact
input has a lead of D minus one. A window of 10 bypasses suppression.
An unrecognized landing passes the button to the original game.
The local build carries the calibration digest in replay settings.
Clear the CMake path to restore the original neutral-only filter.

## Level ground stock result • 1 January 2027 UTC

Hero ran the two-seat stock control on Windows x64, isolated and muted,
using the US v304 installation. The runtime was built from
`d53aa1fd589edfd634341f151604c26e4ef08daa`. The match runner came from
`0b82c7367574fbe3571d4d1ce615be2d15f156d3` with the same runtime, host and
game sources. The comparator at `605c87e96a9cbc578e3b8b74c5e005d6cae731e7`
and a second independent reader checked the stock recording. Use
`landing_window_match IMAGE PADS GAME stock 56707267E5AAB404 11 23 5 4 n:25:17 f:40:23 b:40:23 hi:40:23 lw:40:23`
with the matching private input. This route avoided the earlier ladder.

| Aerial | P1 contact → first immediate jump | P2 contact → first immediate jump |
|---|---|---|
| Neutral | 52 → 66 | 35 → 51 |
| Forward | 52 → 74 | 35 → 51 |
| Back | 52 → 68 | 35 → 53 |
| Up | 52 → 64 | 35 → 53 |
| Down | 51 → 71 | 31 → 53 |

Both plain hops returned to the floor. All 174 earlier one-tick presses
failed to start an immediate jump. All ten first usable presses started
one. Seven corrected steps per accepted press matched both actors and
the recorded picture counts, memory, threads, drawing and audio hashes.
There were zero differences in 70 corrected steps. All 174 landing clock
pairs also matched single-precision progression. This is partial stock
evidence. The first automatic launch was held. The completed retry
appears above. Direction changes,
reverse aerial rush, autocancel boundaries, active-phase coverage, fall
speed variants, hit effects, physical controls and correction cost remain
unverified here.

The [two-seat runner](../../tests/rollback/landing_window_match.cpp)
checks one short hop and up to five aerial attacks in a single launch.
It restores the same neutral frame for every branch. Run it twice with
the same private game, launcher inputs and recording, once for the stock
parameters and once for Legacy automatic landing. Each run starts from
a fresh profile. Neither run enables the optional jump buffer.

## Reproduce

Build the CMake target `landing_window_match` in the existing optimized
full-title build directory. Use the local move report from
[hero_moves.py](../../tools/hero_moves.py) for that same installation.
Choose a script with two active controllers, distinct fighter ownership
and a flat floor at frame 3253. The runner expects a GamePad on the
first port and a Pro controller on the second. Check both startup counts
against the unmodified title before choosing the strike frames.

For the existing two-seat recording, use a separate directory for each
launch. Capture the program's stdout into private files STOCK and AUTO
without changing its ASCII encoding. Keep the report and both traces
local.

Use the recording below for the neutral control only. A stock launch of
all five attacks on this route stopped with two missed contacts. For
both up and down aerials P1 entered the ladder animation at tick 40 and
kept it through tick 53. P2 still landed. The other eight windows and
56 corrected steps recorded by the runner cannot qualify the failed set.
The reader now reports the first interrupted aerial, seat and tick even
when the fighter never returns to the original floor.

```text
landing_window_match IMAGE PADS GAME stock 38B97129C0872D9C 11 23 5 4 n:25:17
landing_window_match IMAGE PADS GAME auto 38B97129C0872D9C 11 23 5 4 n:25:17
python -B tests/rollback/landing_window_compare.py MOVES.json STOCK AUTO
```

Each strike argument names the aerial and its zero-based attack tick
for player one and player two. Use `n`, `f`, `b`, `hi` or `lw` once each.
Forward assumes both fighters face inward. The reader checks actual
motion IDs from the private move report, so a reversed facing, wrong
move or missing aerial landing does not count as the requested case.

## What to check

* Each branch records 96 ticks and repeats in reverse branch order.
  Check actual startup, position and vertical movement through takeoff.
  A return to the original height must coincide with the native landing
  state and a new landing clock.
* Starting at contact, test a single jump press on each successive tick
  from the same unchanged approach. Record the first press that enters
  jump startup immediately and produces takeoff. A delayed response
  from a buffered press does not qualify as immediate.
* Predict without the accepted press, verify divergence, restore and
  replay the press. Compare both actors, picture count and memory,
  thread, drawing and sound hashes over seven corrected steps.
* Compare the two logs with the same script, fighter selection and strike
  ticks. The plain hop must agree through contact. Each requested aerial
  must retain its approach and contact position. Compare observed recovery
  against the title's own landing value and the integer half-lag overlay.

An interrupted or incomplete test cannot establish a recovery window.
Use `python -B tests/rollback/test_landing_window.py` for isolated
reader checks. They use invented states. To test the compiled program
without loading any game data, run
`python -B tests/rollback/landing_window_cli.py LANDING_WINDOW_MATCH`.
Each malformed command must exit with status 2 and leave its working
directory empty. Timing against a reference game,
autocancel boundaries, hit effects, physical input, online play and the
rollback speed budget each require separate evidence.
