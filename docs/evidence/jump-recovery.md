# Recovery after landing

## What changed

At the first upward step, a single jump tap and a series of jump taps
produced the same position. Repeated taps also committed an aerial jump
on that very step. Their final velocities already differed. Frame-end
status alone missed the ground jump. Keep every status commit in order
when comparing the integrated build.

These observations come from the historical US v304 Vanilla diagnostic
used for [neutral contact](neutral-contact.md). They do not establish
Legacy gameplay, controller latency or rollback performance.

## Reproduction

Start from the same two-seat checkpoint at tick 3253. Retain the
recorded inputs, neutral input and a tap of X at tick zero as controls.
Each set ran ten 88-tick branches in ascending order and repeated them
twice in reverse order. Each run checked 129 recorded control frames.
The plain hop returned to its initial height at 52 for Luigi and 35 for
Meta Knight. For heavy landing, tap A one tick before return. For neutral
aerial landing, tap A two ticks before return for Luigi and five before
return for Meta Knight. Use neutral sticks throughout the test branches.

For each landing, tap X every other tick from one or two ticks after
contact until just before tick 24 after contact. Then compare separate
single-tap runs. Times below count simulation ticks after contact. They
describe visible motion and do not give the time of input acceptance.

| Landing | Single tap after contact | Luigi squat / rise | Meta Knight squat / rise |
|---|---|---|---|
| Light | 1 | 2 / 7 | 2 / 6 |
| Heavy | 1 | 4 / 9 | 4 / 8 |
| Neutral aerial | 1 | No jump | No jump |
| Neutral aerial | Luigi 4, 5 or 14. Meta Knight 6, 7 or 16 | 14 / 19 | 16 / 20 |

Both repeated-tap schedules agreed with the successful single taps on
squat and rise for each landing. All ten successful single taps produced
a short hop. All twelve repeated-tap follow-ups committed ground jump
then aerial jump in the same tick. Across all six comparisons per seat:

| Fighter | Single-tap vertical speed | Repeated-tap vertical speed |
|---|---:|---:|
| Luigi | 1.693882 | 2.526649 |
| Meta Knight | 1.694714 | 2.200000 |

Horizontal speed stayed at zero. On the next tick the repeated-tap
branches rose farther. For both input patterns, adding that next tick's
vertical speed to the previous height matched the observed height at
binary32 precision. This covers the first aerial jump at neutral stick.
Directional impulses, the jump limit, reset after landing, the remaining
roster and the live Legacy build still need separate tests.

## Consecutive single taps after neutral air

A third run used the same historical Vanilla observer and the original
paired-store object. It matched 129 control frames. Ten branches of 88
ticks ran in ascending order and then twice in reverse. Start at the
same tick 3253 checkpoint. For each player separately, count the landing
as zero and tap X once at +1 through +6 in separate branches. An additional
branch taps on the expected squat tick.

| Fighter | No jump | Short hop | Late control | Squat | Rise |
| --- | --- | --- | --- | ---: | ---: |
| Luigi | +1 to +3 | +4 to +6 | +14 | +14 | +19 |
| Meta Knight | +1 to +5 | +6 | +16 | +16 | +20 |

On both seats, a tap ten ticks before squat produced the short hop.
Eleven ticks before squat produced no jump. This brackets the observed
response on this route only. It does not identify when the engine
accepted the tap or establish the configurable Legacy input windows.

Each branch matched the no-tap control before its scheduled input.
We checked all actions, speeds and positions against the earlier idle
and hop controls and compared the motion identities at squat and rise.
The [adjacent-tap check](../../tests/game/jump_recovery.py) also requires
complete ordered samples across both sides of the observed boundary.
All 94 commits matched their senders, including 14 attack-to-landing
transitions. The binding rejected 752 altered records. Timing of the
optimized runtime was outside this experiment.

### Optimized paired-store comparison

We repeated this Vanilla checkpoint with the paired-store runtime object
built from `35a43be8efb1c940cf4599eb5a2ec34a6e6d25f1`. The control
used `6944ccdcd0eba33696ec812d7194119c8d041f39` for that unit. We held
the observer, other linked units, input and title image fixed. Both runs
matched 129 control frames and ten 88-tick branches with the same reverse
repeats. The candidate exited zero with empty stderr. Its complete
1,790,219-byte observation log matched the control byte for byte, SHA-256
`328e56651baec5e864f40034ddf4878fbd851a611f6d37f9dfde5264b487b868`.

This comparison checks the optimized store on one route. It provides no
latency samples, Legacy gameplay verdict or new accepted trials.

### Independent Legacy buffer windows

The [fighter adapter test](../../tests/game/runtime_adapter.cpp) supplies
the two observed squat offsets, +14 and +16, as scripted eligibility
ticks. It swaps the offsets between seats, varies each player's window
independently from 0 through 10, and places one tap per seat from 0
through 11 ticks before eligibility. With the action still available on
the next step, a consumed edge must never fire twice.

For each of 34,848 combinations, run uninterrupted inputs, predict no taps
and correct from tick 3 through 17. Check the button, age, controller
and original stick direction on both seats. Of 69,696 corrected taps,
34,848 were accepted, including all 5,808 immediate taps. Every expired
tap was rejected. This isolates the adapter. The live Legacy match must
still establish when the actions are available and whether each input
produces the expected jump.

## Flat-floor returns

We checked the first two recordings for a stationary return to the
original floor. For each actor, retain the tick before contact, the
contact tick and its successor. Require an approach from above at the
reference vertical speed, the expected landing action and exactly one
landing transition. The horizontal coordinate stays fixed. On contact
and the next tick the height must equal the initial height and both
velocity components must be zero.

| Recording | Light | Heavy | Neutral aerial | Total |
| --- | ---: | ---: | ---: | ---: |
| Repeated taps | 6 | 8 | 6 | 20 |
| Single taps | 9 | 2 | 10 | 21 |

All 41 contacts passed, including 32 initial landings and nine later
returns. Some branches share the same approach. These are observations
within two recordings, not 41 independent matches. The incoming vertical
speeds included −1.25, −1.605286 and −1.66. The [contact checker](../../tests/game/floor_contact.py)
rejected 697 altered samples. Slopes, platform edges, the independent
grounded flag and Legacy contact behavior remain unverified.

## Checks

Run `python -B -m unittest discover -s tests/game -p test_jump_recovery.py`
and `python -B -m unittest discover -s tests/game -p test_floor_contact.py`
for the synthetic regressions. The [trace checker](../../tests/game/jump_recovery.py)
consumes a single actor's continuous post-step observations, starting
at contact. Check the actor and frame against the original owner's table
on each simulation pass before using the checker. Compare the action and
motion name independently. Preserve the full period through return to
idle for controls.

The repeated and single-tap runs had 114 and 100 ordered writes respectively.
All matched the corresponding requests and readbacks. The contact binding
rejected 912 and 800 altered inputs. A separate review rejected 36 changed
contact, startup or ascent records and 48 missing, swapped or incorrect
takeoff sequences. The earlier incomplete 64-tick recorder attempt is excluded.
