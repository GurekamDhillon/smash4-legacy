# Neutral aerial contact and down taps

This is a private US v304 Vanilla match diagnostic. It uses the historical
instrumented host described in [the movement report](extended-movement.md).
Run the same Luigi and Meta Knight checkpoint at 3253. Preserve the
recorded-input and neutral branches. Add a one-tick jump on tick zero on
each of the other eight branches. Keep one plain hop as a third control.
All times are zero-based post-step indices. Each branch ran for 64 ticks,
then repeated twice in reverse order. Both orders resolved the same owners.
The test checked 129 recorded control frames and the three unchanged
branches matched the previous capture. The short hop returns to the
starting height on tick 52 for Luigi and 35 for Meta Knight.

## Neutral air

Press A for one tick with both sticks neutral. Both fighters entered neutral
air on the press. Through the tick before ground return both positions and
both components of velocity matched the corresponding plain hop. Each
return was at the starting position with zero velocity and landing motion
time zero. The two installed motion tables independently identify the
attack and neutral landing motions.

| A press | Luigi outcome on tick 52 | Meta Knight outcome on tick 35 |
|---|---|---|
| Tick 7 for Luigi, 6 for Meta Knight | Ordinary heavy landing | Neutral aerial landing |
| 18 ticks before return | Neutral aerial landing | Neutral aerial landing |
| 12 ticks before return | Neutral aerial landing | Neutral aerial landing |
| 6 ticks before return | Neutral aerial landing | Neutral aerial landing |

The ordinary heavy landing followed the same attack status as the other
seven. Checking only the attack and ground return would conflate them.
The landing-specific status and motion differ. No landing flag was sampled
before initialization. This run cannot determine adjusted lag or the first
actionable tick. Keep the Legacy write disabled for an unknown route.

## Single-tick down input

Meta Knight reached peak height on tick 19. A full down tap on tick 17 or
19 left the entire 64-step trace unchanged. A tap on 21 first changed the
result on 22. He stayed in the short-hop motion, moved down at 2.656 units
per tick on 22 through 26 and returned to ground on 27 with a heavy landing.
The ordinary descent reached 1.605286 units per tick and landed light on
35. The eight-tick difference describes these inputs only.

Luigi entered another motion on each tap at 25, 27 and 29. Exclude those
results from fast-fall comparisons. Do not port a timing rule from a
different action or infer Melee timing from the Vanilla sample.

## Checks and limits

All 74 status writes agreed with the observed source, return and readback.
An earlier request was present on 71. The movement checks rejected 25
substitutions of plain-hop records. The capture does not measure latency.

A separate [adapter regression](../../tests/game/fall.cpp) corrects the
same seven ticks three times. It alternates a descending tap with ordinary
ground contact, an ascending tap with continued descent, and the original
descending case. Both seats across 23 local parameter rows passed 16,698
ordinary ticks and 1,288 corrected ticks including the existing cases.
Those inputs are synthetic. Repeat on the integrated build with the
pre-landing decision, ground contact, stock identity and input timing
observed independently before approval.

## Adjacent timing follow-up

A second full-title run reused the historical Vanilla checkpoint, the
recorded-input branch, neutral pads and unmodified short hop. All three
controls matched the prior run. Check the 129 recorded control frames,
then repeat all ten 64-tick branches twice in reverse order. The following
results describe only this spawn and these two fighters.

Press A for one tick, working backward from the ordinary return to the
starting position. The attack motion began on the press in all ten cases.
The positions and velocities through the last airborne tick matched the
plain hop. The landing motion started at time zero with zero velocity.

| Ticks between A and return | Luigi, tick 52 | Meta Knight, tick 35 |
|---|---|---|
| 1 | Heavy | Heavy |
| 2 | Neutral aerial | Heavy |
| 3 | Neutral aerial | Heavy |
| 4 | Neutral aerial | Heavy |
| 5 | Neutral aerial | Neutral aerial |

For Meta Knight a down tap at 18, one tick before the apex, matched the
plain hop for all 64 ticks. A tap at 20 first changed movement at 21.
He descended at 2.656 units per tick through 25 and landed heavy at 26,
nine ticks earlier than the control. Luigi entered another action on both
26 and 28. Neither of his taps qualifies as an ordinary fast fall.

The receiver agreed with all 71 writes and earlier requests were visible
for 69. The observation test rejected 28 plain-hop substitutions. Replaying
the writes against the PR 158 host with both simulated contact states
rejected 568 mutations. The host cleared stale air inputs on the ten
confirmed attack-to-landing transitions when supplied with ground contact.
This experiment did not sample the live decision flag, test a follow-up
input or apply a Legacy lag reduction. Never infer the flag from the
number of ticks above.
