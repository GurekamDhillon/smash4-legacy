# Menu flow

`Menus` joins every screen in this folder into one way from the title to a game and back. Legacy only.

**Simulation only.** It is played by scripted controllers from end to end. Nothing is drawn, and none of it has run in the game.

```text
Title ── Main ─┬─ Fighters ── Stages ── Play ── Results ─┬─ Fighters
               ├─ (practice)  the same, without results  └─ Play, in friendlies
               ├─ Options
               └─ Replays ── Play ── Replays
```

- **B** goes back one step from every screen. In fighter select it first takes back that player's pick.
- **Start** leaves fighter select when both players have confirmed. In practice, everyone who holds a controller is enough.
- **Fighters, stage, look and cursor stay** on the way back and after a game.
- **A button held across a change of screen** does nothing until it is pressed again.
- **A competitive session** does not offer practice, and friendly settings do not apply.
- **Vanilla** opens nothing, reads nothing and answers nothing.

## Host hook needed

```cpp
Menus menus;
menus.open({fighters, stages, options, replays}, setup);

const Go go = menus.frame(pads);              // every menu frame, not during a game
draw(preview(menus));                         // example renderer. See PREVIEW.md
if (go == Go::Game) start(menus.game());      // also Go::Practice and Go::Replay

menus.ended(outcome, pads, recording);        // once, when it is over. Follow its answer the same way
```

The player panels reflect the controllers present on each menu frame and at the end of play.
`game()` keeps the players and stage confirmed at launch through the results screen. A rematch
uses the same picks with the next stage. Edits made during play apply at the next fighter selection.

`fighters()`, `stage_screen()`, `options()`, `replays()` and `after_game()` give the single screens. Their own documents have the
calls that only the host can trigger, such as a new tag or a team.

`match_settings()` has both players' buttons, buffer, landing and rumble for the game that starts, and stays the same until its
results are left. [OPTIONS.md](OPTIONS.md#host-hook-needed) has the few lines that use it.

[HOST.md](HOST.md) has the settings, tags and outfits on disk, and fighter select drawn for both players.

[caller.h](../../tests/presentation/caller.h) is a complete small host with this loop, and
[session.cpp](../../tests/presentation/session.cpp) has the exact order of screens it goes through.

## Layers

The v9 layers are not approved yet, so nothing is tied to them. This is how they would fit `mod/menus/layers/layout.json`:

| Place | Group | From the model |
|---|---|---|
| Main | `main-menu` | `focus()` is the lit button. There are layers for Smash and Online, but none for practice, options or replays |
| Fighters | `character-select` | `focus` lights `cell-selected-p1`, `preview.portrait` goes into `panel-p1-empty`, `plugged` false shows `slot-none-p2` |
| Stages | `stage-select` | `preview` goes into `preview-frame-empty-name`, or `preview-frame-random` without a stage |

Fighter select is laid out for two players in [fighter_screen.h](../../game/presentation/fighter_screen.h). Player two's
`panel-p2-empty`, `cell-selected-p2` and `token-p2` are still to be drawn. So are the
team marks and glows. [SCREENS.md](SCREENS.md) has the other screens, and the layers they still need.

## Checks

```text
python tests/presentation/run.py
```

Still open, in the game: the whole way by controller, with focus and cancel on every screen.
