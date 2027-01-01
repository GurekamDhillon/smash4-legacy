# Aerial landing and first usable input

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
evidence. The automatic run was held before launch. Direction changes,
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
