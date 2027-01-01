# Movement from a standing start on the full title

## Ground settings in the two-seat Luigi match

On 1 January 2027 a Windows x64 mixed diagnostic compared the same
level-stage Legacy recording with two settings. Both enabled the
prepared dash and startup. The second added run, walk and traction.
The full-title probe used the movement implementation on the
`fb86304` base. Both runs matched the table readback. Each ran
19 branches for 1,302 ticks, repeated them in reverse order and
matched 133 corrected steps. Eighteen branches changed an actor
under prediction. The idle control matched across settings.

| Measurement | Dash and startup | With all ground options |
| --- | ---: | ---: |
| Both seats, speed at tick 23 before release | 1.499847 | 1.340080 |
| Both seats, travel after release at tick 24 | 36.035865 | 34.465103 |
| Both seats, first stable stop tick | 79 | 77 |
| P1, peak on a ramp to full walk | 1.026949 | 1.042870 |
| P2, peak on a ramp to full walk | 1.023163 | 1.038671 |
| Both seats, stable stop after releasing walk | 74 | 73 |

Tick zero is the first movement input. A stop requires zero speed
and a stable position through the end of the trial. The ramp did not reach the
table cap or follow the unscaled walk acceleration formula. Some
position changes at action boundaries differed from simply adding
that tick's velocity. Check the entry and exit states independently
before attributing distance to a single parameter.

### Correction to the first braking report

The original reader looked for the generic run-brake motion alone.
The installed Luigi motion table and animation directory identify
three distinct choices. Check the braking state and both side variants.
On both seats the sustained run entered the right variant at tick 24
and stayed in it through tick 77. The second flick entered run on
tick 14 and the left braking variant on 15. It stayed there through
59 in the control and 57 with all ground settings.

Across these eight sequences, entry speed differed from simply
subtracting friction in every case. After entry, all 384 remaining
braking samples matched the previous speed minus ground friction,
rounded to binary32 and clamped at zero. A sustained run entered
braking at speed 1.30 in both configurations. The animation comparison
below accounts for the observed transition.

After accounting for direction, both seats agreed on status and
horizontal speed for 768 paired observations of the sustained run,
three reversals and the second flick. Their positions differed by
up to 0.00000763 units starting at spawn. This reanalysis uses the
same two recordings and adds no new runs or corrections.

On each seat, reversing at tick 4 produced a turn and a reverse dash
at tick 5. Reversals at 8 and 14 produced a turn without reversing
velocity during the test. A second isolated flick at 14 did not
reenter dash. These trials describe the native response under the
selected movement settings. They leave the requested Legacy reversal
window, foxtrot and pivot behavior open.

The SHA-256 receipt digests are
`b3983f22d35e7a2661008b348078274b67a551078c5bfdd6cf9c7d4e3a5695f0`
and `7545e8fd7699fe297c9121e00ff3de3ad9cd0b0bdc1e5ed3d94802b2a387946a`.
See also the [air settings comparison](legacy-parameters.md).

### Run animation and brake entry

Rechecking these recordings against the US v304 run animation reproduced
296 dash speeds and 28 transitions to run. The active horizontal slot
changed from 2 to 0 and the animation clock reset. Continuing to apply
the dash formula to the next sampled tick missed all 16 comparisons
in the earlier input sweep.

For steady run, let `v` be the entry speed, `c` the run limit and `a`
the average forward displacement per animation frame. Round each
division and multiplication to binary32. Advance the clock by
`(v / c) * (c / a)`. At fractional frame `r`, round the first term
`(1 - r) * first`, then add `r * second` with a single rounding for
that multiply and add. Subtract the previous sampled displacement.
This predicted all 104 measured speeds exactly. Holding speed constant
missed all 104. Rewriting the interpolation as a rounded difference
times the fraction plus the first value missed 31. Two other captures
supplied 56 matching steps including 28 in the opposite direction.

For the first neutral tick, subtract `friction / c` from `v / c` before
computing the new playback rate. Limit the resulting displacement to
the observed initial dash speed. This reproduced all eight entries,
including four where the limit mattered. Only two release patterns
were available per setting. Test partial holds and additional release
times to distinguish this explanation from other possible limits.

### Position through turns and attacks

A separate check reconstructed horizontal position from observed
velocity components, status changes and run clocks. Start each branch
at its recorded first position, account for each seat's direction, then
add the modeled displacement to the previous **predicted** position
with binary32 rounding. The check never resets position within a branch.
Of 12,768 adjacent steps, 3,388 changed horizontal position. The final
speed column counts one-step errors from the measured prior position.
The last column tests cumulative movement from 336 branch starts.

| Two-seat Luigi streams | Adjacent steps | Misses using the final speed | Misses after fitting |
| --- | ---: | ---: | ---: |
| Ground settings, two runs | 5,132 | 29 | 0 |
| Other branches from the air tests | 4,212 | 52 | 0 |
| Jump branches from those same tests | 3,424 | 2 | 0 |

The largest differences occur when the outgoing action moves the
fighter and the next action sets a different speed on that same tick.
The following rules fit the observed transitions.

* On leaving dash for a turn or idle, move the previous speed toward
  zero by ground friction. On turn to reverse dash, subtract the full
  stick acceleration from the incoming forward speed and stop at zero.
  The stop matters for a turn from rest.
* When run becomes brake or turn, use the run animation displacement
  before the limit on the new speed. Use the neutral decrement for
  braking and the full stick decrement for a turn.
* On the observed dash to attack transitions (status 3 to 43), add
  the full stick acceleration to the prior speed up to the run limit.
* Otherwise, ignore individual horizontal components below 0.003 in
  magnitude before summing the eight slots in descending order. This accounts
  for 31 of the 83 one-step errors. Four
  steps retained a larger component alongside a much smaller one.
  Thresholding the combined speed alone missed those steps.

The cutoff is a fit. Both 0.00231 and 0.00399 worked across these
recordings. The lower control at 0.00230 and upper control at 0.00400
each failed on the original ground settings. Test smaller increments
around both boundaries before making any change to the runtime.
The four recordings overlap in the states they exercise. This is a
reanalysis of existing Legacy data, with no new matches or corrections.
It does not resolve the separate Vanilla contact cases below.

### Partial stick readings

The following effective gains reproduced 224 measured dash and air
speed words. Divide each entry by 118. Applying the Pro row to both
seats missed 63 readings. Direct stick magnitudes missed 118.

| Scripted route | 0.50 | 0.75 | 0.80 | 0.90 | 1.00 |
| --- | ---: | ---: | ---: | ---: | ---: |
| P1 GamePad, positive X | 76 | 101 | 106 | 116 | 118 |
| P2 Pro, negative X | 63 | 95 | 101 | 114 | 118 |

The two device types, seat numbers and directions varied together.
The host passes the clamped values through for both routes. Reverse
directions and repeat with matching devices before attributing this
difference to a particular controller. These observations reuse
scripted captures and add no physical input or timing trials.

## Earlier Vanilla control

A local Windows diagnostic restored frame 3253 of the established two-player
Vanilla route. It uses the historical 2611fb9 observer host with the paired
memory and seat routing changes from 6944ccd. This was a headless
correctness run. The result does not certify the current integrated build,
Legacy overrides, controller latency or correction speed.

## Controls and limits

The host matched the 129 control frames from 3132 through 3260. It ran
ten branches for 64 ticks each, then repeated the set twice in reverse
branch order. Events, output hashes and picture counts had to agree. The
two callback orders had to resolve the same owners and horizontal velocity.
The recorded-input branch overlaps the independent reference for eight
ticks. The remaining 56 have repeat checks only. Both players remained
stationary on the neutral branch. Times below are zero-based post-step
indices measured from the restored frame. Positions use game units.

The earlier short-window dispatch model failed on the longer sample.
There were 57 transitions with matching incoming value, store and readback,
three stores without a captured incoming value, and 30 additional zero
markers. A separate endpoint check followed the old value, store,
readback and final value for each owner. It rejected 19 altered event
cases. Dispatch attribution remains open. In particular, adding down at
tick 14 led to other motions, so this run gives no fast-fall credit.

The host reader reproduced all 1,300 velocity pairs including the restored
states. Adding velocity to the preceding position predicted both coordinates
within 0.00001 for 1,247 of 1,280 steps. The other 33 are retained as
exceptions. Corrections at an edge or contact and first-frame velocity
must not be silently turned into displacement. An independent movement
check rejected ten substituted samples.

## Jump and ordinary descent

Hold X or tap it for one tick, leaving both sticks neutral. Both taps
entered the short forward jump motion after squat. The held branches
entered the full forward jump motion. The short-hop motion continued
until the recorded light landing. Both players returned to the starting
height with zero vertical velocity at that transition.

| Fighter | Takeoff tick | Tap speed | Tap peak tick | Peak height | First descending tick | Light landing |
|---|---:|---:|---:|---:|---:|---:|
| Luigi | 5 | 1.693882 | 27 | 19.984274 | 28 | 52 |
| Meta Knight | 4 | 1.694714 | 19 | 13.915417 | 20 | 35 |

Luigi lost 0.075 vertical velocity per tick through tick 44, then held
−1.25 from 45 to 51. Meta Knight lost 0.110 per tick until landing.
His descent reached −1.605286 on tick 34 without an observed plateau.
The only position exceptions on the two tap branches were the landing
ticks. A motion and zero speed do not establish the first actionable frame.
The held Luigi jump peaked at 43.997549 on tick 38. The held Meta Knight
route changed motion at tick 20, so exclude it from a full-arc comparison.

## Inward stick, hold 16 ticks and release

At magnitude 0.35 both fighters entered slow walk, then entered idle on
release at tick 16. Luigi traveled another 3.107414 units and stopped
at tick 32. Meta Knight traveled another 0.687065 units and stopped at
tick 21. Speed magnitude decreased each braking tick and the final
positions stayed fixed. The earlier walking report covers the separate
0.67 startup comparison. Higher tilts include changes of motion and
surface and cannot all be used to measure traction.

At full tilt Luigi's initial velocity was +1.28 and Meta Knight's was
−1.75. Both entered dash on tick 0 without moving on that tick. The
first position change was on tick 1, +1.3986 and −1.8848 respectively.
Luigi stayed in dash for ten ticks and Meta Knight for four on this
route. The latter then changed out of dash without entering run.
Luigi entered run at tick 10 at both 0.75 and 1.00. At full tilt his
speed reached 1.50. He left run at ticks 14 and 12 respectively, before
release, so neither result proves grounded run braking.

Repeat on level ground with more space and both directions. Compare
against an independent reference, check contact and the first free frame,
and rerun on the integrated profiles before approval.

## Follow-up on the three missing sender observations

Three additional local runs repeated the same inputs and retained the
same ordered observations after removing the new fields. These are
repeats of the same 60 transitions. The first follow-up confirmed the
return value but did not capture the request field. In the second, the
earlier sender's staging field already contained an empty sentinel on
all 60 writes. Using it as the current status would have been incorrect.

The third follow-up sampled the receiver's getter source as dispatch
began and its full return value immediately before the status store.
The source, return, store and readback agreed on all 60 writes. For
57 of those, a separately captured earlier request also agreed.
The other three were Luigi on tick 14 of the down branch and Meta
Knight on tick 20 of the held and down branches. The receiver values
were observable in those cases too. The initiating caller remains
unknown. Two actor ticks each contained more than one transition,
so grouping by player and tick alone would lose information.

Replaying those 60 ordered transitions through the checked host binding
accepted each consistent record and rejected 480 altered records. Each
fault changed one of the owner, frame, old status, source, return, store,
readback or sender fields. Five additional bad repeat controls failed.
The replay used an unknown landing route and emitted no landing effects.
The capture contains no committed aerial landing with a sampled gate.
The five-direction common landing tests, including rollback and redraw,
are still synthetic. Live ground contact, the pre-initialization flag
and the actual Legacy write remain unverified.

## Why 33 position differences remain open

Across 1,280 steps, all embedded previous XY coordinates matched the
preceding endpoints. The current velocity sum predicted 1,247 positions
exactly at binary32 precision. All 33 others exceeded the original
0.00001 tolerance. Of these, 21 coincided with a status change and 20
reported zero velocity. Those counts overlap.

| Velocity used | Exact XY | Comparable steps |
| --- | ---: | ---: |
| Current | 1,247 | 1,280 |
| Previous | 610 | 1,280 |
| Following | 583 | 1,260 |
| Excluding component zero | 996 | 1,280 |

No following velocity exists on the last step of each branch and seat.
Reordering active components recovered none of the 33. Excluding
component zero recovered two but lost 253 previously correct results.
Keep the existing velocity model.

On five landing steps, previous height plus previous vertical speed
crossed below the observed contact height. Vertical speed at contact
was zero and height stayed fixed for the next two ticks. Four other
recordings contained 68 more such crossings, including shared inputs.
Three dash entries had new speed without displacement. The next capture
should record each position write around movement, action changes and
contact, along with the grounded flag and any supporting platform's
movement. Endpoint coordinates alone cannot attribute these differences.

## Which position change did the end-of-frame speed miss?

A second passive run followed both coordinate stores in two verified
position setters, with no gameplay writes by the observer. It repeated
the ten 64-tick branches at 3253. The original event and endpoint rows
were identical after removing the extra observations. For each seat,
check that the actor, posture object and motion component table still
belong together. Reject mismatched X and Y stores, missing rows or
differing observations on the second replay.

For each tick, compare the preceding position with the old value at
the first setter, each written position with the next old value, and
the last written position with the tick endpoint. Compare raw words
for continuity. The prediction uses each component of the preceding
position plus the final velocity, rounded to binary32.

| First uncovered boundary | All actor ticks | Original prediction exceptions |
| --- | ---: | ---: |
| None detected | 594 | 14 |
| Before first observed write | 673 | 18 |
| Between observed writes | 13 | 1 |
| After final observed write | 0 | 0 |
| Total | 1280 | 33 |

The observer logged 1,320 XY pairs. On every tick the final pair matched
the endpoint. Continuity only checks boundaries. It cannot rule out
an unobserved change that is reversed before the next sample.

The 14 exceptions with continuous observations fell into four groups.

- Seven were P1 on branch 9 at offsets 15 through 21. The first position
  matched the endpoint-speed prediction. Subsequent writes changed it.
  The monitored motion sum was zero at every write.
- Three were the first tick of a transition from status 0 to 3, both
  seats on branch 8 and P1 on branch 7. Speed was zero at the setter
  and the position stayed put. Applying the later speed moved the model
  one tick too early.
- Three occurred during status 123. A single horizontal position change
  occurred with a zero motion sum.
- One was P2 on branch 0 at offset 7 during status 40. The position
  stayed fixed while the predicted horizontal delta was below 0.0001.

All 686 discontinuities first appeared at the same caller of a
position setter. That caller appeared on all 1,280 ticks, including
594 continuous cases. None of the 40 other observed calls began at a
discontinuity. Among the 673 gaps before the first setter, 655 started
with the predicted position already in place and kept it through that
write. These are gaps in observation, even when the final prediction
matches.

The 13 gaps between setters also share one preceding caller. Twelve
finish on the predicted position. The exception is P1 on branch 9 at
offset 34. Compare one matching pair with that pair at the same two
call boundaries, and check the incoming position before the common
caller. A shared caller narrows the search without identifying which
earlier write changed the position.

Observe the old coordinates earlier in the tick for the 18 first-write
gaps and between setters for the remaining gap. Compare action changes
and support contact separately. Do not infer a particular platform,
collision rule or self-motion mask from these counts. The 33 exceptions
remain excluded from movement acceptance.

## Contact and position at the shared caller

A second capture kept the setter observations and added the two inputs
and the recorded delta for each axis at the common call. Removing those
six fields recovered all earlier observations in order. Use each axis's
own requested word. The Y store precedes X, so the X value at the Y
store still represents the previous horizontal position.

Subtract the ground object's offset from the contact coordinate and
round to binary32. Subtract the prior coordinate from that result and
round again. An independent bitwise check matched the requested word
and recorded delta on both axes of all 1,280 calls. The last observed
setter for each axis also matched the recorded endpoint.

| Velocity model outcome | X changed here | Y changed here | Neither changed here |
| --- | ---: | ---: | ---: |
| Predicted endpoint | 0 | 0 | 1247 |
| Exception with continuous observations | 3 | 0 | 11 |
| Exception with an observation gap | 1 | 10 | 8 |

The common call changed one axis on 14 of the 33 exceptions. A later
setter ran on six exceptional ticks. Keep the earlier input to this
calculation separate from the setter's own delta. Inferring movement
from the setter alone would miss motion already present on entry.
This is a full-title Vanilla observation. No Legacy collision behavior,
support identity or live movement write is certified.

## When the sampled speed changes the result

The same 1,280 observations give a second comparison point. At the
shared ground update, sum the active velocity slots in descending order,
rounding each addition to binary32. Add that sum to the previous tick's
position and round each axis again. Compare both coordinates together.

| Sample used | Matches on entry to the update | Matches immediately after | Matches at end of tick |
| --- | ---: | ---: | ---: |
| Previous tick's velocity | 617 | 610 | 610 |
| End-of-tick velocity | 1,252 | 1,247 | 1,247 |
| Velocity at the shared update | 1,271 | 1,257 | 1,255 |

The update-time velocity retained every original endpoint match. Adding
the **observed** contact delta to its predicted position reproduced 1,269
endpoints. This last comparison uses a measured correction that depends
on position. It cannot predict contact independently.

Of the eleven remaining cases, seven already had earlier writes on
branch 9, P1, offsets 15 through 21. Two horizontal differences occurred
on branch 0 without an earlier observed setter, P2 at offset 7 and P1
at offset 47. Two other cases matched the ground update but changed
afterward, P2 on branch 9 at offset 20 and branch 7 at offset 34.
Moving the observation to the first setter everywhere would also lose
eleven previously correct entry comparisons on branch 9.

Keep the original 33 exceptions open. Check the two horizontal differences
before the first write, and record the source of each adjustment outside
the common update. This review uses existing Vanilla data only.
