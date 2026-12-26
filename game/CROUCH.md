# Crouch cancel and damage influence

`crouch.h` models an ordinary damage reaction. A fighter entering or holding
a crouch takes two thirds of the original knockback. Releasing crouch,
holding down during an attack, or moving a stick after impact cannot
activate the reduction. Crouch does not change damage percent.

## Integration order

1. Save the victim's motion before the hit. Map only Squat and SquatWait
   to the matching `gameplay::crouch::Pose` values. SquatRv is the release
   motion. Map every other motion to Other. Do not infer pose from a pad
   sample or reuse a crouch flag from a previous hit.
2. Apply `knockback` to the unmodified hit once, before other state modifiers,
   scale, armor and the knockback minimum. Feed the resulting knockback
   through the normal angle, launch and hitstun calculations.
3. Pass the same saved pose and integer applied damage into `victim_hitlag`.
   The base is damage divided by three plus three frames. Truncate the base
   and the result of multiplying it by the hit's multiplier separately.
   A qualifying victim then keeps two thirds, truncated again. Apply the
   caller's minimum followed by the twenty-frame cap. Leave the attacker's
   hitlag calculation independent.
4. Keep one `DamageShift` per victim. Call `begin` with the current main stick
   when installing the ordinary damage callbacks for positive hitlag.
   Include this value in the same rollback checkpoint as the motion,
   position, hitlag counter and input history. Clear it on interruption.
5. Pass normalized stick coordinates in the range −1 to 1, with positive
   Y pointing up. Supply zero for an unavailable C-stick. Each axis at
   or inside ±0.28 becomes zero. The per-axis tap threshold is ±0.25
   after this filter. Input calibration remains the host's responsibility.
6. On each subsequent in-hitlag input tick call `during` once with the
   main stick and current SDI permission. Entering a direction or reversing
   sign opens a four-tick window on that axis. If either window is open
   and magnitude reaches 0.7, SDI moves the fighter by six times the stick
   vector and consumes both windows. A held direction stays consumed.
7. On the damage exit callback call `exit` once. ASDI prefers a C-stick
   of magnitude at least 0.7, otherwise it uses a qualifying main stick.
   Apply three times that vector as a position change before trajectory DI.
   The callback does not require a fresh tap. Let the collision system
   decide floor contact and landing. Neither shift directly changes
   knockback, hitstun, velocity or grounded state.

For example, holding down through a standing hit yields one downward
ASDI shift of three units and full knockback. A fighter already in
SquatWait gets the same shift plus crouch reduction. In both cases the
held stick produces zero repeated SDI shifts.

## Evidence and scope

Checked against [doldecomp/melee at 80d9ed0](https://github.com/doldecomp/melee/tree/80d9ed0001f2223d4f6efd61be093d1d489cd5fd/src/melee/ft).
Line numbers below use that revision, relative to `src/melee/ft`.

| Source | Behavior checked |
| --- | --- |
| `kinds/ftCommon/ftCo_Damage.c` 118–145 | `ftCo_Damage_CalcKnockback` tests the current pose before armor. |
| `fighter.c` 2811–2977 and `ftcommon.c` 658–666 | Saved motion, integer hitlag arithmetic in `ftCommon_CalcHitlag`, minimum and cap. |
| `fighter.c` 1778–2035 | `Fighter_procInput` filters both sticks and updates the two main-stick timers independently. |
| `kinds/ftCommon/ftCo_Damage.c` 416–421 and 500–518 | Timer reset and `ftCo_Damage_OnEveryHitlag` gating. |
| `kinds/ftCommon/ftCo_Damage.c` 555–585 and `ft_0DF1.c` 109–116 | `ftCo_Damage_OnExitHitlag` and `ftCo_800DF608` select a single stick before angle DI. |

The local NTSC 1.02 reference confirmed the common scalar fields at
`0x000–0x00c`, `0x124`, `0x194–0x1a0` and `0x4b0–0x4bc`.
No disc, extracted tables or engine source are needed by the test.

Compile `tests/game/crouch.cpp` as C++20 with strict floating point and
contraction disabled. The synthetic tests cover timing, held inputs,
state transitions, stick precedence and checkpoint replay. They do not
establish that the target game invokes these callbacks. Verify real launch
speed, stun duration, collision, platform edges and actionable landing
frames on the same build before judging how often downward ASDI keeps a
fighter on the floor. Shield hits, special damage callbacks and modified
controller patches are outside this helper.
