# Walking and traction

Partial title evidence for `walk-traction` on the historical instrumented
host `2611fb990e562eeb6754c0a77133c4024cd1926d`. Two recordings cover the
same seven ticks and count as one observation. Removing the additional
routing rows from the second reproduced the first byte for byte.

At frame 3253 both fighters started from idle at rest. One branch used
the recorded inputs and the other kept the same controllers neutral.
For ticks 0–5 the script holds horizontal stick +0.67 for Luigi and
−0.67 for Meta Knight with no buttons or other axes engaged. Both
entered the slow walk motion on tick 0. Horizontal displacement began
on tick 1 and the magnitude of horizontal speed increased on each
remaining walking tick. Both neutral controls remained idle and stationary.
Vertical position stayed constant in all four traces.

| Fighter | Slow walk ticks | Horizontal speed at tick 5 | Displacement through tick 5 |
|---|---:|---:|---:|
| Luigi | 7 | +0.2633765 | +0.6477432 |
| Meta Knight | 6 | −0.5267963 | −1.3379211 |

On tick 6 Luigi continued walking. Meta Knight changed to −0.35 and A
and entered the forward tilt motion. Exclude that tick from his walking
acceleration comparison. It cannot establish braking after stick release.
The motion labels matched unique entries in each installed fighter's
verified motion table.

For both players in both branches, the previous horizontal position
plus the current reconstructed horizontal speed, rounded to binary32,
matched the recorded position exactly on all 28 steps. The speed comes
from the sum of the enabled kinetic components. Seven offline fault
injections were rejected, covering input swaps, incorrect motion labels,
neutral drift, the wrong action, position and speed errors and vertical drift.

This observes the baseline title at one walking stick strength. The
recording does not establish a Legacy override, a full stick sweep,
maximum speed, stopping distance after release or parity with the
gameplay reference. These remain open.

Recording SHA-256 digests in capture order

- `bd4d6c7342e6d1839cdc5730c1599f5585ee45b88d9708a5a4bcc46add890d1d`
- `bce7534385d3e44510808aceb56f5b962ef6a633706653e647ef8f2bace30017`

Input script SHA-256 `44b0954a580c67e655a7ac21049935d4128540e7f073f82a2119b11efddc2caf`.

## Replaying the kinetic components

The [host reader](../../host/fighter_kinetics.h) adds the selected XY
slots from 7 down to 0 with binary32 rounding. For the second recording
above, feed all enabled slots to `sum` and compare both result words
with the independent offline calculation described in the
[velocity review](movement-traces.md#kinetic-components). The two results
matched bit for bit at all 640 observation points. This includes the
restored starting samples, 104 nonzero vectors and four instances where
velocity alone does not predict actual displacement. Flipping the final
vertical result's low bit made the comparison fail.

For use in a fighter callback, the resolver must supply the subset
responsible for the fighter's own motion on this step. In particular,
a total velocity that includes launch or external forces cannot be
substituted for the fighter's walking speed. The
[session test](../../tests/session/checkpoint_match.cpp) exercises
all 256 subsets, wrong actors and frames, nonfinite values, both
callback orders and resimulation. The replay compares recorded
components offline. The session test uses a synthetic driver. Neither
identifies the live self-motion subset for every action.
