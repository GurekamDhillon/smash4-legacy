# Friendlies

What follows a game: the results, another game or fighter select. Legacy only. **Simulation only**, with made-up results.

| Rotation | The next game |
|---|---|
| Off | None. The results lead to fighter select |
| Same | The same stage and look |
| Random | Draw from the pool sorted by stage ID and then variant ID, using the seed |
| RoundRobin | The next one of the pool, around the end |

These are the four choices Legacy TE has for Endless Friendlies. With two controllers it is the stage that rotates. Players
taking turns would need more than two.

- **On the results**, A goes on and B goes to fighter select, from either controller.
- **With skip**, the next game starts at once. Holding B as a game ends leaves instead.
- **A tie** is a game like any other: it is counted and the rotation moves on. A game that was called off is not counted.
- **A missing controller** stops at the results, also with skip. A new game needs both. Leaving does not.
- **In competition** no rotation or skip applies. The settings are only read, so they are still there afterwards.
- **Vanilla** does nothing here.

## Host hook needed

| When | Call |
|---|---|
| The first game starts | `games.open(pool, select.pick(), settings, seed, competitive, descriptor.profile)` |
| A game ends | `games.finished(outcome, pads.read(frame))`, once |
| Every menu frame on the results | `games.tick(pads.read(frame))` |

Both answer with what to do: `Results`, `Game` on `games.stage()`, `Select`, or `None`. The host decides what competitive means.
Outfits and fighters stay as fighter select has them.

Still open, in the game: long real runs, skipping the real results screen, and pulling a controller during a game.
