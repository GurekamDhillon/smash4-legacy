# Movement from a standing start on the full title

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
