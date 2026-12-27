# Stage variants

The stage to play and its look, picked with one cursor that both controllers move. An alternate whose geometry is not
identical to the legal stage is never offered. Legacy only.

**Simulation only.** It passes with made-up stages and scripted pads. [Real stages](DUMP.md) have been exported and opened
in it, but not drawn or played.

The code is in [stages.h](../../game/presentation/stages.h) and the tests are in
[stages.cpp](../../tests/presentation/stages.cpp). It uses the same pad reader as [fighter select](OUTFITS.md).

## Use

```cpp
presentation::StageSelect select;
select.open(stages, Alternates::On, descriptor.rng_seed, descriptor.profile);

const auto event = select.tick(pads.read(frame));   // every menu frame, until Confirm or Back
const auto look = select.view();                    // draw this
if (event == Event::Confirm) load(select.pick());   // the host's own loader
```

| Event | What the host does |
|---|---|
| `Preview` | Draws `look.preview`. Without a stage it is the Random entry. Without a variant the look is picked at random on confirming |
| `Confirm` | Loads the stage and variant of `pick()` |
| `Back` | Returns to fighter select. Keep both screens, so the cursor and the picks stay |

| Control | Action |
|---|---|
| Left and right, on the D-pad or left stick | Stage, with Random after the last one |
| X and Y | Next and previous look |
| A | Confirm |
| Plus | Random stage at once |
| B | Back |

The same press from both controllers is one press. Two different ones in the same frame do nothing, so nobody confirms a
stage that the other just moved to.

## What is offered

`Alternates` is one setting for the screen, with the three choices Legacy TE has for Alternate Stages. **On** lets the
players pick a look, **Random** picks any one on confirming, and **Off** leaves the legal look only.

Each stage and each alternate is one of these:

| | Cursor | Random | By ID with `choose` |
|---|---|---|---|
| Enabled | Yes | Yes | Yes |
| Hidden | No | No | Yes |
| Disabled | No | No | No |

Random draws use eligible IDs in sorted order, first for the stage and then for its look when enabled.
The same seed, eligible IDs and sequence of draws agree across catalog orders. Browsing still follows the local menu.
Every stage is as
likely as another, however many looks it has. A random stage comes with its legal look unless the setting is Random.

## Identical geometry

`Geometry` has five parts: collision, ledges, spawns, camera and blast. Each is a list of named values with their 32 bits.
[The exporter](DUMP.md) writes them from the player's own dump, and `read_geometry` reads them back. **A value it leaves out is
a value nobody compares.**

`difference(legal, other)` compares every name, value, count and position, without tolerance, and names the first one that
differs. `open` leaves out an alternate with any difference or without a preview, and a stage whose own export lacks a part,
a spawn for each port or a blast boundary. A stage that transforms has four boundaries for each form. `refused()` says which
and why, such as `arena/alt1: blast left`.

The [release audit](../../tests/release/README.md) has files for collision, camera and blast. The exporter writes ledges and
spawns at the end of the collision file, so it covers them too.

## Host hook needed

At `1e98f08` the driver, host and launcher have none of these.

| The host knows that | It does |
|---|---|
| Both players confirmed, and stage select opens | `select.open(...)` the first time, then `select.tick(pads.read(frame))` every menu frame |
| `Confirm` | Loads the variant in the guest. Online its numbers go in `stage` and `alt_stage` of the session descriptor |
| The stage has loaded, before frame one | Reads the same values back from the guest. If `difference(legal, loaded)` is not empty, it loads the legal look and logs the answer |
| The next game of an online session | `select.open(...)` with that game's `rng_seed` |

It also supplies a `StageCatalog` over the private content, with the exports. Online both sides need the same setting, or
have to send the picked IDs.

## Checks

```text
python tests/presentation/run.py
```

The 12 stage cases change each of the 28 made-up values in six ways, one at a time, and require the alternate to be left out
and named. They also cover the settings, hidden and disabled entries, 4,000 random picks on two machines with the same seed,
the way back to fighter select, and Vanilla, which never reads the catalog. Run on Linux x64. For Windows it has only been
cross-compiled with MinGW, not run.

Still open, in the game: previews, spawns, ledge grabs, camera limits and knockouts on all four sides
for each variant next to its legal stage, and the way back to fighter select.
