# Replay controls

Saves games, lists them and plays them back from the pads alone. Legacy only. **Simulation only**, with made-up games.

A recording has the build, the settings, both pads of every frame and a hash of the game at the end. The settings are the
host's own bytes for everything that has to be equal at the start, such as `mu_net::serialize` of the session descriptor.
Pads are stored as the eight bytes that already go over the network, so record the pad that the driver was given.

| In the replay list | Action |
|---|---|
| Up and down | Game, newest first |
| A | Play |
| X | Save the previous game, if autosave did not |
| B | Leave |

- **Autosave** saves each game as it ends. Without it the last game is kept until the next one ends.
- **One game is one file**, with the number after the highest one. An earlier file is never replaced. A failed save can be
  tried again.
- **A file that cannot be played stays in the list** and says why: `Missing`, `Corrupt` or `OtherBuild`. Each file has a
  checksum over all of it. It finds damage, not tampering.
- **Playback refuses** another build or other settings before the first frame. At the end `same_end` says whether the game
  got to the same place.
- **Vanilla** never touches the folder.

## Host hook needed

| When | Call |
|---|---|
| A Legacy session starts | `replays.open(store, revision, autosave, descriptor.profile)` |
| A game ends | `replays.finished({"", settings, pads, driver::hashes().memory})` |
| The replay list opens, and every menu frame | `replays.refresh()`, then `replays.tick(pads.read(frame))` |
| `Confirm` | Start the game with `replays.pick()->settings`, then `playback.start(*replays.pick(), revision, settings)` |
| Every frame of a replay | `driver::step(*playback.next())` until `done()`, then `playback.same_end(driver::hashes().memory)` |

The `ReplayStore` is a folder in the Legacy profile. It has to write a file completely or not at all, for example under
another name first. It also needs the start time, the saves and the content that the game began with to be the same.

Recordings are made from a real game, so keep them private.

Still open, in the game: a real match played back to the same end, after a restart too.
