# Defensive inputs for Legacy

The working target is Melee NTSC 1.02 for ordinary damage. Keep a stock Wii U trace as a comparison. This is a playtest proposal for DI and a confirmed choice for crouch canceling. The helpers run independently of a rendered match.

## In damage order

1. Record the pose before contact. Apply the crouching modifier once on an eligible attack, before choosing tumble. Never turn an input during freeze into a pre-hit crouch. See [CROUCH.md](CROUCH.md).
2. Start one `influence::Reaction` per victim entering eligible damage hitlag. Feed calibrated main stick samples once a simulation tick through `tick`. Apply the returned displacement through the collision code. An invalid flick, shield hit or forbidden movement must not invent a shift.
3. On release, pass live main and C-stick samples and pre-DI launch velocity. The result has an ASDI offset and a launch vector. Apply the shift before trajectory DI. Resolve ground contact and any intervening state changes in the fighter callback. When those change velocity, use the lower-level `crouch::DamageShift::exit` followed by `influence::steer` on the updated vector. Do not call both paths.
4. Full perpendicular main stick steers by 18 degrees. Parallel stick has zero effect. Half perpendicular input yields 4.5 degrees. The signed square governs eligible launches even below tumble. Omit Wii U launch speed influence and avoid applying the stock DI handler a second time. Never consume a delayed action-buffer direction.
5. Resolve floor contact, tumble, tech, missed tech and normal landing against the stage. ASDI-down alone grants no armor, extra knockback reduction, floor snap, guaranteed interrupt or automatic tech. Throws, shields, armor, grounded horizontal hits, electric hitlag and forced states need individual comparisons.
6. Persist all input ages in each victim's checkpoint. Reset on a new stock. A repeated release after rewind must apply once. Pairs must agree on the ruleset.

## What establishes the target

- The supplied Melee reference configures a radius of 80 with zero minimum in `gm/gmmain.c`. `sysdolphin/baselib/controller.c` applies `HSD_PadClampCheck3` to both sticks before the fighter dead zones. Legacy damage uses that circular limit in normalized coordinates while retaining the S4 wire precision. For example, a full corner against a perpendicular launch gives an 18 degree turn, six units of SDI and three units of ASDI. The two displacements require separate callbacks. The original pad, Vanilla and unrelated actions stay unchanged.
- [Melee damage code](https://github.com/doldecomp/melee/blob/80d9ed0001f2223d4f6efd61be093d1d489cd5fd/src/melee/ft/kinds/ftCommon/ftCo_Damage.c#L521-L598) supplies the order and signed square. The local GALE01 rev 02 common table fields 0x1A8, 0x1AC and 0x4BC were checked for turn cap, shoulder speed factor and ASDI distance. Shoulder speed is neutral. The portable trig calls still require cross-platform replay checks.
- The local Legacy TE 2.5 code list at `LegacyTE/RSBE01.txt` identifies DI below tumble, an 18 degree squared turn, scaled stick input, C-stick ASDI, grounded ASDI-down, shield ASDI and a one-third crouching reduction. A code heading alone cannot establish all per-hit distances or exceptions. [Legacy TE](https://unofficialsmashlegacy.weebly.com/legacy-te.html) builds on PM 3.6. [Project M](https://www.ssbwiki.com/Project_M) restores light-hit DI.
- Compare [trajectory DI and speed](https://www.ssbwiki.com/Directional_influence), [shift mechanics](https://www.ssbwiki.com/Smash_directional_influence) and [crouching](https://www.ssbwiki.com/Crouch_cancel). A base shift is in game coordinates. Screen pixels and stage sizes differ.

## Promotion to match evidence

Test the same recorded pads on the stock and proposed rules, with the same build, fighter, stage, hitbox, position, percent and RNG seed. Capture pre-hit pose, hitlag, qualifying input times, position each tick, launch angle and speed, contact, tumble, remaining stun, tech outcome and first actionable frame. Compare weak pokes, throws, combo starters, rapid multi-hits, horizontal finishers, near-vertical finishers, platforms, shallow ledges, slopes, walls and hits while already down. Include light and heavy victims. Record DI-only, C-stick-only, late down, pre-crouch and both together. Repeat with rollback and subframe replacement.

Track escape frequency, guaranteed follow-ups, same-hit punish windows, KO thresholds and first mismatches. First inspect an individual move's scale and connecting hitboxes if multi-hits fall apart. Require evidence before changing the global defense. Preserve shield SDI, Amsah techs and slide-offs as separate tests.

Run `clang++ -std=c++20 -ffp-contract=off tests/game/influence.cpp -o build/influence` and the corresponding crouch test. The independent vector sweep checks host math and a simulated snapshot. It cannot establish game-engine hook placement or match feel.

`tests/game/damage_gate.cpp` checks all 40,401 wire directions and magnitudes for both sticks, plus both seats across seven-frame corrections using synthetic damage callbacks. The shared hint filter prioritizes changes where projecting a diagonal crosses a dead zone. For instance, moving from (99, 29) to (100, 29) drops the vertical component. This affects hint timing in both profiles and preserves every original pad byte. Run the test through `tests/game/validate_combat.py` or build it separately with the same options plus `-Iruntime/ppc`.
