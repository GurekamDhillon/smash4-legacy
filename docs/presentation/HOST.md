# Menus on real files

What `Menus` needs from the host, on disk, and fighter select for both players. Legacy only.

**Runs outside the game.** Real outfits, settings that survive a restart and both players, from the real menu code, drawn to a
picture. The game itself does not call any of it yet.

| File | What it holds |
|---|---|
| [host_files.h](../../game/presentation/host_files.h) | `FileOptions` and `FileCatalog`: settings, tag outfits and the outfit list |
| [fighter_screen.h](../../game/presentation/fighter_screen.h) | `fighter_screen`: every layer, portrait, stock and text with its place |
| [screen.py](../../tools/presentation/screen.py) | Plays presses on the menus and draws the result |

## Use

```cpp
FileCatalog fighters(content / "outfits.txt", profile);     // profile is the Legacy one, private/launcher/legacy
FileOptions options(profile);
Menus menus;
menus.open({fighters, stages, options, replays}, setup);

for (const Sprite& s : fighter_screen(menus.fighters(), list, name)) draw(s);   // list = fighters.fighters(), once
if (menus.place() == Place::Fighters) draw(fighter_status(preview(menus)));      // who is not ready yet, from screens.h
```

- **Settings** are one file per tag in `options/`, and the shared rules another. **Tag outfits** are in `tags/`. The file names
  are the bytes of the tag as digits, so any tag is a safe name on every system.
- **Saving** stages a file in an exclusively created `.new` directory before replacing the existing file. A stale directory blocks saves to that file until cleared. Close all writers and inspect it before recovering.
- **A damaged file** counts as none. **Storage that fails** keeps the game going, and `failed` says so. The outfits hold for the
  session and wait. Every later save tries them again, and so does `retry()`. Options do the same with `save()`.
- **Vanilla** makes no file and no folder.
- **The outfit list** comes from [recolor.py](RECOLORS.md) with `--all` and `--out private/full/review`. Keep the list beside `review/`. Fighter and slot IDs allow ASCII letters, digits, underscores and dashes. Missing files are skipped. Reopen the screen if its selected outfit changes on disk and the sprite list comes back empty.
- **Keep profiles private.** The names on disk are reversible. Pass a dedicated Legacy folder under `private/` or outside the checkout. Use single-line preview tags without tabs.

Positions are in the units of `mod/menus/layers/layout.json`. The grid is the one of the v9 design, with 58 fighters instead of 56.

## See it

```text
python tools/presentation/recolor.py --game "<game folder>" --update "<update folder>" --out private/full/review --all
python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/screen.png right,x a,a
```

Each word is one frame with both players' buttons, and `.` is no press. The picture has art from the game, so keep it private.

## For Seimy

These are proposals, all in `fighter_screen.h`. Three layers for player two do not exist yet: `panel-p2-empty`,
`cell-selected-p2` and `token-p2`. A player in a team also asks for `team-red`, `team-blue` or `team-green` on the panel, and
with glow for `glow-red`, `glow-blue` or `glow-green` behind it. `missing_layers` lists what a screen asks for and does not get.
Draw nothing in their place. Only `screen.py` marks them with plain boxes.

Text uses whatever font `--font` names, because the fonts in the repository are web fonts. There is no random cell, since the
model has no random fighter.

## Host hook needed

- Call `menus.frame(pads)` and draw from [the snapshot](PREVIEW.md) or the sprites instead of the game's own screen.
- Stages and replays still need their own sources. This only has settings and outfits.

## Checks

```text
python tests/presentation/run.py
```

`host.cpp` covers a restart, a disk that comes back, tags such as `a/b` and `con`, damaged, missing and oversized files, a folder that cannot be written,
Vanilla, a missing second controller, both players on one fighter, and the grid. Run on Linux x64. For Windows it was only
compiled with MinGW.
