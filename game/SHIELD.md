# Ordinary shield hits in Legacy

This is a playtest proposal for the `shield-sdi` checkpoint. It implements the
ordinary guard-impact callbacks in the Legacy fighter adapter. The caller
must still identify those events in the guest, apply the displacement
through stage collision, and compare a visible sequence against both Melee
and stock Wii U. Vanilla ignores all Legacy events.

## Reference

The local Melee Unlocked tree under `sourceport/extern/melee/src/melee/ft`
contains the reference callbacks. The relevant values were checked in the
owner's GALE01 revision 02 common table, using the field layout in `types.h`.

- `fighter.c` filters horizontal input through the 0.28 dead zone and
  advances the active direction timer at 0.25. Every surviving horizontal
  sample already clears that second threshold.
- `kinds/ftCommon/ftCo_Guard.c` in `ftCo_80092F2C` resets the horizontal
  timer on impact. The guard animation duration parameter uses resolved
  shield damage and the fighter's light shield amount. The common fields
  at 0x28C, 0x290, 0x2E4 and 0x2E8 yield 16.25 for ten damage with full
  shield and 6.5 with maximum light shield. The engine controls animation
  completion and the transition into holding or dropping guard.
- `ftCo_80093240` and `ftCo_800932DC` use the horizontal main stick and
  current floor tangent. The common fields 0x4B0 through 0x4C0 supply the
  threshold 0.7, four-tick window, scales 6 and 3 and multiplier 0.66.
  On flat ground, a full qualifying flick moves 3.96 units. A held release
  adds 1.98 once, even when flick SDI was disabled. Both require ground
  contact. The optional Melee Unlocked UCF extension is excluded.

## Calling the adapter

Send `guard.tick = shield::Tick::Impact` once with nonnegative integer
`guard.damage` and normalized `guard.light`. Set `hitlag` from the real
simulation on every tick. On subsequent `Frozen` ticks supply `can_sdi`.
On the single `Release` tick, report the end of hitlag, independently of
whether the player releases the shield button. Supply the current upward
unit floor normal in `guard.normal` for each shift callback. Leave it empty
when the stage no longer supports the fighter. `None` cancels pending
state, including when a damage reaction replaces guard.

Read `effects.guard.stun` only on impact. Apply `effects.guard.shift` once
per simulated tick, replacing the corresponding stock shift. Ordinary
damage effects stay empty. This path never changes fighter velocity,
pushback, hitstun, floor contact or the animation clock. Keep the stock
path for special shields and powershields until reviewed separately.

## Meter callbacks

For ordinary Legacy guard, pass one optional `shield_meter` event. Omission
preserves health. Use `Drain` on a held physics tick, `Hit` on a guard
impact, or `DrainAndHit` if both occur in that order. The light value must
match the impact. Use `Recover` only when regeneration is authorized.
The fighter decides when to re-enter guard. Do not combine a held shield
with an air dodge or an aerial landing.

The NTSC 1.02 common values use 60 starting health and 0.07 recovery per
eligible tick. Holding costs 0.14 times a factor from 0.1 to 2. Strikes
subtract damage reduced by 10 to 30 percent. Exactly zero still holds.
Below zero, a depleted hold stops at zero and skips any later impact that
tick. A strike break restores 30. In either case handle the reported break
instead of ordinary stun or displacement. These are separate branches in
`fighter.c` and `ftCo_Guard.c`. The adapter saves health per fighter across
corrections and controller changes. A new stock or removal resets it.
Vanilla keeps its original behavior. Visible break, recovery timing and
special shield rules still need independent game evidence.

## Verification

From the repository root, compile `tests/game/shield.cpp` with
`clang++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror -I runtime/ppc`
and run the result. The fixture compares horizontal thresholds and slopes,
clears stale state across stocks and ports, rejects conflicting callbacks,
and replays seven corrected frames through `RuntimeAdapter::corrected`.
It uses synthetic events. Visible guard drop, input-to-action timing,
shield pushback, edge collision and a real match remain open.
