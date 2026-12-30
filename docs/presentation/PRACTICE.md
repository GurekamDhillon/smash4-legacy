# Practice controls

Frame step, percent, shield, CPU tech, camera and displays on top of `gameplay::Training`. Offline and Legacy only.

**Simulation only.** It runs the real `Training` on a made-up driver. None of it has run in the game.

| Control | Action |
|---|---|
| Start | Freeze, and go on |
| ZR or the GameCube Z, frozen | One frame. Held, a frame in every four after a short wait |
| In the menu, up and down | Row |
| Left and right | Value |
| L and R, on a percent | Ten less or more |
| B | Leave the menu |

The menu has percent and endless shield for each port, the CPU's tech choice, a camera lock, and eight displays: status,
inputs, hitboxes, collision, ledges, camera limits, trails and frame rate.

- **A step is one frame**, with everything else that is held. The game never sees that Start or that Z.
- **A competitive or Vanilla session** cannot open practice. Opening one, or `close()`, turns off everything that was on.
- **Saved positions.** `Training` replays pads alone. After a changed percent or shield it could not get back to the same
  position and would lose the session. So `save` returns false until the drill restarts or an earlier slot is loaded.

## Host hook needed

| Needed | Call |
|---|---|
| Practice starts | `practice.open(training, host, competitive, descriptor.profile)` after `Training::start` |
| Every display frame | `practice.frame(pads, tech_now)` in place of `Training::step`. `Frozen` means show the last picture again |
| Draw the menu | Include `game/presentation/practice_screen.h` and draw `presentation::practice_screen(practice)` only when the practice menu is visible. It uses the normal 1456 by 819 menu coordinates and returns no sprites for closed controls. |
| The menu is open | `practice.tick(menu_pads.read(pads))` instead |
| The match or session ends | `practice.close()` |

`PracticeHost` has the four things only the guest or the renderer can do: `percent`, `endless_shield`, `lock_camera` and `show`.

**For Hero:** if `Training` kept percent and shield changes on its tape next to the pads, saving would work after them too.

Still open, in the game: every row of the menu, and that a frame step moves exactly one game frame.

### Controller changes during a drill

A disconnected slot contributes a neutral pad. After a disconnect or
controller type change, the incoming Start and Z buttons are ignored
until individually released. This prevents an accidental resume or
repeated slow steps. The first frame of a new drill still accepts Start.
A replacement of the same controller type without a disconnected sample
cannot be distinguished from continuous play by this interface.

The practice suite uses a synthetic driver and the real Training model.
It covers both ports, 32 held frames on reconnect, fresh step and resume,
14 focused rows, percent adjustment, CPU tech and layout bounds. Physical
controllers and in-game overlay integration remain unverified.
