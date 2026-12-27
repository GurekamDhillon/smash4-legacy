# The Legacy overlay

A layer to lay over the game's update, so that a Legacy session has ten costumes for each fighter. **For Legacy only. Vanilla
never sees it,** and the update itself is not changed. Hero mounts it.

**Checked file by file, not in the game.** Nothing has started with it yet.

```text
python tools/presentation/overlay.py --game "<game folder>" --update "<update folder>" --out private/overlay
```

It makes the new outfits itself from [the recipes](RECOLORS.md). It needs NumPy, takes some minutes, and the result is made from
the game: keep it in `private/`. `--out` has to be a new folder. The same input gives the same files. Use
Python 3.12: a Python with another zlib compresses differently, and the tool stops.

## For the host

- **Mount `private/overlay/content/patch` over the update's `content/patch`.** A file in it takes the place of the one with the
  same name. Everything else comes from the update and the base as before.
- **Mount all of it or nothing.** The four indexes, the list of patched files and the packages only fit together.
- **`overlay.json` is written last.** Without it the layer is not finished. `over` has the SHA-256 of each file of the update that
  it replaces, so the host can see that it was made for this update. `files` has the size and SHA-256 of each file in it.
- **Both players need the same overlay.** Its files are part of the game's content.

| In it | What is new |
|---|---|
| `resource`, and one each for `us_en`, `us_fr` and `us_sp` | Rows for the files of the new costumes, at their place in the order |
| `patchlist` | The new packages |
| `data/fighter/<fighter>/model/body/c08/packed`, `c09`, and `l08` and `l09` where the fighter has them | The two outfits |
| `data/fighter/roy/model/body/c08/packed` | The game has a ninth body for Roy that no costume uses. The new one takes its place |
| `packed` of weapons and other parts that have a folder for each costume, such as the gun of Samus | Folders 8 and 9 |
| `packed` of the portraits, stock icons and names | The pictures of the two outfits |
| `packed` of `param`, once for each region | [The costume table](TABLES.md) with ten slots |

## The index

`resource` is a list of rows and their names, compressed. Nothing in it is a checksum of the content.

- **Rows** are sorted by their bytes, folders with their slash. Each has the place in its package, the stored and the full size.
- **0x400** marks a folder that is one package, or a file outside any. **0x800** means that a region may have its own copy, and
  that the main one counts if it has not. A new row has the flags of the costume it was made from.
- **Names** lie in pieces of 0x2000 bytes that no name crosses. New ones are in pieces of their own at the end.
- **Packages** start folders and files at multiples of 128 bytes, at least 64 apart. Files from 1024 bytes on are compressed if
  that makes them smaller. A folder's row has the size of what is in it.

This was read from the game's own files. What speaks for it: all four indexes and the patch list come out byte for byte as they
were when nothing is added, and so does every package that gets something new, which the tool checks before it adds anything.

## Checks

```text
python tests/presentation/test_overlay.py
```

It builds a made-up game with one region that has packages of its own, and compares every file, row and package with ones it makes
by hand. Run on Linux x64 only.

Still open, in the game: that it starts, that slots 8 and 9 load on both ports, [the voices](RECOLORS.md), parts that only some
costumes have, such as the hair of Bayonetta, and what a save file does with them.

If a body does not load, the game's program takes the first costume instead. So a new outfit that shows up as the standard one
was not found.
