# Fighter motion observed in two-seat matches

These are partial observations from the full US title on Windows x64.
The original [42-branch roster runs](roster-movement.md) used the local
Legacy movement data and the runner associated with
`88e90a422506b3516976da2ef71b625abf6062ad`. The observations below
come from a later review of those runs. They do not add launches or
corrections to the earlier totals. Seven distinct captures supplied 294
corrected steps each. The audit checked the recording, seat, owner and
selected fighter before comparing positions. It rejected 48 altered
samples. The 2,058 corrected steps cover the full branch sets, including
checks unrelated to jumping.

## Ground routes outside the exact body count

The US v304 source review matched 1,034 of the 1,044 requested ground
actions to a single body motion and script. The remaining ten need
different checks. The supplemental audit keeps the original counts and
the 74 parameter fields awaiting review.

| Fighter | Actions | Observed | Still needed |
| --- | ---: | --- | --- |
| Ryu | 3 | Each action has separate weak and strong scripts with bounded hit intervals. | Record which strength each input selects and the resulting active ticks. |
| Olimar | 5 | Six pummel scripts and 18 throw scripts share four article motions. There are four throw timer patterns across three directions. The pivot grab has animation and cues. | Confirm article selection, target contact and throw application. Trace the pivot grab through dispatch. |
| Mega Man | 1 | Two motion slots have the same jab key. | Identify the slot the fighter actually uses. |
| Meta Knight | 1 | Six recorded input branches began with the rapid-jab start and continued into the loop. A single press reached the finisher. | Check each transition against actual hit, release and recovery ticks. |

Rechecking the six branches covered 192 observed ticks within an existing
57-branch capture. The reader checked all 399 corrected rows in that
capture and rejected changes to the motion selector, finisher, fighter
order and tick index. These rows belong to the existing recording.

To reproduce the source counts, add `--ground-sources BASE UPDATE REFERENCE IMAGE`
to the [roster reconciliation command](../../tools/roster_reconcile.py).
Use the local base and update directories, the independent command
reference folder and the generated image for that update. The report
prints counts only. Exit 1 keeps the audit open for review. Exit 2
indicates invalid evidence. The physical boundary of a command alone
does not establish when a hit or throw takes effect.

## First aerial jump

Compare two branches of the same recording. Start from neutral, jump
once and release. In the second branch tap jump again at tick 10.
Check that state agrees before the new input, verify the fighter and
controller owner, and subtract vertical position at tick 10 from
vertical position at tick 11. These are differences in title coordinates
over one tick. They are neither launch velocities nor peak heights.

| Fighter | Single jump | With second input |
| --- | ---: | ---: |
| Ness | 1.023888 | 1.881935 |
| Kirby | 0.707844 | 1.609951 |
| Jigglypuff | 0.748383 | 1.596912 |
| Pit | 1.030037 | 1.918999 |
| King Dedede | 1.194653 | 1.912115 |

Dedede repeated the result against three opponents. Jigglypuff moved
8.387993 units farther inward through tick 17 in a separate drift
comparison. Kirby entered the inhale animation in a separate trial.
Animation entry alone says nothing about capture or copying.

## Ganondorf

The grounded side-special branch moved 10.855743 units horizontally
through tick 17. The starting and ending heights agreed. A separate
forward aerial entered its attack animation at tick 10. Neither
observation establishes hitbox timing, a successful hit or recovery
distance.

## Two more special moves

A separate review checked two archived Windows US v304 recordings against
their input and source manifests. For both, the recorded movement sources
match `88e90a422506b3516976da2ef71b625abf6062ad`. The Samus run used the
42-branch runner. The Pikachu run used the earlier instrumented 39-branch
runner. These are observations from the [existing sweeps](roster-movement.md).
They add no new runs or corrections.

For each run, compare P2 against idle from the same neutral checkpoint.
Check the script ID, both fighter kinds and both owner handles before
interpreting position. On tick zero, press B with the vertical stick at
full deflection. Release on the next tick. P2 stayed at the same horizontal
coordinate in each comparison. Idle height stayed at 56.009609 throughout.

| P2 and input | Script ID | Observed vertical movement |
| --- | --- | --- |
| Samus, down + B | `3D93732B0DE229AE` | From 56.009609 at tick 0 to 59.792606 at tick 6. The peak was 60.827610 at tick 11. Height fell to 59.528606 at tick 17. |
| Pikachu, up + B | `398FBB2FB30E2771` | Height stayed at 56.009609 through tick 14. The next three readings were 67.009605, 78.009605 and 89.009605. |

All 294 and 273 corrected rows matched their original observations.
For these two specials the corrections only covered ticks 0 through 6.
Samus's peak and Pikachu's first travel segment occur later. The reader
rejected eight alterations to the route, idle branch, correction tags
and completion records. Output digests in table order were
`7f84784432132392c8a861cb66f8e98bc1e9207342f0fd8a09cf49bccac6e512`
and `28a73d7748a0965793bc8a412a43fc4f15efb0debfde21fe399d558ec118f442`.

These tests leave bomb creation and hits, stored charge, missile variants,
grapple recovery, the second Quick Attack segment, redirection, landing,
Melee comparisons and in-game costume sets unverified.

## Remaining checks

These samples establish part of each fighter's movement or move
startup. They leave later jumps, reference behavior, revised gravity,
projectile and hit interactions, recovery and all live costume checks
open. The other selections in the earlier sweep keep their existing
status. Reaching an attack animation does not by itself establish
sword spacing, reflector windows or projectile behavior.
