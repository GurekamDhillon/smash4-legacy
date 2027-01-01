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

## Remaining checks

These samples establish part of each fighter's movement or move
startup. They leave later jumps, reference behavior, revised gravity,
projectile and hit interactions, recovery and all live costume checks
open. The other selections in the earlier sweep keep their existing
status. Reaching an attack animation does not by itself establish
sword spacing, reflector windows or projectile behavior.
