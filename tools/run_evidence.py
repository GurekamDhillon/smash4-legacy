"""What the files of a run prove, and where two runs part ways. Used by card_check.py, and alone:

    python tools/run_evidence.py private/card-check-a private/card-check-b                 # the same route: all must agree
    python tools/run_evidence.py private/card-check-a private/card-check-b --until 3190    # routes that part at frame 3190
    python tools/run_evidence.py private/card-check-a --rematch                            # what its pictures say about the second match
    python tools/run_evidence.py private/card-check-a --rematch-result                     # and about the end of it

Reads frames.txt, screens.txt, times.txt and pictures/ of each folder. Prints numbers and names, never pictures.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from pathlib import Path
import re
import struct
import sys

FIELDS = ("pictures", "memory", "threads", "drawn", "heard")
HEADER = ("revision", "build", "platform", "start_memory", "script", "start_time", "from", "frames", "system_functions_missing")
SAME_ROUTE = ("platform", "start_memory", "script", "start_time", "from", "frames", "system_functions_missing")
SAME_BUILD = ("revision", "build")
SCREENS = "frame swaps tv tv_lit_per_1000 tv_changed gamepad gamepad_lit_per_1000 gamepad_changed"
STATES = ("old", "new", "empty", "unknown")
BLACK = 5                                                      # of 1000: the program calls less than this black


class Log:
    """frames.txt. `problems` is empty only for a whole, clean one."""

    def __init__(self, path):
        self.header, self.rows, self.problems = {}, {}, []
        try:
            lines = Path(path).read_text(encoding="utf8").splitlines()
        except (OSError, UnicodeError):
            self.problems.append("no frames.txt")
            return
        if not lines or lines[0] != "s4 frame log 1":
            self.problems.append("not a frame log")
            return
        names = lines.index("frame " + " ".join(FIELDS)) if "frame " + " ".join(FIELDS) in lines else None
        if names is None:
            self.problems.append("no line with the names of its columns")
            return
        for line in lines[1:names]:
            key, _, value = line.partition(" ")
            if key not in HEADER or not value.strip():
                self.problems.append("unknown or empty header field")
            elif key in ("start_memory", "script") and not re.fullmatch(r"[0-9A-F]{16}", value):
                self.problems.append(f"invalid {key}")
            elif key in ("from", "frames", "start_time", "system_functions_missing") and not re.fullmatch(r"[0-9]{1,20}", value):
                self.problems.append(f"invalid {key}")
            if key in self.header:
                self.problems.append(f"{key} is there twice")
            self.header[key] = value
        missing = [k for k in HEADER if k not in self.header]
        if missing:
            self.problems.append("the header lacks " + ", ".join(missing))
        ended = restored = False
        for number, line in enumerate(lines[names + 1:], names + 2):
            if ended:
                self.problems.append(f"line {number}: something after the end")
                break
            if line == "complete":
                ended = True
                continue
            if restored:
                self.problems.append("expected complete after restores")
                break
            if re.fullmatch(r"restores [0-9]{1,20} different [0-9]{1,20}", line):
                restored = True
                if not line.endswith(" different 0"):
                    self.problems.append(line)
                continue
            if not re.fullmatch(r"[0-9]{1,20} [0-9]{1,10}( [0-9A-F]{16}){4}", line):
                self.problems.append(f"line {number} is not a frame: {line[:60]}")
                break
            frame, *values = line.split()
            if int(frame) in self.rows:
                self.problems.append(f"frame {frame} is there twice")
                break
            if self.rows and int(frame) != self.last + 1:
                self.problems.append(f"frame {frame} comes after {self.last}")
                break
            self.rows[int(frame)] = values
            self.last = int(frame)
        if not ended:
            self.problems.append("it does not say complete" + (f": it ends at frame {self.last}" if self.rows else ""))
        try:
            first, end = int(self.header["from"]), int(self.header["frames"])
            if not self.rows or min(self.rows) != first or self.last != end - 1:
                self.problems.append(f"it should have frames {first} to {end - 1} and has " + (f"{min(self.rows)} to {self.last}" if self.rows else "none"))
        except (KeyError, ValueError):
            pass


def compare_logs(a, b, whole=True, until=None):
    """Returns (good, lines, first frame that differs). whole: the same route from start to end. Otherwise only what both have."""
    out, good = [], True
    for name, log in (("this run", a), ("the reference", b)):
        for p in log.problems:
            out.append(f"{name}: {p}")
            good = False
    for key in SAME_ROUTE:
        if not whole and key in ("script", "frames"):
            continue
        if a.header.get(key) != b.header.get(key):
            out.append(f"another {key}: {a.header.get(key)} and {b.header.get(key)}")
            good = False
    for key in SAME_BUILD:
        if a.header.get(key) != b.header.get(key):
            out.append(f"note: another {key}: {a.header.get(key)} and {b.header.get(key)}")
    shared = [f for f in a.rows if f in b.rows and (until is None or f < until)]
    if not shared:
        return False, out + ["the two have no frame in common"], None
    if until is not None and shared[-1] != until - 1:
        good = False
        out.append(f"both runs must reach frame {until - 1}")
    first = next((f for f in shared if a.rows[f] != b.rows[f]), None)
    part = f"frames {shared[0]} to {shared[-1]}, {len(shared)} of {len(a.rows)} here and {len(b.rows)} in the reference"
    if first is not None:
        fields = [n for n, x, y in zip(FIELDS, a.rows[first], b.rows[first]) if x != y]
        return False, out + [f"first difference in frame {first}: {', '.join(fields)}. Compared {part}"], first
    if whole and (len(shared) != len(a.rows) or len(shared) != len(b.rows)):
        good = False
    return good, out + [("equal in all of " if whole and good else "equal in part: ") + part], None


def read_screens(folder):
    """screens.txt: {frame: {"tv": (state, lit, changed), "gamepad": ..., "swaps": n}}, or None."""
    try:
        lines = (Path(folder) / "screens.txt").read_text(encoding="utf8").splitlines()
    except (OSError, UnicodeError):
        return None
    if not lines or lines[0] != SCREENS:
        return None
    rows = {}
    for line in lines[1:]:
        c = line.split()
        if len(c) != 8:
            return None
        if (not all(re.fullmatch(r"[0-9]{1,20}", c[i]) for i in (0, 1))
                or not all(re.fullmatch(r"-?[0-9]{1,4}", c[i]) and -1 <= int(c[i]) <= 1000 for i in (3, 6))
                or c[2] not in STATES or c[5] not in STATES or c[4] not in ("0", "1") or c[7] not in ("0", "1")
                or int(c[0]) <= next(reversed(rows), -1)):
            return None
        rows[int(c[0])] = {"swaps": int(c[1]), "tv": (c[2], int(c[3]), int(c[4])), "gamepad": (c[5], int(c[6]), int(c[7]))}
    return rows


TIMES = "frame ms game drawing waiting"
TICK = 1000 / 60


def read_times(folder):
    """times.txt: {frame: milliseconds}, with the sums for the log and without the time to save pictures. None: a run with gaps
    leaves none, and what is not whole counts as none."""
    try:
        lines = (Path(folder) / "times.txt").read_text(encoding="utf8").splitlines()
    except (OSError, UnicodeError):
        return None
    if len(lines) < 2 or lines[0] != TIMES:
        return None
    times = {}
    for line in lines[1:]:
        if not re.fullmatch(r"[0-9]{1,20}( [0-9]{1,12}\.[0-9]{3}){4}", line):
            return None
        frame, ms, *_ = line.split()
        if times and int(frame) != last + 1:
            return None
        last = int(frame)
        times[last] = float(ms)
    return times


def speed(times, parts, tick=TICK):
    """How long the frames of each part took: parts = [(name, first, last)]. The percentiles are those of gfx::Spread."""
    out = []
    for name, first, last in parts:
        frames = [f for f in range(first, last + 1) if f in times]
        if not frames:
            continue
        took = sorted(times[f] for f in frames)
        at = lambda percent: took[(len(took) * percent + 99) // 100 - 1]
        late = [f for f in frames if times[f] > tick]
        text = (f"{name}, frames {frames[0]}-{frames[-1]}: p50 {at(50):.2f}, p95 {at(95):.2f}, p99 {at(99):.2f} ms, longest {took[-1]:.2f} ms in frame "
                f"{max(frames, key=times.get)}, {len(late)} of {len(frames)} above {tick:.2f} ms ({len(late) / len(frames):.1%})")
        out.append(text + (f", at most {longest(late)} in a row from frame {run_start(late, longest(late))}" if late else ""))
    return out


def stretches(script, first, last):
    """When the match is paused and when it is played, from the + presses of the input script after `first`."""
    held, presses = set(), []
    for line in script.splitlines():
        c = line.split()
        if len(c) < 4 or not c[0].isdigit():
            continue
        down = "plus" in c[3].split("+")
        if down and c[1] not in held and first <= int(c[0]) <= last:
            presses.append(int(c[0]))
        (held.add if down else held.discard)(c[1])
    out, begin, paused = [], first, False
    for at in sorted(presses) + [last + 1]:
        if at - 1 >= begin:
            out.append(("PAUSED" if paused else "PLAYING", begin, min(at - 1, last)))
        begin, paused = at + 20, not paused                    # some frames for the pause to open or close
    return out


def judge(rows, parts, samples=(), gamepad=False, sparse=False, static=()):
    """Looks at every frame that must have a good picture. Returns (good, lines, first bad frame with its reason)."""
    out, bad, judged = [], [], 0
    screens = ("tv", "gamepad") if gamepad else ("tv",)
    for kind, first, last in parts:
        seen = [f for f in rows if first <= f <= last]
        judged += bool(seen)
        if not seen:
            if not sparse:
                bad.append((first, "this frame was not drawn"))
            continue
        for name in screens:
            black = [f for f in seen if rows[f][name][0] == "new" and rows[f][name][1] < BLACK]
            nothing = [f for f in seen if rows[f][name][0] in ("empty", "unknown")]
            old = [f for f in seen if rows[f][name][0] == "old"]
            same = [f for f in seen if rows[f][name][0] == "new" and not rows[f][name][2] and not any(a <= f <= b for a, b in static)]
            run = longest(same)
            text = f"{kind} {first}-{last}, {name}: {len(seen)} frames, {sum(rows[f][name][0] == 'new' for f in seen)} new pictures"
            for what, frames in (("black", black), ("with nothing", nothing), ("without a new one", old), ("like the one before", same)):
                if frames:
                    text += f", {len(frames)} {what} (first {frames[0]})"
            out.append(text)
            bad += [(f, f"{name} is black") for f in black] + [(f, f"{name} has no picture") for f in nothing]
            # A pause may stand still. While playing, the clock on screen moves in every frame.
            if name == "tv" and kind == "PLAYING" and not sparse and run >= 10:
                bad.append((run_start(same, run), f"{name} stands still for {run + 1} frames while playing"))
            if name == "tv" and kind == "PLAYING" and sparse and len(seen) > 3 and not any(rows[f][name][2] for f in seen[1:]):
                bad.append((seen[1], f"{name} is the same in every sample while playing"))
            if not sparse and longest(old) >= 10:
                bad.append((run_start(old, longest(old)), f"{name} gets nothing new for {longest(old)} frames"))
        missing = [f for f in range(first, last + 1) if f not in rows]
        if missing and not sparse:
            bad.append((missing[0], "this frame was not drawn"))
    if parts and not judged:
        bad.append((parts[0][1], "nothing of the match was drawn"))
    for f in samples:
        if f not in rows:
            bad.append((f, "asked for and not drawn"))
        else:
            bad += [(f, f"{name} was asked for: {rows[f][name][0]}") for name in screens if rows[f][name][0] != "new"]
    first = min(bad) if bad else None
    return not bad, out, first


def longest(frames):
    best = run = 0
    for i, f in enumerate(frames):
        run = run + 1 if i and frames[i - 1] == f - 1 else 1
        best = max(best, run)
    return best


def run_start(frames, length):
    for i, f in enumerate(frames):
        if frames[i:i + length] == list(range(f, f + length)):
            return f
    return frames[0]


def read_picture(path):
    """(width, height, rows of 4 bytes a pixel) of a picture that headless saved. Raises ValueError for anything else."""
    data = Path(path).read_bytes()
    if len(data) < 54 or data[:2] != b"BM":
        raise ValueError("not a picture")
    size, start = struct.unpack_from("<I4xI", data, 2)
    width, height, planes, bits = struct.unpack_from("<iiHH", data, 18)
    if planes != 1 or bits != 32 or height >= 0 or width <= 0 or size != len(data) or start != 54 or len(data) != 54 + width * -height * 4:
        raise ValueError("not a whole picture")
    return width, -height, data[54:]


def is_blank(pixels):
    return not any(pixels[0::4]) and not any(pixels[1::4]) and not any(pixels[2::4])


def compare_pictures(a, b, visible=8):
    """(share of pixels that differ visibly, largest difference, box). Raises ValueError when they cannot be compared."""
    (w, h, x), (w2, h2, y) = read_picture(a), read_picture(b)
    if (w, h) != (w2, h2):
        raise ValueError(f"{w} x {h} and {w2} x {h2}")
    if x == y:
        return 0.0, 0, None
    off = worst = 0
    left, top, right, bottom = w, h, -1, -1
    row = w * 4
    for r in range(h):
        p, q = x[r * row:(r + 1) * row], y[r * row:(r + 1) * row]
        if p == q:
            continue
        for c in range(w):
            i = c * 4
            if p[i:i + 3] != q[i:i + 3]:
                far = max(abs(p[i] - q[i]), abs(p[i + 1] - q[i + 1]), abs(p[i + 2] - q[i + 2]))
                worst = max(worst, far)
                if far > visible:
                    off += 1
                    left, right, top, bottom = min(left, c), max(right, c), min(top, r), max(bottom, r)
    return off / (w * h), worst, (left, top, right, bottom) if off else None


def compare_folders(a, b, until=None, share=0.001):
    """Pictures both runs saved, in the order of their frames. Returns (good, lines, first different picture)."""
    names = {}
    for side, folder in enumerate((a, b)):
        for p in (Path(folder) / "pictures").glob("*.bmp"):
            m = re.fullmatch(r"(0|[1-9][0-9]{0,19})-(tv|gamepad)", p.stem)
            if not m:
                return False, ["unexpected picture name"], None
            if until is None or int(m[1]) < until:
                names.setdefault((int(m[1]), m[2]), {})[side] = p
    out, first = [], None
    if not any(len(v) == 2 for v in names.values()):
        return False, ["no picture in common"], None
    for (frame, screen), pair in sorted(names.items()):
        if len(pair) != 2:
            out.append(f"{frame} {screen}: only {next(iter(pair.values())).parent.parent.name} has it")
            first = first or (frame, screen)
            continue
        try:
            part, worst, box = compare_pictures(pair[0], pair[1])
        except (OSError, ValueError) as error:
            out.append(f"{frame} {screen}: {error}")
            first = first or (frame, screen)
            continue
        differs = part > share
        out.append(f"{frame} {screen}: " + (f"{part:.2%} of it differs, by up to {worst} of 255, inside {box}" if differs else f"the same to the eye, at most {worst} of 255 apart in single pixels" if worst else "equal"))
        if differs:
            first = first or (frame, screen)
    return first is None, out, first


class Small:
    """A picture as the average colors of its blocks, 80 or a few more in a row. Small things may move and it stays alike."""

    def __init__(self, path):
        w, h, pixels = read_picture(path)
        step = max(1, w // 320)                                # one pixel of each step x step, 4 x 4 of those to a block
        self.wide, self.high = w // (4 * step), h // (4 * step)
        if not self.wide or not self.high:
            raise ValueError("too small a picture")
        planes = []
        for color in range(3):
            plane = []
            for top in range(self.high):
                parts = []
                for y in range(4):
                    at = ((top * 4 + y) * step + step // 2) * w
                    line = pixels[(at + step // 2) * 4 + color:(at + w) * 4:4 * step]
                    parts += [line[x:self.wide * 4:4] for x in range(4)]
                plane += [sum(v) >> 4 for v in zip(*parts)]
            planes.append(plane)
        self.blocks = list(zip(*planes))
        self.black = sum(max(b) >= 8 for b in self.blocks) * 1000 < BLACK * len(self.blocks)

    def share(self, other, places):
        """How many of these blocks have the same color in both, as a part of 1."""
        a, b = self.blocks, other.blocks
        return sum(max(abs(x - y) for x, y in zip(a[i], b[i])) <= 20 for i in places) / len(places)

    def alike(self, other, far=20):
        """For each block, whether both pictures have the same color there."""
        if (self.wide, self.high) != (other.wide, other.high):
            raise ValueError("pictures of two sizes")
        return [abs(a - x) <= far and abs(b - y) <= far and abs(c - z) <= far for (a, b, c), (x, y, z) in zip(self.blocks, other.blocks)]


# The match may come back on another stage, so only the strip with the fighters' portraits and damage speaks for it.
MATCH, SELECTION, STAGES, RESULTS = "a match", "the selection", "the stage screen", "the results"
STRIP = 0.78
MARKS = 12                                                     # with fewer blocks of its own a screen cannot be told from the others
ENOUGH = {MATCH: 0.3, SELECTION: 0.6, STAGES: 0.6}             # share of them. On another stage some of a match's do not hold


def marks(known):
    """known: {name: [Small]}. For each name the blocks that its pictures share and no picture of another name has: {name: (picture, [place])}."""
    out = {}
    for name, pictures in known.items():
        if not pictures:
            continue
        base, same = pictures[0], [0] * len(pictures[0].blocks)
        for p in pictures:
            same = [n + a for n, a in zip(same, base.alike(p))]
        need = len(pictures) - len(pictures) // 4                # a flash or a fighter who is out may cover some once
        own = [n >= need for n in same]
        for other, theirs in known.items():
            for p in theirs if other != name else ():
                own = [o and not a for o, a in zip(own, base.alike(p))]
        first = int(base.high * STRIP) * base.wide if name == MATCH else 0
        out[name] = base, [i for i, o in enumerate(own) if o and i >= first and (name != MATCH or max(base.blocks[i]) >= 40)]
    return out


def what_it_shows(picture, known):
    """(name of a known screen, "black" or "something else", share of that screen's marks that it has)."""
    if picture.black:
        return "black", 1.0
    best = "something else", 0.0
    for name, (base, places) in known.items():
        if len(places) >= MARKS:
            alike = base.alike(picture)
            share = sum(alike[i] for i in places) / len(places)
            if share >= ENOUGH[name] and share > best[1]:
                best = name, share
    return best


# The route of card_check --timed-match --rematch --rematch-result: where its screens are known from a run that somebody looked at. The second
# clock was read four times: 1:59.33 at 13430, 1:57.50 at 13540, 1:55.66 at 13650 and 1:39.83 at 14600. At 60 a second it started
# at 13390, and nothing pauses it, so the time is up at 13390 + 120 * 60. (In the first match: 2903 + 7200 + pauses of 210 and 190.)
REMATCH = dict(selection=(12600, 12880), stages=(2490, 2520), match=((2940, 3189), (3700, 10440)), over=10580, again=12900,
               results=(10700, 11900), clock=13390, up=20590)


class Look:
    """What the pictures of a run show, compared with those of its frames whose screens are known."""

    def __init__(self, folder, rows, samples, route, gamepad):
        self.samples, self.small, self.shows, self.lines = sorted(samples), {}, {}, []
        self.wanted = {SELECTION: route["selection"], STAGES: route["stages"],
                       MATCH: [f for f in self.samples if any(a <= f <= b for a, b in route["match"])]}
        self.screens = ("tv", "gamepad") if gamepad else ("tv",)
        for screen in self.screens:
            for frame in self.samples:
                if rows and (frame not in rows or rows[frame][screen][0] != "new"):
                    continue                                     # an old picture says nothing about this frame
                try:
                    self.small[frame, screen] = Small(Path(folder) / "pictures" / f"{frame}-{screen}.bmp")
                except (OSError, ValueError):
                    continue                                     # whoever asked for it reports that
            known = marks({name: self.known(screen, frames) for name, frames in self.wanted.items()})
            clear = [name for name, (_, places) in known.items() if len(places) >= MARKS]
            self.lines.append(f"{screen} knows " + (", ".join(f"{name} by {len(known[name][1])} blocks" for name in clear) or "no screen apart from the others"))
            if MATCH in clear and SELECTION in clear:
                for frame in self.samples:
                    if (frame, screen) in self.small:
                        self.shows[frame, screen] = what_it_shows(self.small[frame, screen], known)

    def known(self, screen, frames):
        return [self.small[f, screen] for f in frames if (f, screen) in self.small and not self.small[f, screen].black]

    def of(self, frame):                                         # the TV leads. The GamePad only speaks alone or against it
        tv, pad = (self.shows.get((frame, s), (None,))[0] for s in ("tv", "gamepad"))
        return "something else" if {tv, pad} >= {SELECTION, MATCH} else tv or pad

    def moves(self, a, b):
        for screen in self.screens:
            if (a, screen) in self.shows and (b, screen) in self.shows:
                same = self.small[a, screen].alike(self.small[b, screen], 8)
                if (len(same) - sum(same)) * 200 >= len(same):
                    return True
        return False

    def text(self, before, f):
        shows = [(s, *self.shows[f, s]) for s in self.screens if (f, s) in self.shows]
        text = ", ".join(f"{s} {what}" + (f" ({share:.0%})" if share and what != "black" else "") for s, what, share in shows)
        return f"{f}: {text}" + (", moved" if before is not None and self.of(before) == self.of(f) == MATCH and self.moves(before, f) else "")


def judge_rematch(folder, rows, samples, route=REMATCH, gamepad=True, everything=False):
    """A hint about the second match from the saved pictures alone: they are compared with the pictures of the same run whose
    screens are known. Returns (what was seen, lines, first bad frame with its reason or None). Only a match that comes after
    the selection and moves in three pictures in a row is good. It can fail a run and never excuses another failure."""
    look = Look(folder, rows, samples, route, gamepad)
    out, of, samples, wanted = look.lines, look.of, look.samples, look.wanted
    if not look.shows:
        return "nothing", out + ["hint: not judged. It needs good pictures of " + " and ".join(
            f"{name} ({', '.join(map(str, wanted[name])) or 'the first one, like ' + str(route['match'][0][0])})" for name in (SELECTION, MATCH))], (route["again"], "the rematch cannot be judged from these pictures")
    seen = [f for f in samples if of(f)]
    chosen = min((f for f in seen if f > route["over"] and of(f) == SELECTION), default=None)
    run, best = [], []
    for before, f in zip([None] + samples, samples):
        if not of(f):  # Missing or stale pictures interrupt the sequence.
            run = []
            continue
        if everything or f >= (chosen or route["over"]):
            out.append(look.text(before, f))
        if f > route["again"] and of(f) == MATCH and chosen is not None and f > chosen:
            run = run + [f] if run and look.moves(run[-1], f) else [f]
            best = max(best, run, key=len)
        else:
            run = []
    after = [f for f in seen if f > route["again"]]
    ones = [f for f in after if of(f) == MATCH]
    name = lambda frames: ", ".join(map(str, frames))
    if not after:
        return "nothing", out + [f"hint: no picture after frame {route['again']}"], (route["again"], "no picture of the rematch")
    last = of(after[-1])
    since = next(f for i, f in enumerate(after) if all(of(g) == last for g in after[i:]))
    if len(best) >= 3:
        out.append(f"hint: a match like the first one, moving in {len(best)} pictures in a row from {best[0]} on. Look at {name(best[:3])} and {best[-1]}: both fighters, and a clock that started again")
        return MATCH, out, None
    if ones:
        kind, why = "standing still", f"like a match in {len(ones)} pictures, but not moving in three in a row: paused, or something else"
        since = ones[0]
    elif {of(f) for f in after} == {SELECTION}:
        kind, why = SELECTION, "still on the selection in every picture of the rematch"
    elif last in (SELECTION, STAGES, "black"):
        kind, why = last, f"the rematch ends in {last}" if last != "black" else "black to the end of the rematch"
    else:
        kind, why = "unclear", "nothing after the selection looks like the first match"
        since = next(f for f in after if of(f) != SELECTION)
    out.append(f"hint: {why}. Look at {name([f for f in after if f >= since][:4])}")
    return kind, out, (since, why)


LIT, SURE = 40, 0.6                                            # a darker block says nothing about the results. Share of the others that must agree


def judge_result(folder, rows, samples, route=REMATCH, gamepad=True):
    """A hint about the end of the second match, made like the one of judge_rematch: whether it ended, whether a picture after
    it looks like one of the results of the first match, and whether the selection came back after them. All three are good.
    A match that is still on screen well after the time was up is told as such: sudden death. It can fail a run and never
    excuses another failure. Another winner may change the results too much to know them again: then a person has to look."""
    look = Look(folder, rows, samples, route, gamepad)
    out, of, up = [], look.of, route["up"]
    name = lambda frames: ", ".join(map(str, frames))
    # Each picture of the first results speaks for itself, by its lit blocks that no other known screen has: there are several views
    first = {s: [] for s in look.screens}
    for screen in look.screens:
        others = [p for frames in look.wanted.values() for p in look.known(screen, frames)]
        for f in look.samples:
            if route["results"][0] <= f <= route["results"][1] and look.shows.get((f, screen), ("",))[0] == "something else":
                own = [max(b) >= LIT for b in look.small[f, screen].blocks]
                for other in others:
                    own = [o and not a for o, a in zip(own, look.small[f, screen].alike(other))]
                if sum(own) >= MARKS:
                    first[screen].append((f, [i for i, o in enumerate(own) if o]))
    if not look.shows or not any(first.values()):
        return "nothing", look.lines + ["hint: not judged. It needs good pictures of a match, of the selection (" + name(route["selection"]) + f") and of the first results ({route['results'][0]} to {route['results'][1]})"], (up, "the end of the second match cannot be judged from these pictures")
    for screen in look.screens:
        out.append(f"{screen} knows the results by the pictures {name(f for f, _ in first[screen]) or 'of the other screen only'}")
        for f in (f for f in look.samples if f > route["again"]):
            if first[screen] and look.shows.get((f, screen), ("black",))[0] != "black":
                share = max(look.small[known, screen].share(look.small[f, screen], places) for known, places in first[screen])
                if share >= SURE and share > look.shows[f, screen][1]:
                    look.shows[f, screen] = RESULTS, share
    seen = [f for f in look.samples if f > route["again"] and of(f)]
    ones = [f for f in seen if of(f) == MATCH]
    if not ones:
        return "unclear", out + ["hint: no second match, so no end of it"], (seen[0] if seen else route["again"], "no second match to see the end of")
    out += [look.text(before, f) for before, f in zip([None] + seen, seen) if f >= up - 100]
    rest = [f for f in seen if f > ones[-1]]                      # after the last picture of a match
    late = [f for f in ones if f >= up + 200]
    # This route plays through the timer. A results-like image before it
    # expires cannot establish that the timed match finished.
    results = [f for f in rest if f >= up and of(f) == RESULTS]
    early = [f for f in rest if f < up and of(f) == RESULTS]
    chosen = [f for f in rest if of(f) == SELECTION]
    after = [f for f in chosen if results and f > results[0]]
    if late and rest:
        out.append(f"a match is on screen at {name(late[:4])} although the time was up at {up}: sudden death, it seems. The last picture of it is {late[-1]}")
    if results and after:
        out.append(f"hint: the second match ended, {len(results)} pictures from {results[0]} on look like the first results, and the selection came back by {after[0]}. "
                   f"Look at {name([ones[-1], results[0], results[-1], after[0]])}" + (f". The run ends in {of(seen[-1])}" if of(seen[-1]) != SELECTION else ""))
        return RESULTS, out, None
    if not rest and seen[-1] < up:
        kind, since, why = MATCH, seen[-1], f"the last picture is {seen[-1]}, and the time of the second match is up at {up}"
    elif not rest:
        still = [seen[-1]]
        for a, b in zip(reversed(seen[:-1]), reversed(seen)):
            if of(a) != MATCH or look.moves(a, b):
                break
            still.insert(0, a)
        if len(still) >= 3:
            kind, since, why = "standing still", still[0], "the second match stands still to the end: paused, or something else"
        else:
            kind, since, why = MATCH, (late or ones[-1:])[0], f"still in a match at the end, although the time was up at {up}"
    elif results:
        kind, since, why = RESULTS, rest[-1], f"the results came, and the selection after them did not: the run ends in {of(rest[-1])}"
    elif early:
        kind, since, why = "unclear", early[0], f"results only before the time of the second match was up at {up}"
    elif chosen:
        kind, since, why = SELECTION, rest[0], "the selection came back, and no picture before it looks like the first results: another winner, or a picture that is wrong"
    elif all(of(f) == "black" for f in rest):
        kind, since, why = "black", rest[0], "black to the end after the second match"
    else:
        kind, since, why = "unclear", rest[0], "the second match ended, and nothing after it looks like the first results or the selection"
    out.append(f"hint: {why}. Look at {name([f for f in seen if f >= since][:4])}")
    return kind, out, (since, why)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Where two runs of the game part ways.")
    parser.add_argument("one", type=Path)
    parser.add_argument("two", type=Path, nargs="?")
    parser.add_argument("--until", type=int, help="the inputs are the same only before this frame")
    parser.add_argument("--rematch", action="store_true", help="look only at the pictures of one run of card_check --rematch, finished or not, and say which screens they show")
    parser.add_argument("--rematch-result", action="store_true", help="the same for a run of card_check --rematch-result: whether the second match ended, with results and the selection after them")
    args = parser.parse_args(argv)
    if (args.rematch or args.rematch_result) != (args.two is None) or args.rematch and args.rematch_result:
        parser.error("--rematch and --rematch-result take one run, and a comparison takes two")
    if args.two is None:
        names = [re.fullmatch(r"([0-9]{1,9})-tv", p.stem) for p in (args.one / "pictures").glob("*.bmp")]
        rows = read_screens(args.one)
        samples = sorted(int(m[1]) for m in names if m)
        kind, lines, bad = judge_result(args.one, rows, samples) if args.rematch_result else judge_rematch(args.one, rows, samples, everything=True)
        print("\n".join(("REMATCH END " if args.rematch_result else "REMATCH ") + line for line in ([] if rows else ["no screens.txt: an old picture would not be noticed"]) + lines))
        return 1 if bad else 0
    if args.one.resolve() == args.two.resolve():
        parser.error("use two runs")
    good, lines, _ = compare_logs(Log(args.one / "frames.txt"), Log(args.two / "frames.txt"), args.until is None, args.until)
    print("\n".join("LOG " + line for line in lines))
    same, lines, first = compare_folders(args.one, args.two, args.until)
    print("\n".join("PICTURES " + line for line in lines))
    if first:
        print(f"PICTURES first difference: frame {first[0]}, {first[1]}")
    print("PASS" if good and same else "NOT YET")
    return 0 if good and same else 1


if __name__ == "__main__":
    sys.exit(main())
