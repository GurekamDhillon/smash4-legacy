# The two outfits each fighter lacks

The game has eight whole outfits for 54 fighters and 16 for Little Mac. The plan wants ten. This makes the missing 108 from
the player's own dump, with the model, the model for eight players, all portraits and the stock icon of each.

**Not seen in the game.** The files are complete and were looked at as pictures. Nothing has loaded them yet.

```text
python tools/presentation/recolor.py --game "<game folder>" --update "<update folder>" --out private/review --sheet private/sheets
```

It needs NumPy, and Pillow for `--sheet`, a picture of the old and new outfits of each fighter. `--fighter fox` makes one.
`--all` also writes the game's own outfits, the Miis and `roster.json`, which is all that [the roster check](ROSTER.md) needs
besides a catalog. Everything it writes is made from the game. Keep it in `private/`. The repository only has the recipes.

## How it works

[recolors.json](../../tools/presentation/recolors.json) has two recipes for each fighter. Change one, make that fighter and look
at the sheet.

```json
{"from": 0, "turn": 120, "learn": [0, 2, 3, 4, 5, 6]}
```

| Key | Meaning |
|---|---|
| `from` | The costume it starts from, counted from 0 |
| `turn` | How far the colors go around the color wheel, in degrees |
| `learn` | The costumes to compare. What differs between them is clothing, and what they share, such as skin, stays. Leave out one that repaints everything, such as Dark Link. Empty means everything is clothing except `keep` |
| `keep` | Colors that stay, as degrees on the wheel. 0 is red, 30 to 60 is gold and most hair |
| `saturation`, `brightness` | Optional factors |

- The same recipe paints model, portraits and stock, so they match.
- Only colors change. Size, layout, transparency and mipmaps of a texture stay.
- Maps of the surface's shape and light ramps are recognized and left alone.
- Texture IDs have the costume slot in them. A new outfit gets IDs of its own in textures and models, so both can be on
  screen. The game's face animations have no textures or IDs, so they are copied.
- Weapons and other parts with a folder for each costume, such as the gun of Samus or the kart of Bowser Jr., are painted with
  the same recipe.
- Portraits get an ID that starts with `0x2A`, and the game's own start with `0x28`. Whether the menus care is not known.

## Voices

Seven fighters have more than one voice, or sounds of their own for some costumes. The game's program goes from the slot to the
voice, and a new outfit has to look like the costume its slot sounds like. The tool refuses a recipe that does not.

| Fighter | Which voice | So slots 8 and 9 are made from |
|---|---|---|
| Wii Fit Trainer, Robin, Cloud, Corrin | Even or odd slot | An even and an odd one |
| Bayonetta, Olimar | The first four, or all after them | Bayonetta's first look, and Alph |
| Bowser Jr. | A file for each of the first eight. Without one, that of slot 0 | Bowser Jr. himself |

Little Mac has 16 of his own. This was read from the program and has not been heard.

## Miis

A Mii has 32 to 35 suits, all with their own model, and one picture for all of them. The game's table gives a Mii one costume,
because its suits are chosen elsewhere. **Its ten outfits are the first ten
suits.** In the portraits and the stock the color turns by 36 degrees for each slot, so the ten can be told apart. The portrait
does not show the suit.

## Host hook needed

The game has to know that slots 8 and 9 exist. [TABLES.md](TABLES.md) has the table that says so, and makes one with ten for
everybody. [The overlay](OVERLAY.md) puts it all together for the host. On `Confirm`, [outfit selection](OUTFITS.md) already gives the ID of the
outfit.

## Checks

```text
python tests/presentation/test_recolor.py
```

It paints made-up textures in all four formats the fighters use and a made-up fighter with eight costumes. Run on Linux x64
only.

Still open, in the game: that the slots load, how the colors look under its light, effects that have their own colors, and
two players in the new outfits of one fighter.
