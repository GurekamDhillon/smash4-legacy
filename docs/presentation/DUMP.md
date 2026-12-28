# Stages and outfits from your own dump

Three read-only tools for an extracted Smash 4 (Wii U) game with its v304 update. They export the exact geometry of every
stage, check an alternate against its stage, and count the outfits each fighter has. Python 3.12, no packages.

**Read from real files, not from a running game.** All 110 stages of one USA v304 dump were read. Nothing here has been
compared with what the game does with them.

```text
python tools/presentation/stages.py --game "<game folder>" --update "<update folder>" --out private/review
python tools/presentation/stages.py --game "<game folder>" --update "<update folder>" --stage melee/BattleField_f --alternate <folder>
python tools/presentation/outfits.py --game "<game folder>" --update "<update folder>"
```

The folders are the ones with `code`, `content` and `meta` in them. What `--out` writes is made from the game. Keep it in
`private/`. Inside the repository the tool refuses any other place.

## Making an alternate

**Keep the stage's own level file, settings and moving parts, and change only how it looks.** No two stages of the game are
identical, so none of them can be an alternate of another as it is. That includes the Omega forms, which all differ from
Final Destination.

Put the changed files in a folder laid out like the stage's own, such as `model/<name>/model.nut`. The tool puts them over
the stage, as an update does, and says whether the result is still identical. `--details` names the first difference.

| Can change | Has to stay |
|---|---|
| Textures, models, lights, effects and sound | `param/*.lvd`: collision, ledges, spawns, camera, blast, and everything after it |
| Animation of anything players cannot touch | Bones and animation of every model that collision moves along with |
| | The other `param/*.bin` files, which hold the stage's settings |

## What is exported

`stages/<stage>/legal/{collision,camera,blast}.txt`, the layout of the [release audit](../../tests/release/README.md). Omega
forms are `<stage>-omega`. Each line is one value, its 32 bits and its name:

```text
c35c0000 blast 0 0 left
```

`collision.txt` also has ledges and spawns, so the audit covers them. `read_geometry` in
[stage_files.h](../../game/presentation/stage_files.h) reads the three files into the `Geometry` of [stage select](STAGES.md).

- A stage that transforms has several level files and a blast zone for each. The first number in a name says which. Every file
  with collision needs two spawns, a camera and a blast zone. Five stages also have files without collision, such as the enemies
  of Final Destination. Those are compared as they are.
- What moves collision, the settings and the sections after the blast zone are checksums. The tool does not know what each
  of their values means, only that they are the same.
- Object names and the editor's version are not compared.
- A level file has to be understood to the last byte. If it has something no stage of the game uses, it is refused.

Not compared: effects, sound, and hazards that the program itself places. Models are not compared either. The tool cannot see
that a new model fits the collision, or that its scenery hides the players.

## What the dump says

| | |
|---|---|
| Stages | 110: 56 normal and 54 Omega |
| With several level files | 18 |
| Without any ledge | 8 |
| Identical pairs | 0. The two Punch-Out stages share their level file, but not what moves or their settings |
| Fighters, without the three Miis | 55 |
| Whole outfits | 448. Eight for everyone, and 16 for Little Mac |
| Missing for ten each | 108, two for each of the other 54 |

An outfit is whole with a body, four portraits (`chr_00`, `chr_11`, `chr_12` and `chr_13`) and a stock icon (`stock_90`). The
[roster check](https://github.com/seiiimy/smash4-legacy/pull/4) has one portrait for each outfit so far. Miis are put
together from parts, so what ten outfits means for them is still to be decided.

## Checks

```text
python tests/presentation/test_dump.py
python tests/presentation/run.py
```

They build a made-up game with an index, both archives, an update package and level files in a temporary folder. Run on Linux
x64 only. The C++ part has been cross-compiled for Windows with MinGW, not run there.

The level file layout follows [lvd-rs](https://github.com/jam1garner/lvd-rs) (MIT), and the archives follow
[Sm4sh-Tools](https://github.com/Sammi-Husky/Sm4sh-Tools). No code of either is used.
