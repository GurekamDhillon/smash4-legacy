# game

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
