# Ground jump startup in offline Legacy

## What the test measures

On the full US v304 installation, the [two-seat runner](../../tests/rollback/roster_match.cpp) restores a neutral position on the flat version of 75 m and tests controller inputs through the ordinary title code. Use the movement profile with a locally prepared table from the independent reference. Supply the two expected takeoff ticks before launch. This is the same profile as `--legacy-movement FILE`. The stock and dash-only profiles do not enable the jump override.

```text
roster_match IMAGE PADS GAME movement SCRIPT_ID_HEX KIND1 KIND2 TARGET1 TARGET2 --timing-batch
```

[Prepare the input route and local reference](roster-movement.md) and keep all title files, controller recordings and raw observations local. A run requires the selected identities and distinct owner handles throughout. It checks the last grounded and first airborne ticks, the takeoff motion, positive vertical impulse, height change and the last short release. A held control must yield a larger vertical speed. Each seat gets independent short and full inputs in all four combinations after a delayed press. The first airborne tick in those trials is tick 10.

The expanded schedule adds 15 timing branches to the 42 original ones. It compares 1,110 forward ticks per boot with the reverse-order repeat, then checks 399 replayed ticks following 57 predictions. Idle is the unchanged control. All 15 extra predictions must alter the trace. This adds 918 simulated steps to the original schedule and avoids a second trip through character and stage selection. The unextended command retains the original 42-branch log and rejects same-kind pairs. A mirror is eligible only in the timing batch with two distinct owners and equal expected startup times.

## Reviewed demonstrations

These two full-game runs used the sources at `cbe6b13c79693324e737cf54b4c4159622919ae7`. The runner was built before the source commit using the previous host's response file. It does not consume the headless revision banner. The linked gameplay sources, test inputs and binary were checked against the candidate. The separate compile-time schedule test is excluded from the title link. Receipts are SHA-256 digests of the original standard output from each fresh process.

| Seats | Stock startup | Legacy startup | First full hold | Receipt |
|---|---|---|---|---|
| Bowser / Pikachu | 8 / 4 | 8 / 3 | 9 / 4 | `5bd33dd77d954f0dc69ed324c89b018fcb18d56717f1d524762786503af039af` |
| King Dedede / Marth | 6 / 5 | 6 / 4 | 7 / 5 | `15d532c466350223f5d07f3537fa4021c346616b5c7e641381574bd013f8db80` |

Pikachu and Marth took off one tick sooner than stock. Bowser and King Dedede were controls with unchanged startup. In all four cases a release on the stated startup tick produced a short hop. Holding for one further tick gave a full hop. The result held when both takeoffs were delayed and each player independently changed the release. Each run has 14 jump trials covering 252 forward ticks and 98 corrected jump steps. All 798 corrected steps across both complete schedules matched the corresponding forward samples. Independent review covered identity, position, action, kinetic state, branch inputs, hold thresholds and all recorded correction fields.

A further Luigi mirror reproduced the four short/full combinations with distinct owners. The Luigi / Meta Knight run also agreed with all 798 original control observations from the earlier short schedule. Both extra runs matched all 399 corrected steps each.

These results cover a specific offline profile, two recorded controller types and a subset of the roster. Remaining validation includes other fighters, full vertical trajectories and landings, reversed facing, mappings, interruptions, respawn and real peer play. The cross-game motion comparison and roster-wide checks remain open.

## Tracker review for jump-squat

Pikachu jumped after three ticks and Marth after four, each one tick earlier than stock. Bowser stayed at eight and Dedede at six. Across the two runs, 196 jump corrections and all 798 total corrected steps matched.

Other fighters, complete trajectories, interruptions, mapping changes and real peer sessions still need validation.
