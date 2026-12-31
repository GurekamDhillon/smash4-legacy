# Fighter input and state adapter

[RuntimeAdapter](runtime_adapter.h) runs on the simulation thread. It joins
the two canonical controller samples with events from the fighter and stage
code. All state is per match. No controller, clock or process-global game
state is polled.

## Input and effects

When the movement resolver exposes individual kinetic contributions,
use [bind_self_motion](../host/fighter_kinetics.h) during callback
collection. Read the current frame and full actor key from the same
restored world on each pass. The resolver chooses the enabled slots
that represent self motion before acceleration. Reject the batch on
failure. Never reuse a previous prediction's sample after a rewind,
even when its frame and actor key match.

The helper updates horizontal speed and the vertical input to an
existing fall event. It leaves pre-DI velocity and action eligibility
alone. See the [walk observation](../docs/evidence/walk-traction.md)
for replay coverage and limits.

Start one adapter per match or rematch. Supply the agreed
`mu_net::SessionDescriptor`. Legacy also needs a `MatchSetup` with imported
`Rules`, both players' `Parameters`, calibrated flick and neutral gates, and
the buttons mapped to jump and dodge. Gate values in the tests are synthetic.
Vanilla needs no setup. It rejects every Legacy assist in the descriptor,
ignores all fighter events and passes the original pad object to the driver.

Supply one `FighterEvents` record per player per simulated tick. Set
`present` only for a mapped fighter. Missing actors, a new stock and a
controller change clear that player's previous input edges. The action
buffer age and manual L-cancel choice survive a reset. A controller change
preserves the fighter's pending damage reaction. The replacement stick
establishes a fresh SDI baseline. A disconnected pad contributes neutral
damage inputs. Removal, a new stock or an interrupt still ends the reaction.

| Signal supplied by the game | Effect returned to the simulation |
| --- | --- |
| Eligible buffered buttons and optional cancel | One fresh or buffered press with its direction and age |
| Facing, speed, dash and special windows | Turn request, up-smash cancellation or a changed facing and velocity |
| Lagged aerial landing entry | Player-specific landing lag and optional green or red tint |
| Eligible air dodge and resolved contact | Dodge velocity or special landing with horizontal speed and lag |
| Ordinary fall with optional horizontal limit | Vertical speed and fast-fall entry, plus optional horizontal acceleration |
| Ordinary impact and pre-hit pose | Knockback and victim hitlag before damage-state selection |
| Subsequent damage freeze and release | SDI or ASDI displacement, then the eligible launch vector |

For ordinary falls, set `drift_limit` only when the fighter's independent
horizontal limit is known. Supply pre-acceleration horizontal self velocity
in `speed` and apply the returned delta once. An action interrupt suppresses
both axes of this combined callback. Restoring a frame must also restore
its velocity and actor context. Callers without that limit retain the
vertical-only behavior. The live fighter binding still needs verification.

Pass the exact move and contact transitions, including ticks with no action.
Ordinary landings and auto-cancel windows omit `landing`. A lagged aerial
requires its own mapped full duration in the roster audit range of 1 to
255 frames. A missing duration rejects the callback before a rewind or
any change to either fighter. A wall or rejected
platform crossing cannot produce a dodge landing. Feed the resolved launch
velocity on release. Route displacement through stage collision before
applying launch. When collision changes the launch vector, use the staged
procedure in [Defense](DEFENSE.md). Do not run both DI paths. Caller-owned
effects must be rollback-safe. Present the tint from the corrected frame.

## Ground jump startup

Use `squat` only when the fighter has committed to an ordinary ground
jump. Supply its original input source on every tick, the animation frame
(zero at entry), and whether the animation has ended. Resolve special
items, action changes and ledge departures before supplying the event.
Omit it after a cancel or takeoff. Pass mapped jump buttons for a button
jump. For the secondary stick pass its actual vertical sample.

The adapter checkpoints the initiating control with the short-hop choice.
A later positive-frame callback that changes this source is rejected before
the rewind, even if the predicted fighter has already entered a different
jump. Correct the entry frame to replace the initiating control. A new
stock, exit, cancel or takeoff ends the previous source binding.

The reference is NTSC 1.02 `ftCo_KneeBend_Anim` before
`ftCo_KneeBend_Check_ShortHop`, then ordinary `ftCo_Jump_Enter`.
The input source remains fixed. Releasing both jump buttons or dropping
the initiating stick strictly below the PlCo +0x7C gate latches a short
hop until launch. Use the current horizontal stick, facing, and ground
speed on takeoff. PlCo +0x78 selects the backward animation. Apply the
returned velocity once, consume the vertical tilt timer (0xFE), and
start airborne physics according to the fighter's action order.

## Ordinary falling

Supply `fall` during ordinary airborne physics only. Read self velocity Y
before gravity, the current vertical tilt timer and the fighter's fast-fall
flag from the same checkpoint. Apply the returned Y speed before collision.
On `entered`, set the fighter's fast-fall flag and consume the tilt timer
(0xFE). Keep both in fighter state through corrections. The action resolver
owns preserving or clearing the flag on transitions. A missing effect means
leave vertical speed alone. Keep any associated sound on the confirmed path.

The reference is Melee NTSC 1.02, `ftCommon_CheckFallFast`,
`ftCommon_Fall` and `ftCommon_FallFast` in `ftcommon.c`, in the order
used by `ft_80084E1C`. The vertical tilt threshold and window are the
float and signed integer in PlCo's common structure at 0x88 and 0x8C.
Both are checked before subtracting gravity. Reaching the apex with zero
vertical velocity still takes a normal step.

## Existing entry points

- **Local simulation.** After `driver::start`, call `adapter.start` at frame
  zero. Call `adapter.drive(pads, events, apply)` in place of the outer
  capture and step pair. It captures before invoking the Legacy-only effect
  callback, then calls `driver::step` with the unchanged pads. Call
  `adapter.rewind(n)` to restore both histories to completed frame n. A
  failed step attempts the same restoration. Only write checkpointed state
  from `apply`. Draws, audio and saves belong on the confirmation path.
- **Network simulation.** `net/driver_peer.h` already captures and steps
  the driver. Use the two callbacks of `DriverMatch::advance` instead of
  `drive`. In the hitlag callback read the restored state for wire tick n,
  save its two event records and return their hitlag flags. In the action
  callback call `adapter.corrected(n, controls, events, effects)` with the
  already sampled controls. Reject a false result. Apply the effects to the
  simulation and return the action digest required by the matcher. Tick 1
  starts at driver frame 0. Replayed ticks automatically recover the
  corresponding input history. Vanilla bypasses both Legacy callbacks.
- **Trace comparison.** `tick(n, pads, events, effects)` runs without the
  guest. Here n is the number of completed frames. `restore(n)` discards
  later checkpoints, bounded by `driver::MOST_CAPTURES`. This path does
  not advance or restore the guest.

The verified controller bridge is `driver::step` → `os::set_pad` →
`VPADRead`, `KPADReadEx` or `HPADRead`. These functions expose controller
samples. They do not expose fighter actions or collision results. The
production guest still needs a verified per-fighter state reader, an
eligible action callback and visible model ownership. The address
used by the test belongs solely to the project's synthetic guest.

## Check private body motion identities

[aerial_bindings.py](aerial_bindings.py) checks the existing private
`szerosuit` export against the supplied update. It reads two local folders,
prints aggregate counts and writes nothing. The reference root must contain
`references/source-contracts-update`, `references/source-params-update`
and the original `reports` folder with its `source-ticks/1` manifest.

```powershell
python -B game/aerial_bindings.py "<update>/content/patch" "<reference root>"
python -B -m unittest discover -s tests/game -p test_aerial_bindings.py
```

The check compares both saved resource indexes against the update, verifies
the five input report digests and compares every row of the big-endian
body motion table with its export. Each aerial needs a unique original body
name, matching lowercase CRC32, matching action parameters and a body attack
script. Weapon scripts can share the same CRC. A landing motion may lack its
own gameplay script. The check examines the package listing and does not
independently extract the scripts or verify their contents against the package.

For offline traces, `inspect(patch, reference).match_body(actor, table_digest,
attack, landing)` accepts only this fighter, the corresponding body table
SHA-256 and a matching pair of motion **indices**. It returns the same
direction names as `gameplay::Aerial`. These indices are local to that table.
Folder counts do not establish a playable roster. The caller still needs
verified player and stock ownership, a lagged landing entry for that fighter
and the observed tick before populating `FighterEvents::landing`. Neither an
input edge nor an interpreted script timer supplies those facts.

## Confirmed software flashes

[LandingFlash](landing_flash.h) consumes the same packed 0xRRGGBBAA words
as `gfx::Scanout::Image`. Record `adapter.picture()` with the **original**
image and its visibility plane after each successful simulation tick.
Keep each screen's image and plane together until confirmation. The token
is valid only for this adapter's lifetime. A corrected prediction gets
a different local ID even when the completed frame number is unchanged.
IDs stay out of the guest and the network protocol.

Supply one `FighterPixel` per visible pixel, in row-major order. Owner 0
or 1 selects the visible fighter model. Coverage 255 is full coverage.
HUD, shadows, other effects and uncovered background have owner 255.
The producer must resolve occlusion and model ownership first. The
present GX2 command stream has no verified fighter labels. Without
these labels pass an empty plane and the original image is returned.

```cpp
const auto* view = painter.present(adapter, token, confirmed, original, coverage);
```

Here `confirmed` counts completed frames. Use the match's confirmed frame
or the completed offline frame. A null result rejects a stale, unconfirmed
or invalid picture. A tinted result belongs to the painter until the
next call. Use separate painters if both screens need persistent outputs.
Never feed a tinted result back into the sink. Repeated draws from the
original sample the same simulation age without deepening the color.

The RGB calculation follows Melee Unlocked `port/runtime/gx/gx_shader.cpp`.
Multiply each normalized channel by its tint, add 35% of the tint, then
blend from the original channel using the current flash amount scaled by
coverage. Clamp to RGBA8 and preserve alpha. Transparent pixels are skipped.
The mask is an explicit software coverage approximation for antialiased
edges. It does not recover individual layers from a flattened image.

## Reproduce the checks

With Clang in an x64 developer shell, run from the repository root.

```powershell
New-Item -ItemType Directory build/adapter-check -Force | Out-Null
clang++ -std=c++20 -O2 -ffp-contract=off -Wall -Wextra -Werror -I runtime/ppc tests/game/runtime_adapter.cpp -o build/adapter-check/trace.exe
if ($LASTEXITCODE -eq 0) { & .\build\adapter-check\trace.exe }
python tests/game/adapter_fixture.py
```

The last command reuses the [native session test build](../tests/session/README.md).
It checks the synthetic ELF for the 24-byte `who` array declared in
`tests/driver/guest.c`. Only the test sink reads and writes those actors'
horizontal positions and velocities through `os::rd32` and `os::wr32`.
The guest consumes those values in movement, graphics and audio. The test
compares a raw 32-frame run to Vanilla, verifies Legacy changes memory
and graphics, then checks all four hashes on every frame of a corrected
Legacy run against a straight run. It also tests guest exit and recovery.
In a fresh memory arena, the test uses the verified fixture `work` buffer
for a synthetic RGBA8 screen copy. Both TV and GamePad scanouts pass the
pixel tests, including corrected predictions, expiration, independent
ownership, partial coverage, hidden pixels and unchanged guest memory.
The fixture has no real aerial animations, combat collisions or player models.

## Ordinary damage action timing

For ordinary Legacy damage the resolver may supply final knockback in
`resolved_knockback` on Impact after all modifiers, including armor and crouch.
Use the validated 0.4 rule. The adapter keeps fractional launch calculations
separate from the integer action timer, following the entry assignment in
`ftCo_Damage.c` and the countdown in `ftCo_8008F744` in the local Melee reference.
The timer is part of the rewind state. Frozen and release callbacks hold it.
On each subsequent unfrozen action tick it decrements before action selection.
At zero the stun restriction lifts, subject to other eligibility checks.

Omit this field when the guest owns the reaction. Interrupt when another state
takes over. A new hit replaces the timer, including a guest-owned hit.
The adapter does not infer collisions, hitlag length or grounded recovery.
Vanilla leaves all action timing with the guest. A real fighter callback must
supply the final value before this can be tested in a match.

## Grounded walk and wait

Set `ground_motion` only for ordinary Legacy Walk or Wait physics. Read
`speed` along the floor from the restored fighter. Supply the effective
surface multiplier, grounded speed cap (fighter attributes +0x34) and walk
scale after modifiers. Wait only uses the surface multiplier. Re-read the
snapshot on each replay. Leave this event absent for unsupported fighters,
other actions and Vanilla. The fighter owns Walk entry (PlCo +0x24), turns,
animation selection, collisions and all special movement.

Use the returned acceleration in place of the corresponding physics callback
before floor projection and velocity integration. Apply surface scaling only
once. For Walk also write the returned `walk_x0` animation input. The scalar
rules follow `ftWalkCommon_800E0060`, `ftCommon_CalcGroundAccel_DashRun`,
`ft_80084F3C` and `ftCommon_SetSelfMovementFromGroundedMovement`.
Melee NTSC 1.02 PlCo +0x30 tapers acceleration by a gain of 0.5, +0x6C
doubles Wait traction strictly above walking speed, and +0x440 scales the
Walk animation input by 1.3. This requires a real game callback for match
validation.

## Ordinary air jumps

Emit `basic_air_jump` only from a confirmed ordinary airborne jump decision.
The fighter owns the input window, eligibility and restored count. Pass the
button or main-stick source and the number of jumps already spent, including
the initial takeoff. An exhausted fighter receives no impulse. Never infer
an air jump from held input. Leave multi-jump and special jump actions,
including character-specific replacements, on their own paths.

On `effects.air_jump`, replace horizontal speed with the current stick X
times the aerial horizontal multiplier. Set vertical speed to the fighter’s
initial jump speed times its aerial vertical multiplier. Write the returned
count back to the same rewindable fighter state once. This follows the
ordinary entry in Melee’s `ftCo_JumpAerial.c`. The two-port correction test
in `tests/game/air_jump.cpp` supplies the decision. Connecting it to live
fighter transitions and comparing actual takeoffs is still required.

## Guard, escape and tumble decisions

Use the [defense adapter](defense.h) only with confirmed fighter callbacks.
Provide `defense.pressure` at every input-timer update, including neutral.
Omit it while the fighter's input timers are paused. Use the same resolved
analog sample and mapped digital buttons in the original and corrected
frames. `dodge_buttons` identifies digital shoulders and `jump_buttons`
identifies jump buttons. Entry decisions require the current sample.

* For [power shields](POWER_SHIELD.md) request Raise at entry or Convert
  with the GuardOn age. Continue only while in the admitted action, with
  the number of completed animation updates. Repeating an age during a
  freeze is legal. Rewinding requires a restored snapshot. An expired
  window cannot be reopened by a decreasing counter. A rejected guard
  decision delegates to the ordinary guard path. A successful decision
  reports eligibility only. The fighter resolves actual collisions.
* For a ground escape use `escape` only at the appropriate interrupt.
  In ordinary guard the spot check precedes roll, then platform pass.
  Main-stick thresholds are inclusive at 0.7 and tilt age must be below
  four. The available secondary stick uses current levels. Wait needs a
  held shoulder and fresh downward tilt. GuardOff only offers a spot
  dodge. See Melee's ftCo_Escape, ftCo_Guard, ftCo_Wait and ft_0DF1 and
  PlCo +0x314 through +0x320. Supply one consistent vertical age for both
  the escape and [platform](PLATFORM-DROP.md) windows.
* For a confirmed ordinary tumble collision supply `defense.contact`.
  Floor takes priority. Digital shoulder age must be below 20, with the
  age immediately before the last press at least 40. A horizontal magnitude
  of 0.2 selects roll relative to facing. The wall action takes the jump
  branch on a recent button edge or upward tilt of at least 0.6625.
  A missed wall leaves subsequent collision handling to the fighter.
  See Fighter_procInput, ftCo_DownAttack, ftCo_Damage, ftCo_PassiveStand
  and ftCo_PassiveWall. These timers are per stock and rewind with it.

Run the synthetic tests through `tests/game/validate_combat.py`.
The host checks decisions and replay. Actual getups, travel, animation,
intangibility, platform geometry and live gameplay still require traces.

## Ledge decisions

[ledge.h](ledge.h) is a separate decision helper. Start one contact record
per attempt. Feed other active holders and stage connectivity to
`include_other` before `catch_facing`. Use the current collision state
when each attempt resolves. Line IDs alone do not establish adjacency.
See ft_80082E3C and ftcliffcommon in the local reference.

On ordinary CliffWait entry, store the wait counter for the current damage
bracket and retain longer existing protection. Advance animation only on
enabled updates. For an eligible input callback, use the fighter's actual
stick angles and prior secondary sample. Stop after an exit. Only drop and
timeout start the 30-update cooldown here. Snapshot these values separately
per fighter for corrections. See ftCo_CliffWait, ftCo_CliffAttack,
ftCo_CliffEscape, ftCo_CliffJump, ftCo_CliffClimb and Fighter_procUpdate.

The isolated tests cover both facings and the 100% boundary.
[Support cases](../tests/game/support.cpp) compose a drop, ordinary air
jump and directional dodge, then correct seven ticks across the landing.
The test uses point feet on a synthetic segment. Its release and jump
ticks, initial position and protection clock are fixture inputs. It also
checks floor crossings, lip misses and hitstun after losing support.
Confirm actual contact geometry, simultaneous claims, action timing and
grounded actionable intangibility with in-game captures.

## Hit resolution during a correction

Call `RuntimeAdapter::hit_modifier` at each identified native modifier before
passing its value to the next operation. Supply the scalar immediately before
and after that operation. Legacy removes the global rage and fresh bonuses.
Stale penalties and fighter-specific effects remain active. An unresolved
Legacy modifier must stop the binding. Vanilla returns the native result.
Resolve the move and queue against the restored driver. The adapter's input
history is restored after the event read, so modifier selection depends only
on immutable session rules. The feedback reader checks the requested frame
before collecting a new snapshot.

For ordinary airborne releases, supply the independently resolved knockback
in `air_release` and the matching pre-DI velocity. The four cardinal tags
keep their exact scalar behavior and require steering disabled. Choose
`AirLaunch::Axis::Directional` for a resolved vector, including an eligible
steered launch. The victim reaction supplies the final direction once.
Each unfrozen step recomputes its angle and subtracts 0.051 along it,
clearing both components when speed is strictly less than 0.051. See
the ordinary airborne x204 branch in fighter.c and ftCo_8008E5A4 in
ftCo_Damage.c. This uses host floating-point math. Cross-platform and
console equivalence need independent measurements.

Set `continue_launch` on later airborne ticks including hitlag. Replace
the launch component with `decayed_launch` when present. A final zero
clears it. Keep gravity and self-motion separate. Omit on exit, ground
contact, armor, overlapping hits, special launches or interruption.

The host tests cover both seats, corrected hit chains, stock isolation and
launch expiry. The Amsah test supplies floor contact one tick after release.
It checks DI, ASDI, tech lockout and corrections independently of actual
collision detection. Real attack bindings and floor timing still need traces.
