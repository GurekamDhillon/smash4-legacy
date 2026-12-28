"""Repeatable inputs for the movement and move timing comparisons in section 10.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from dataclasses import dataclass
import re

BUTTONS = "a b x y l r zl zr plus minus home up down left right sl sr".split()


def require(ok, message):
    if not ok:
        raise ValueError(message)


def integer(x, lo, hi):
    return type(x) is int and lo <= x <= hi


def identifier(x):
    return isinstance(x, str) and re.fullmatch(r"[A-Za-z0-9_-]{1,48}", x) is not None


def press(t, buttons="none", x=0, y=0, cx=0, cy=0, lt=0, rt=0, player=1):
    return [t, player, buttons, x, y, cx, cy, lt, rt]


def encode(changes, frames):
    """Produce script text, driver::Script::id and the held pad values on every tick."""
    rows = [press(0), press(0, player=2)] + changes
    text = ["s4 input script 1"]
    code = 0xCBF29CE484222325
    by_tick = {}
    prev = (-1, 0)
    for row in rows:
        require(isinstance(row, list) and len(row) == 9, "expected nine fields in a change")
        tick, port, buttons, *analog = row
        require(integer(tick, 0, frames - 1) and integer(port, 1, 2) and prev < (tick, port),
                "changes must follow neutral tick 0, ordered by frame then port")
        prev = tick, port
        require(all(integer(n, -100 if i < 4 else 0, 100) for i, n in enumerate(analog)), "analog range")
        require(isinstance(buttons, str), "button list")
        names = [] if buttons == "none" else buttons.split("+")
        require(len(names) == len(set(names)) and all(b in BUTTONS and b not in ("plus", "home") for b in names),
                "invalid, repeated or system button")
        mask = sum(1 << BUTTONS.index(b) for b in names)
        kind = 3 if port == 1 else 2
        text.append(" ".join(map(str, [tick, port, "gamecube" if port == 1 else "pro", buttons, *analog])))
        by_tick[tick, port] = [mask, *analog]
        for n in [tick, port, kind, mask, *analog]:
            for shift in range(0, 64, 8):
                code = ((code ^ ((n >> shift) & 255)) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    pads = {}
    held = []
    for t in range(frames):
        for port in (1, 2):
            if (t, port) in by_tick:
                pads[port] = by_tick[t, port]
        held.append(pads[1] + pads[2])
    require(any(any(p) for p in held), "script has no input")
    return "\n".join(text) + "\n", f"{code:016x}", held


@dataclass
class Case:
    name: str
    changes: list
    events: tuple
    source: str = "movement"
    damage: int = 0
    setup: str = "standing"


def movements(timing, *, mirror_dash=False):
    """Request actions only. The captures must show that the requests actually succeeded."""
    require(isinstance(timing, dict) and set(timing) == {"jump", "descent", "attack", "run", "turn"},
            "expected jump, descent, attack, run and turn timing")
    j, fall, attack, run, turn = (timing[k] for k in ("jump", "descent", "attack", "run", "turn"))
    require(integer(j, 1, 20) and integer(fall, 4, 180) and integer(attack, j + 2, 180)
            and integer(run, 8, 180) and integer(turn, 2, run - 2), "timing out of range")
    p = press
    start = 5
    air = start + j
    hop = [p(start, "x"), p(start + 1)]
    full = [p(start, "x"), p(air + 1)]
    dash = [p(start, x=100)]
    turning = dash + [p(start + turn, x=-100)]
    yield Case("dash-run-stop", dash + [p(start + run + 20)], ("dash", "run", "stop"),
               setup="standing-right" if mirror_dash else "standing")
    if mirror_dash:
        yield Case("dash-run-stop-left", [p(start, x=-100), p(start + run + 20)],
                   ("dash", "run", "stop"), setup="standing-left")
    yield Case("short-hop", hop, ("short-hop", "land"))
    yield Case("full-hop", full, ("full-hop", "land"))
    yield Case("double-jump", full + [p(air + 4, "x"), p(air + 5)], ("full-hop", "air-jump", "land"))
    for side, x in (("left", -80), ("right", 80)):
        yield Case("wavedash-" + side, [p(start, "x"), p(air, "r", x, -60, rt=100), p(air + 1)],
                   ("jump", "air-dodge", "slide-" + side))
    yield Case("fall", full, ("fall", "land"))
    yield Case("fast-fall", full + [p(air + fall, y=-100), p(air + fall + 1)], ("fast-fall", "land"))
    hit = [p(start, "a", player=2), p(start + 1, player=2)]
    for damage in (0, 50, 100):
        yield Case(f"launch-{damage}", hit, ("hit", "launch"), damage=damage, setup="fixed-hit")
    for name, x, y in (("neutral", 0, 0), ("forward", 100, 0), ("back", -100, 0),
                       ("up", 0, 100), ("down", 0, -100)):
        yield Case("land-" + name, full + [p(start + attack, "a", x, y), p(start + attack + 1)],
                   ("air-" + name, "landing-lag", "actionable"))
    yield Case("dash-dance", turning + [p(start + 2 * turn, x=100), p(start + 3 * turn)],
               ("dash", "reverse-dash", "dash"))
    yield Case("waveland", full + [p(air + fall, "r", 80, -60, rt=100), p(air + fall + 1)],
               ("fall", "air-dodge", "slide-right"))
    run_at = start + run
    yield Case("run-jump", dash + [p(run_at, "x"), p(run_at + j + 1)], ("run", "jump", "land"))
    # These five use an approved design trace. The unmodified reference does
    # not implement every requested technique.
    yield Case("perfect-pivot", turning + [p(start + turn + 1)], ("dash", "perfect-pivot"), "tech")
    yield Case("rar", dash + [p(run_at, x=-100), p(run_at + 1, "x", -100),
                              p(run_at + j + 2, cx=100), p(run_at + j + 3)],
               ("run", "reverse-jump", "air-back"), "tech")
    yield Case("b-reverse", dash + [p(run_at, "b"), p(run_at + 1, x=-100), p(run_at + 2)],
               ("special", "b-reverse"), "tech")
    yield Case("wavebounce", dash + [p(run_at - 1, x=-100), p(run_at, "b"),
                                     p(run_at + 1, x=100), p(run_at + 2)],
               ("special", "wavebounce"), "tech")
    yield Case("dacus", dash + [p(run_at, "a", x=100), p(run_at + 1, cy=100), p(run_at + 2)],
               ("dash-attack", "up-smash"), "tech")


def cases(fighter, *, mirror_dash=False):
    require(isinstance(fighter, dict) and set(fighter) == {"timing", "moves"}, "fighter plan")
    yield from movements(fighter["timing"], mirror_dash=mirror_dash)
    moves = fighter["moves"]
    require(isinstance(moves, dict) and moves and all(identifier(m) for m in moves), "move inventory")
    require(len({m.lower() for m in moves}) == len(moves), "move filename collision")
    for move, spec in sorted(moves.items()):
        require(isinstance(spec, dict) and set(spec) == {"setup", "changes"} and identifier(spec["setup"]) and
                isinstance(spec["changes"], list) and spec["changes"], "move script")
        yield Case("move-" + move, spec["changes"], (move,), "moves", setup=spec["setup"])
