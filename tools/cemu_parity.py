"""Compares pictures of our renderer with screenshots of the same moments in Cemu, and says where on the screen they differ.

  python tools/cemu_parity.py private/native --check-native --require-both 13349 13351
  python tools/cemu_parity.py private/card-check-.../pictures private/cemu
  python tools/cemu_parity.py private/card-check-.../pictures/2940-tv.bmp private/cemu/2940-tv.png
  python tools/cemu_parity.py private/native private/cemu --strict-frames --at-least .95 --require-both 13349 13351

The second folder has screenshots under the same names, for example 2940-tv.png. PNG and BMP both work, in any size.
Take them with Cemu's own screenshot function, so that there is no window around them. Both must show the same scene:
the same stage, fighters and camera. Small movements do not matter much, because the pictures are compared in small.

A picture with both sides and their difference goes to private/parity. All of these pictures come from the game: they stay
private. The numbers are a hint about where to look. They cannot prove that a picture is right.
Strict mode requires a positive comparison threshold, matching frame and screen names, separate files and visible detail.
Use --require-both to check for missing TV and GamePad captures even when both folders omit the same image.
Additional pairs are also compared. Verify capture origins and game state independently.
SPDX-License-Identifier: GPL-3.0-or-later"""
import argparse
from pathlib import Path
import re
import struct
import sys
import zlib

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
WIDE, HIGH = 160, 90                                                   # the size in which pictures are compared
COLUMNS, ROWS = 16, 9                                                  # parts of the screen that are named
CLOSE = 14                                                             # of 255: a part that differs less looks the same


class Unreadable(Exception):
    pass


def read_png(data):
    """Rows of red, green and blue bytes. Any depth and kind of color, but not interlaced."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise Unreadable("not a PNG")
    at, packed, palette, head, ended = 8, [], b"", None, False
    while at + 8 <= len(data):
        count, kind = struct.unpack(">I4s", data[at:at + 8])
        part = data[at + 8:at + 8 + count]
        if len(part) != count or data[at + 8 + count:at + 12 + count] != struct.pack(">I", zlib.crc32(kind + part)):
            raise Unreadable("a damaged PNG")
        at += 12 + count
        if kind == b"IHDR":
            if head or count != 13:
                raise Unreadable("a damaged PNG header")
            head = struct.unpack(">IIBBBBB", part)
        elif kind == b"PLTE":
            palette = part
        elif kind == b"IDAT":
            packed.append(part)
        elif kind == b"IEND":
            ended = count == 0
            break
    if not head:
        raise Unreadable("a PNG without a header")
    if not ended:
        raise Unreadable("a PNG without a complete end marker")
    width, height, depth, color, _, _, interlaced = head
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(color)
    if not channels or depth not in (8, 16) or interlaced or not 0 < width <= 16384 or not 0 < height <= 16384 or (color == 3 and depth != 8):
        raise Unreadable("a kind of PNG this tool does not read. Save it as 24 bits without interlacing")
    each = channels * depth // 8
    stride = width * each
    inflate = zlib.decompressobj()
    try:
        raw = inflate.decompress(b"".join(packed), (stride + 1) * height + 1)
    except zlib.error:
        raise Unreadable("a damaged PNG") from None
    if len(raw) != (stride + 1) * height or not inflate.eof or inflate.unused_data:
        raise Unreadable("a PNG with incomplete or extra image data")
    rows, before = [], bytearray(stride)
    for y in range(height):
        how, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if how == 1:
            for i in range(each, stride):
                line[i] = line[i] + line[i - each] & 255
        elif how == 2:
            line = bytearray((a + b) & 255 for a, b in zip(line, before))
        elif how == 3:
            for i in range(stride):
                line[i] = line[i] + ((line[i - each] if i >= each else 0) + before[i] >> 1) & 255
        elif how == 4:
            for i in range(stride):
                a, b, c = line[i - each] if i >= each else 0, before[i], before[i - each] if i >= each else 0
                da, db, dc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = line[i] + (a if da <= db and da <= dc else b if db <= dc else c) & 255
        elif how:
            raise Unreadable("a damaged PNG")
        before = line
        top = line[::depth // 8] if depth == 16 else line              # the upper half of each number
        if color == 3:
            if max(top, default=0) * 3 + 3 > len(palette):
                raise Unreadable("a damaged PNG")
            rows.append(b"".join(palette[i * 3:i * 3 + 3] for i in top))
        elif channels < 3:
            rows.append(bytes(v for v in top[::channels] for _ in range(3)))
        else:
            out = bytearray(width * 3)
            for k in range(3):
                out[k::3] = top[k::channels]
            rows.append(bytes(out))
    return width, height, rows


def read_bmp(data):
    if len(data) < 54 or data[:2] != b"BM":
        raise Unreadable("not a BMP")
    start, = struct.unpack_from("<I", data, 10)
    width, height, _, depth, packing = struct.unpack_from("<iiHHI", data, 18)
    upside_down, height = height > 0, abs(height)
    if depth not in (24, 32) or packing not in (0, 3) or not 0 < width <= 16384 or not 0 < height <= 16384:
        raise Unreadable("a kind of BMP this tool does not read")
    each = depth // 8
    stride = (width * each + 3) & ~3
    if start + stride * height > len(data):
        raise Unreadable("a BMP that ends too early")
    rows = []
    for y in range(height):
        line, out = data[start + y * stride:start + y * stride + width * each], bytearray(width * 3)
        for k in range(3):
            out[k::3] = line[2 - k::each]
        rows.append(bytes(out))
    return width, height, rows[::-1] if upside_down else rows


def read(path):
    data = Path(path).read_bytes()
    return read_png(data) if data[:4] == b"\x89PNG" else read_bmp(data)


def without_bars(picture):
    """Leaves out black bars at the sides or above and below, but only when the picture is not 16 to 9 without that."""
    width, height, rows = picture
    if abs(width * 9 - height * 16) <= 16 * 2:
        return picture
    lit = [y for y, row in enumerate(rows) if max(row) > 8]
    if not lit:
        return picture
    rows = rows[lit[0]:lit[-1] + 1]
    columns = [x for x in range(width) if any(max(row[x * 3:x * 3 + 3]) > 8 for row in rows[::8])]
    left, right = columns[0], columns[-1] + 1
    return right - left, len(rows), [row[left * 3:right * 3] for row in rows]


def small(picture):
    """WIDE by HIGH averages, as three lists."""
    width, height, rows = picture
    if width < WIDE or height < HIGH:
        raise Unreadable(f"a picture smaller than {WIDE} x {HIGH}")
    out = [[], [], []]
    edges = [x * width // WIDE for x in range(WIDE + 1)]
    for y in range(HIGH):
        lines = rows[y * height // HIGH:(y + 1) * height // HIGH]
        for k in range(3):
            planes = [line[k::3] for line in lines]
            out[k] += [sum(sum(p[a:b]) for p in planes) / ((b - a) * len(planes)) for a, b in zip(edges, edges[1:])]
    return out


def compare(ours, theirs):
    """One number for each part of the screen, how much brighter ours is there, and how alike the shapes are, from -1 to 1."""
    a, b = small(without_bars(ours)), small(without_bars(theirs))
    parts = {}
    for row in range(ROWS):
        for column in range(COLUMNS):
            at = [y * WIDE + x for y in range(row * HIGH // ROWS, (row + 1) * HIGH // ROWS) for x in range(column * WIDE // COLUMNS, (column + 1) * WIDE // COLUMNS)]
            off = [a[k][i] - b[k][i] for k in range(3) for i in at]
            parts[column, row] = (sum(map(abs, off)) / len(off), sum(off) / len(off))
    light = [[.299 * p[0][i] + .587 * p[1][i] + .114 * p[2][i] for i in range(WIDE * HIGH)] for p in (a, b)]
    mean = [sum(v) / len(v) for v in light]
    spread = [sum((x - m) ** 2 for x in v) for v, m in zip(light, mean)]
    both = sum((x - mean[0]) * (y - mean[1]) for x, y in zip(*light))
    alike = both / (spread[0] * spread[1]) ** .5 if min(spread) > 0 else float(spread[0] == spread[1])
    return parts, mean[0] - mean[1], alike, a, b


def write_side_by_side(path, a, b, times=4):
    """Ours, theirs, and four times their difference, one above the other."""
    rows = []
    for one in (lambda k, i: a[k][i], lambda k, i: b[k][i], lambda k, i: 4 * abs(a[k][i] - b[k][i])):
        for y in range(HIGH):
            line = b"".join(bytes(min(255, max(0, round(one(k, y * WIDE + x)))) for k in (2, 1, 0)) * times for x in range(WIDE))
            rows += [line + bytes(-len(line) % 4)] * times
    body = b"".join(reversed(rows))
    head = struct.pack("<2sIHHI", b"BM", 54 + len(body), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, WIDE * times, len(rows), 1, 24, 0, len(body), 0, 0, 0, 0)
    Path(path).write_bytes(head + body)


def told(name, parts, brighter, alike):
    same = sum(v[0] < CLOSE for v in parts.values())
    lines = [f"{name}: {same} of {len(parts)} parts look the same, shapes {alike:.2f} alike, ours is {abs(brighter):.0f} {'brighter' if brighter >= 0 else 'darker'} on the whole"]
    for (column, row), (off, more) in sorted(parts.items(), key=lambda v: -v[1][0])[:5]:
        if off >= CLOSE:
            lines.append(f"  {column * 100 // COLUMNS}-{(column + 1) * 100 // COLUMNS} % across, {row * 100 // ROWS}-{(row + 1) * 100 // ROWS} % down: off by {off:.0f}, ours {'brighter' if more >= 0 else 'darker'} by {abs(more):.0f}")
    return same / len(parts), lines


def capture_index(path, seen):
    shots = {}
    entries = sorted(path.iterdir()) if path.is_dir() else [path]
    for p in entries:
        if p.suffix.lower() not in (".bmp", ".png"):
            continue
        if not p.is_file() or not re.fullmatch(r"(?:0|[1-9][0-9]*)-(?:tv|gamepad)", p.stem):
            raise Unreadable(f"expected a frame and screen name like 2940-tv.bmp, got {p.name}")
        if p.stem in shots:
            raise Unreadable(f"duplicate capture for {p.stem}")
        stat = p.stat()
        identity = stat.st_dev, stat.st_ino
        if identity in seen:
            raise Unreadable(f"reused capture file for {p.stem}")
        seen.add(identity)
        shots[p.stem] = p
    return shots


def strict_pairs(ours, theirs):
    """Require one distinct file per frame, screen and source. Never drop an unmatched frame."""
    seen = set()
    a, b = capture_index(ours, seen), capture_index(theirs, seen)
    for shots, source in ((a.keys() - b.keys(), "Cemu"), (b.keys() - a.keys(), "native")):
        if shots:
            raise Unreadable(f"missing {source} capture for {min(shots)}")
    return [(n, a[n], b[n]) for n in sorted(a, key=lambda s: (int(s.split("-")[0]), s))], []


def pairs(ours, theirs, strict=False):
    ours, theirs = Path(ours), Path(theirs)
    if strict:
        return strict_pairs(ours, theirs)
    if ours.is_file() and theirs.is_file():
        return [(ours.stem, ours, theirs)], []
    if not ours.is_dir() or not theirs.is_dir():
        raise Unreadable("give two pictures or two folders")
    known = {p.stem: p for p in sorted(ours.iterdir()) if p.suffix.lower() in (".bmp", ".png")}
    shots = {p.stem: p for p in sorted(theirs.iterdir()) if p.suffix.lower() in (".bmp", ".png")}
    key = lambda s: (int(s.split("-")[0]) if s.split("-")[0].isdigit() else 0, s)
    return [(n, known[n], shots[n]) for n in sorted(known.keys() & shots.keys(), key=key)], sorted(shots.keys() - known.keys(), key=key)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ours", type=Path)
    parser.add_argument("cemu", type=Path, nargs="?")
    parser.add_argument("--check-native", action="store_true",
                        help="validate native TV and GamePad files only, without comparing against Cemu")
    parser.add_argument("--out", type=Path, default=ROOT / "private/parity")
    parser.add_argument("--strict-frames", action="store_true", help="require complete, distinct, non-flat frame pairs")
    parser.add_argument("--require-both", type=int, nargs="+", metavar="FRAME",
                        help="require TV and GamePad captures for each listed frame")
    parser.add_argument("--at-least", type=float, default=0, metavar="SHARE", help="fail when fewer parts than this look the same, 0 to 1")
    args = parser.parse_args(argv)
    if args.check_native:
        if args.cemu or args.strict_frames or args.at_least or not args.require_both:
            parser.error("--check-native requires --require-both and no comparison inputs")
    elif not args.cemu:
        parser.error("provide Cemu captures or use --check-native")
    if not 0 <= args.at_least <= 1:
        parser.error("--at-least must be between 0 and 1")
    if args.strict_frames and not args.at_least:
        parser.error("--strict-frames requires a positive --at-least threshold")
    if args.require_both:
        if not (args.strict_frames or args.check_native):
            parser.error("--require-both requires --strict-frames")
        if min(args.require_both) < 0 or len(set(args.require_both)) != len(args.require_both):
            parser.error("--require-both needs distinct nonnegative frame numbers")
    out = args.out.resolve()
    if out.is_relative_to(ROOT) and not out.is_relative_to(ROOT / "private"):
        parser.error("these pictures come from the game: --out has to be in private/")
    try:
        if args.check_native:
            captures = capture_index(args.ours, set())
            for frame in args.require_both:
                for screen in ("tv", "gamepad"):
                    name = f"{frame}-{screen}"
                    if name not in captures:
                        raise Unreadable(f"missing native capture for {name}")
            for name, path in captures.items():
                pic = small(without_bars(read(path)))
                if all(max(channel) == min(channel) for channel in pic):
                    raise Unreadable(f"{name} has a flat image")
            print(f"CHECKED {len(captures)} native pictures. No Cemu comparison performed.")
            return 0
        both, alone = pairs(args.ours, args.cemu, args.strict_frames)
        if args.require_both:
            present = {name for name, _, _ in both}
            missing = [f"{frame}-{screen}" for frame in args.require_both for screen in ("tv", "gamepad")
                       if f"{frame}-{screen}" not in present]
            if missing:
                raise Unreadable("missing required pairs: " + ", ".join(missing))
        if not both:
            raise Unreadable("no two pictures have the same name")
        if any(out in (a.resolve().parent, b.resolve().parent) for _, a, b in both):
            raise Unreadable("choose a separate output folder to preserve the captures")
        for name, _, _ in both:
            target = out / f"{name}.bmp"
            if target.is_symlink() or (target.exists() and target.stat().st_nlink > 1):
                raise Unreadable("choose an output folder without linked files")
        out.mkdir(parents=True, exist_ok=True)
        worst = 1.0
        for name, a, b in both:
            parts, brighter, alike, one, two = compare(read(a), read(b))
            if args.strict_frames and any(all(max(channel) == min(channel) for channel in pic) for pic in (one, two)):
                raise Unreadable(f"{name} has a flat image")
            share, lines = told(name, parts, brighter, alike)
            worst = min(worst, share)
            print("\n".join(lines))
            write_side_by_side(out / f"{name}.bmp", one, two)
    except (Unreadable, OSError) as problem:
        print(f"NOT COMPARED: {problem}")
        return 2
    for name in alone:
        print(f"{name}: only in Cemu's folder")
    print(f"COMPARED {len(both)} pictures. A hint, not a proof: look at the pictures in private too")
    return int(worst < args.at_least)


if __name__ == "__main__":
    sys.exit(main())
