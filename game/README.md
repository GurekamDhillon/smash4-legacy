# game

The [runtime adapter](RUNTIME.md) combines these helpers with per-player
fighter events, stock input bypass and driver checkpoints. The linked test
uses the project's synthetic guest. Retail fighter bindings remain open.

These are offline controls and practice helpers for the two-player driver.
Each simulation owns a Controls value. Push the actual pads once per tick.
Use the live pad for sticks, holds and releases. Consume a button edge with
take only when the fighter can perform the action. Its age is zero on the
press frame. The optional window accepts ages up to ten and defaults to zero.
Include the whole value when saving simulation state.

The five cancel switches are independent and default off. Dash attack into
up smash uses the first two state ticks. The pivot, reverse jump and special
turn helpers depend on calibrated stick edges and eligibility from the
fighter. Their windows and feel still require playtesting.

Training owns the offline driver for its lifetime. Give it an isolated save
folder and immutable inputs. Save slots last until a new session starts.
Recent loads use a checkpoint. Older loads restart and replay their input
tape, then check frame, swaps and all four driver hashes before resuming.
Storage and worst-case reload time grow with the length of the drill.
The CPU takes a tech opportunity signal from the caller. The tint enum is
for the eventual HUD. Neither helper discovers fighter state from an image.
Keep online sessions, audio devices and external saves outside this runner.

Run training_contract against the generated driver fixture to exercise these
interfaces. Fighter integration, timing comparisons and playtest remain open.

## Private parameter import

Use tools/melee_stats.py to produce the ignored private/stats.json from a
local reference. Run the following from the root with a fresh output path.

```text
python game/prepare.py private/stats.json private/parameters.txt
build/driver-fixture/out/parameter_contract.exe private/parameters.txt
```

The bridge checks exactly 23 rows using the extractor's own field names.
The seven section 9 rules must match. Binary32 words pass to the native
reader as decimal integers, preserving fractional values. A failed import
leaves the old table in place. Keep the generated text and JSON private.
Neither belongs in a patch. The automated suite uses synthetic numbers.

parameters.h covers scalar launch and dodge rules, ordinary unmodified
ground takeoff and default automatic half landing lag. [Landing profiles](L-CANCEL.md)
cover the optional manual setting. [Defense](DEFENSE.md) describes how the
separate crouch, shift and DI helpers should connect. The takeoff calculation uses
the unit multiplier case of ftCo_Jump.c in reference revision d8afcc7f2.
It preserves the current horizontal velocity before adding the stick term
and applying the speed limit. Fractional lag stays fractional until the
game's action boundary. Damage, directional influence, terrain, move windows
and per-fighter exceptions need their own comparisons.
