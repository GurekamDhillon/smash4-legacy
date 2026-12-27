"""What the files of a run prove, and where two runs part ways. Used by card_check.py, and alone:

    python tools/run_evidence.py private/card-check-a private/card-check-b                 # the same route: all must agree
    python tools/run_evidence.py private/card-check-a private/card-check-b --until 3190    # routes that part at frame 3190

Reads frames.txt, screens.txt and pictures/ of each folder. Prints numbers and names, never pictures.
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


def main(argv=None):
    parser = argparse.ArgumentParser(description="Where two runs of the game part ways.")
    parser.add_argument("one", type=Path)
    parser.add_argument("two", type=Path)
    parser.add_argument("--until", type=int, help="the inputs are the same only before this frame")
    args = parser.parse_args(argv)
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
