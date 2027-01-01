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
  Each successful write updates that name's saved values even if another write fails, and a retry writes only what is missing.
- **The warning says whose edits wait**: `P1`, `P2`, `rules` for the shared page, or `another tag` for one that no seat holds.
  It follows the tag to the other seat, and goes when the edits are saved, discarded or set back. It never shows a tag.
- **Menus read the real buttons**, so no mapping can lock a player out.
- **An analog trigger goes where its click goes**, so an L that jumps no longer shields lightly.
- **Vanilla** never reads or writes the store, and its pads and descriptor are not touched.

## Host hook needed

| When | Call |
|---|---|
| Options open | `menu.open(store, {name, name}, descriptor.profile)`, then `menu.tick(pads.read(frame))` every menu frame until `Back` |
| A match starts | Take the settings once, as below |

With `Menus`, `frame` and `ended` say when a match starts, a rematch included. Take `match_settings()` then and use nothing else
until the next one:

```cpp
std::optional<MatchSettings> settings;                      // for as long as the match runs

// Go::Game, Go::Practice or Go::Replay
settings = menus.match_settings();
if (settings) settings->apply(descriptor);                  // landing, buffer and rules, before the handshake

// Each local pad, once, before it is packed or sent. Without settings it stays as it is
if (settings) pad = settings->remap(port, pad);

// The game asks for rumble
if (pad.kind != os::PadKind::None && (!settings || settings->players[port].rumble)) rumble(port);
```

| In `MatchSettings` | |
|---|---|
| `players[port].tag` | Whose settings they are. Empty for a guest. Keep it on this machine |
| `players[port].buttons` | What each of `remappable` acts as |
| `players[port].buffer`, `manual_landing`, `rumble` | As on the Assist page |
| `cancel_switches` | The shared rules, as in the descriptor |

- **It is a value.** Edits, tag changes and failed saves after the start do not reach a match or its rematches. The next fighter
  selection picks them up.
- **Edits that are not saved yet count**, so both play with what the options showed them.
- **No settings** means the stock path: Vanilla, or a replay, whose pads were mapped before they were recorded.
- **A controller that is gone** gives an empty pad, whatever its last report held, and its player keeps the settings for when it
  is back. Holding back a button that is still down at that moment is up to the host's input provider.
- **Before opening a new session**, call `menus.options().save()` if `save_failed()`. Opening starts from the files again.

[caller.h](../../tests/presentation/caller.h) is this in a complete small host. `OptionsMenu::snapshot()` gives the same for the
settings as they are now, and its `apply`, `remap` and `rumble` still work.

The `OptionStore` belongs in the Legacy profile folder. Online each side applies its own player's settings, and both have to
agree on the rules page.

## Checks

```text
python tests/presentation/run.py
```

`settings.cpp` plays both seats by synthetic pads on a temporary folder: a controller lost while editing and in a match, a
rematch, save, reopen, discard, reset, a file that cannot be written, and Vanilla. In one case only the second tag's write
fails, the tags change seats, and player two is lost and comes back.

Still open, in the game: real controllers and rumble, the flash on a real landing, and a real restart.
