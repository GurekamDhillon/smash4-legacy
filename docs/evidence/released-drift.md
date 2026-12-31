# Air drift after releasing the stick

In the [extended Vanilla movement run](extended-movement.md), the installed
fighter parameters predicted both velocity components and both coordinates
exactly for **124 consecutive fighter ticks across four windows**. This is a
baseline for the air-drift check. Stick reversals and Legacy tuning remain open.

The US v304 capture used the historical Windows observer at `2611fb9` with
paired transfers and routing from `6944ccd`. Its SHA-256 is
`91d49adc7930e46d0654957ce75c9e51ba8f57dfb042ef4d75e2204eca9f9cc6`.
Restore frame 3253. Hold the stick inward through tick 15, then release
on tick 16. Ticks are zero-based after each step. Both fighters were
descending at tick 15. The neutral controls remained stationary.

| Fighter | Inward tilt | Release window | Ticks | Horizontal speed at tick 15 | Final horizontal speed |
| --- | ---: | --- | ---: | ---: | ---: |
| Luigi | 0.75 | 16–63 | 48 | 0.726677 | 0.366677 |
| Luigi | 1.00 | 16–63 | 48 | 0.734177 | 0.374177 |
| Meta Knight | 0.75 | 16–33 | 18 | −0.797034 | −0.581033 |
| Meta Knight | 1.00 | 16–25 | 10 | −0.990000 | −0.870000 |

Use full precision from the installed fighter table. Only the displayed
speeds are rounded. Initialize once per window from tick 15. On each
subsequent step, move horizontal speed toward zero by the fighter’s air
friction and subtract gravity from vertical speed, capped at terminal
descent. Add the predicted velocity to the predicted position. Round each
operation to binary32 and compare all four bit patterns without resetting
to later observations. Luigi’s friction was 0.0075 and Meta Knight’s was
0.012. At full tilt, both matched the installed horizontal speed cap from
entry into the observed descending status through tick 15.

The offline check rejected 33 altered cases, including single-bit changes,
swapped ticks and wrong parameters. It stops before the next status change
or the recording limit. It excludes the earlier departure steps and does
not resolve the 33 position exceptions elsewhere in the original review.
Support contact, acceleration under reversed input, the rest of the roster
and the integrated Legacy build still need direct comparisons.
