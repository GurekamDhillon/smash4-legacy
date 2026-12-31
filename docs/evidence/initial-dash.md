# Initial dash in two offline Legacy matches

The [movement test](roster-movement.md) applies the reference dash speed before the first frame. See [the stock controls](legacy-parameters.md) and the [expanded timing schedule](jump-squat.md). Each of the following pairs started from its own input recording on the flat version of 75 m. Both used the full US title and the gameplay sources at `cbe6b13c79693324e737cf54b4c4159622919ae7`.

| Seats | Independent output receipt |
|---|---|
| Luigi / Luigi | `39bfc0b4989de441ce0b638a9647c2b56e717d29e1c91f102f2ed905eeb73a13` |
| Luigi / Meta Knight | `3dde057eaa1e57994504de3ff478349980aa2e692bf9c4cb6e64f419a90f13c6` |

Receipts are SHA-256 digests of standard output from separate processes. Each provided 1,110 forward ticks plus the reverse-order repeat and 399 corrected steps. For each run, the three dash branches contributed 54 forward ticks and 21 corrected steps. All corrections matched. The mirror required independent actor handles even though both fighter IDs were identical.

Compare a held forward stick, one forward tick followed by release, and an opposite hold from idle. Luigi's stock initial magnitude is 1.28. The imported value is 1.30. Both Luigi seats reached the imported magnitude in opposite directions on the initial dash. The held and released inputs entered dash on tick zero, with first displacement one tick later. The opposite input required one turn tick before dash. Forward hold entered run after ten dash ticks. The one-tick flick remained in dash through the final observed tick 17.

The attack experiment used a separate A press after starting the dash. On the four expanded routes, the observed dash attacks occurred at offsets 6, 7 and 8. The early attacks at offsets 2 to 5 produced a different move. An action transition alone cannot establish hitbox timing. The longer jab trials also found King Dedede's second jab at tick 19 when the second press came at 8, 12 or 16. The previous observation ended at 17. Pikachu and Meta Knight did not show the same second-jab motion in these runs.

The demonstration covers Luigi's imported start speed. Other fighters, start and end times beyond the sampled windows, all position exceptions, drift, run braking, attacks, collision and roster parity still require independent validation.

## Tracker review for initial-dash

Luigi reached the imported 1.30 initial speed in opposite directions against a stock magnitude of 1.28. The first displacement followed one tick later. Both runs preserved ownership. All 42 dash corrections and 798 total corrected steps matched.

Complete the other fighters and positions, compare duration beyond the sampled windows, and validate the remaining turn, collision and release cases.
