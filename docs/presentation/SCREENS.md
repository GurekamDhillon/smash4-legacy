# The other screens

Title, main menu, options, stage select, replays and results as lists of sprites, for both players. Fighter select is in
[HOST.md](HOST.md). Legacy only.

**Drawn outside the game.** The real menu code runs, with real outfits and stages, into a picture. No real renderer or
controller yet.

```cpp
ScreenInfo info;
info.stages = menus.stage_screen().offered();              // once stage select has been open
info.stage = ...                                            // names from read_names(stages.txt). See TABLES.md
info.fighter = [&](const std::string& id) { return fighters.name(id); };
for (const Sprite& s : other_screen(preview(menus), info)) draw(s);
```

It takes only [the snapshot](PREVIEW.md). `Picture` is a stage's preview, and layers have their group in front, such as
`stage-select/grid-plate`.

## Access

- **Focus is never color alone.** A mark and words say where a player is, on every screen.
- **Each player has an own side** on the options screen, with an own page and cursor. A star marks what is not the standard.
- **What is off the screen can be reached.** Lists and the stage grid follow the cursor.
- **A press that does nothing is explained,** such as a missing controller at the results. On fighter select
  `fighter_status(preview(menus))` says who still has to connect or press A, and when Start goes on.
- **No text lies on another one**, and all of it is inside the screen, whatever is pressed. Long tags have to shrink to fit.

## See it

```text
python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/options.png --from title a down down a
python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/stages.png --game "<game>" --update "<update>" .,right a,a plus
python tools/presentation/screen.py --outfits private/full/outfits.txt --out private/results.png --game "<game>" --update "<update>" .,right a,a plus a win2
```

`win1`, `win2` and `tie` end a game. The pictures have art from the game. Keep them private.

## For Seimy

The places are proposals. These layers do not exist yet, and `screen.py` draws plain boxes for them:

| Screen | Layers |
|---|---|
| Main | `practice-button`, `options-button`, `replays-button`, `cursor` |
| Options | `panel-p1`, `panel-p2`, `row-lit` |
| Stages | `vs-card-p2-empty`, `thumb-lit` |
| Replays | `panel`, `row-lit` |
| Results | `panel-p1`, `panel-p2` |

Some layers that exist are not used, because they say something the menus do not have: `title` with "2 MIN. / 40 STAGES",
`description-text`, the stage forms, the music and the tabs next to Random.

## Still open

- Real controllers, a real renderer and the linked game.

## Checks

```text
python tests/presentation/run.py
```

`screens.cpp` covers every screen, every option and value, 45 stages on two pages, 12 replays, all four results, and 16,000
random frames. Run on Linux x64. For Windows it was only compiled with MinGW.
