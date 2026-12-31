# Player options

Remapping, rumble, landing and buffer for each player, and the five shared movement rules. Legacy only.

**Simulation only.** It passes with scripted pads and Hero's own landing and buffer code. None of it has run in the game.

| Page | Settings | Standard |
|---|---|---|
| Controls | What A, B, X, Y, L, R, ZL and ZR each act as | Themselves |
| Assist | Manual landing, action buffer from 0 to 10, rumble | Automatic, 0, on |
| Rules, shared by both players | Jump-cancel grab and up smash, glide toss, teeter cancel, taunt cancel | Off |

| Control | Action |
|---|---|
| Up and down | Setting. Held, it scrolls, and faster with ZR or the GameCube Z |
| Left and right | Value |
| R and L | Next and previous page |
| X and Y | Reset the setting, reset the page |
| Hold GameCube Z or ZR and press A | Discard the current page's edits |
| B | Leave and save |

Each player has an own cursor. The scroll waits 24 frames, then moves every 6, or every 2 with Z. Those numbers are ours and
have not been compared with Legacy TE.

## Rules

- **Settings belong to a name**, such as a tag, and follow it to either port. A guest has no name, starts from the standard
  settings and saves nothing.
- **A damaged file** gives the standard settings and is not overwritten until the player changes something.
- **Discard** restores the last successful save for the selected page, or the initial values if the page has never been saved.
  Controls and Assist follow each tag through a seat change. Discarding Rules affects both players. A guest can return to the
  values kept in memory when they last left Options. Reconnecting with the buttons held does nothing until a fresh A press.
- **Storage that fails** keeps the edits in memory and displays a warning. Reopen Options and press B to retry.
  Each successful write updates that name's saved values even if another write fails.
- **Menus read the real buttons**, so no mapping can lock a player out.
- **An analog trigger goes where its click goes**, so an L that jumps no longer shields lightly.
- **Vanilla** never reads or writes the store, and its pads and descriptor are not touched.

## Host hook needed

| When | Call |
|---|---|
| Options open | `menu.open(store, {name, name}, descriptor.profile)`, then `menu.tick(pads.read(frame))` every menu frame until `Back` |
| Before a match | `menu.apply(descriptor)`. It fills `manual_l_cancel`, `action_buffer` and `cancel_switches`, and `RuntimeAdapter::start` does the rest, green and red flash included |
| Each local pad in a match, before it is packed | `pad = menu.remap(port, pad)` |
| The game asks for rumble | Pass it on if `menu.rumble(port)` |

The `OptionStore` belongs in the Legacy profile folder. Online each side applies its own player's settings, and both have to
agree on the rules page.

## Checks

```text
python tests/presentation/run.py
```

Still open, in the game: real controllers and rumble, the flash on a real landing, and a real restart.
