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
```

- **Settings** are one file per tag in `options/`, and the shared rules another. **Tag outfits** are in `tags/`. The file names
  are the bytes of the tag as digits, so any tag is a safe name on every system.
- **A write is whole or not at all.** It goes to a second file that then takes the place of the first.
- **A damaged file** counts as none. **Storage that fails** keeps the game going, and `failed` says so.
- **Vanilla** makes no file and no folder.
- **The outfit list** comes from [recolor.py](RECOLORS.md) with `--all`. An outfit whose file is missing is passed over.

Positions are in the units of `mod/menus/layers/layout.json`. The grid is the one of the v9 design, with 58 fighters instead of 56.

## See it

```text
python tools/presentation/recolor.py --game "<game folder>" --update "<update folder>" --out private/full/review --all
python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/screen.png right,x a,a
```

Each word is one frame with both players' buttons, and `.` is no press. The picture has art from the game, so keep it private.

## For Seimy

These are proposals, all in `fighter_screen.h`. Three layers for player two do not exist yet: `panel-p2-empty`,
`cell-selected-p2` and `token-p2`. The screen names them, and `screen.py` draws plain blue boxes and lists them. Text uses whatever font `--font` names, because the fonts in the repository are web fonts. There is no random cell, since
the model has no random fighter, and no place for team glow yet.

## Host hook needed

- Call `menus.frame(pads)` and draw the sprites instead of the game's own screen.
- Stages and replays still need their own sources. This only has settings and outfits.

## Checks

```text
python tests/presentation/run.py
```

`host.cpp` covers a restart, tags such as `a/b` and `con`, damaged, missing and oversized files, a folder that cannot be written,
Vanilla, a missing second controller, both players on one fighter, and the grid. Run on Linux x64. For Windows it was only
compiled with MinGW.
