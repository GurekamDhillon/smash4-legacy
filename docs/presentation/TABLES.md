# Costume slots and names

Where the game keeps the number of costumes of each fighter, and the names of its stages. Python 3.12 with NumPy.

**Read from real files, not tried in the game.** One USA v304 dump. No game has started with the new table yet.

```text
python tools/presentation/tables.py --game "<game folder>" --update "<update folder>" --out private/tables
```

| Written | For |
|---|---|
| `stages.txt` | `read_names` in [host_files.h](../../game/presentation/host_files.h), and with it `ScreenInfo::stage` |
| `param/ui/ui_character_db.bin` | The game, in a Legacy session. **Never in Vanilla** |

Both are made from the game. Keep them in `private/`.

## Costume slots

`param/ui/ui_character_db.bin` has 82 rows of 53 values. Rows 1 to 58 are the fighters. In each, counted from 0:

| Column | Meaning |
|---|---|
| 0 | The fighter's number |
| 7 | **How many costumes it has.** 16 for Little Mac, 1 for a Mii, 8 for everybody else |
| 21 to 36 | Which announcer or sound name each of up to 16 slots has |
| 37 to 52 | Which name each slot shows, such as Larry for the second Bowser Jr. |

**So the game has room for 16 slots for everyone.** The tool sets ten for the 54 fighters with new outfits. A new slot takes both
names from the costume it was made from. The file keeps its size, and 270 bytes change.

What the columns mean is our reading. These things speak for it, and the tool checks the first two every time:

- The number is the number of whole outfits in the files, for all 55 fighters.
- Each slot's name exists in the game's texts. Bowser Jr. has eight, Olimar and Alph four each, and Villager and Wii Fit Trainer take turns.
- Another column puts the fighters in the order of the real select screen.

The copies of the table for English, French and Spanish are the same as the main one. A game may read any of them, so all have
to be replaced.

## Names

`ui/message/melee.msbt` has the names. `MmelStageN_<stage>` uses the same ID as the stage's folder, and
`MmelCharaN_<number>_<fighter>` the number from the table. Three stages have another label than their folder: Temple, Big Battlefield and the
second Boxing Ring. All 56 have a name.

## Host hook needed

The new outfits load in a match when the Legacy session, and only that one, sees:

1. This table in place of all four copies.
2. The files of slots 8 and 9 under the paths they would have in the update, such as `fighter/fox/model/body/c08/`.
3. An index, the update's `resource` file, that lists them. The game finds every file through it. Nothing here writes one yet.

## Checks

```text
python tests/presentation/test_tables.py
```

It uses a made-up table and made-up texts. Run on Linux x64 only.

Still open, in the game: that it starts with ten slots, that slots 8 and 9 load, and whether anything else, such as a save file,
expects eight.
