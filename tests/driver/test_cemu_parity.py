"""What tools/cemu_parity.py says about made-up pictures. Run: python tests/driver/test_cemu_parity.py
SPDX-License-Identifier: GPL-3.0-or-later"""
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.dont_write_bytecode = True
import cemu_parity as parity


def scene(width, height, change=lambda u, v, c: c):
    """A made-up scene in any size: a sky that gets darker, a floor and two boxes."""
    rows = []
    for y in range(height):
        row = bytearray()
        for x in range(width):
            u, v = (x + .5) / width, (y + .5) / height
            c = (200, 60, 40) if .2 < u < .3 and .4 < v < .7 else (40, 90, 210) if .6 < u < .75 and .3 < v < .7 else (90, 80, 60) if v > .7 else (int(60 + 100 * v), int(90 + 90 * v), 190)
            row += bytes(min(255, max(0, int(n))) for n in change(u, v, c))
        rows.append(bytes(row))
    return width, height, rows


def bmp(picture, depth=32, down=True):
    width, height, rows = picture
    lines = []
    for row in rows if down else reversed(rows):
        line = b"".join(row[i:i + 3][::-1] + (b"\xff" if depth == 32 else b"") for i in range(0, len(row), 3))
        lines.append(line + bytes(-len(line) % 4))
    body = b"".join(lines)
    return struct.pack("<2sIHHI", b"BM", 54 + len(body), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, width, -height if down else height, 1, depth, 0, len(body), 0, 0, 0, 0) + body


def png(picture, how=0, color=2):
    """how: the filter of every row, or 5 for a different one each time"""
    width, height, rows = picture
    each, raw, before = {2: 3, 6: 4}[color], b"", None
    for y, row in enumerate(rows):
        if color == 6:
            row = b"".join(row[i:i + 3] + b"\x80" for i in range(0, len(row), 3))
        before = before or bytes(len(row))
        kind = y % 5 if how == 5 else how
        line = bytearray()
        for i, v in enumerate(row):
            a, b, c = row[i - each] if i >= each else 0, before[i], before[i - each] if i >= each else 0
            near = min((a, b, c), key=lambda n: abs(a + b - c - n))
            line.append(v - (0, a, b, a + b >> 1, near)[kind] & 255)
        raw += bytes([kind]) + line
        before = row
    chunk = lambda name, data: struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, color, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")


class CemuParity(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.at = Path(self.folder.name)

    def run_main(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = parity.main([str(a) for a in args])
        return code, out.getvalue()

    def test_files_give_the_same_pixels(self):
        want = scene(163, 91)
        for name, data in {"a": bmp(want), "b": bmp(want, 24), "c": bmp(want, 24, False), "d": png(want), "e": png(want, 5), "f": png(want, 4, 6)}.items():
            (self.at / name).write_bytes(data)
            self.assertEqual(parity.read(self.at / name), want, name)

    def test_the_same_scene_in_two_sizes(self):
        parts, brighter, alike, _, _ = parity.compare(scene(640, 360), scene(427, 240))
        self.assertTrue(all(v[0] < parity.CLOSE for v in parts.values()))
        self.assertLess(abs(brighter), 1)
        self.assertGreater(alike, .98)

    def test_black_bars_do_not_count(self):
        width, height, rows = scene(320, 180)
        barred = width, height + 60, [bytes(width * 3)] * 30 + rows + [bytes(width * 3)] * 30
        self.assertEqual(parity.without_bars(barred), (width, height, rows))
        self.assertEqual(parity.without_bars((width, height, rows)), (width, height, rows))
        dark = 320, 240, [bytes(960)] * 240
        self.assertEqual(parity.without_bars(dark), dark)

    def test_the_place_and_the_direction_of_a_difference(self):
        light = scene(320, 180, lambda u, v, c: [n + 120 for n in c] if u > .75 and v < .25 else c)
        parts, brighter, _, _, _ = parity.compare(light, scene(320, 180))
        off = {k for k, v in parts.items() if v[0] >= parity.CLOSE}
        self.assertEqual(off, {(c, r) for c in range(12, 16) for r in range(0, 3)} - {(c, 2) for c in range(12, 16) if parts[c, 2][0] < parity.CLOSE})
        self.assertGreater(parts[13, 0][1], 40)
        self.assertGreater(brighter, 0)
        share, lines = parity.told("x", *parity.compare(scene(320, 180), light)[:3])
        self.assertLess(share, 1)
        self.assertIn("darker", lines[1])

    def test_folders(self):
        ours, cemu, out = self.at / "ours", self.at / "cemu", self.at / "out"
        ours.mkdir(), cemu.mkdir()
        (ours / "2940-tv.bmp").write_bytes(bmp(scene(320, 180)))
        (ours / "3050-tv.bmp").write_bytes(bmp(scene(320, 180, lambda u, v, c: (255, 255, 255))))
        (cemu / "2940-tv.png").write_bytes(png(scene(256, 144)))
        (cemu / "3050-tv.png").write_bytes(png(scene(256, 144)))
        (cemu / "9999-tv.png").write_bytes(png(scene(256, 144)))
        code, text = self.run_main(ours, cemu, "--out", out)
        self.assertEqual(code, 0)
        self.assertIn("2940-tv: 144 of 144 parts look the same", text)
        self.assertIn("ours is", text)
        self.assertIn("9999-tv: only in Cemu's folder", text)
        self.assertIn("COMPARED 2 pictures", text)
        width, height, _ = parity.read(out / "3050-tv.bmp")
        self.assertEqual((width, height), (parity.WIDE * 4, parity.HIGH * 12))
        self.assertEqual(self.run_main(ours, cemu, "--out", out, "--at-least", ".9")[0], 1)

    def test_what_cannot_be_compared(self):
        good = png(scene(200, 120))
        (self.at / "good.png").write_bytes(good)
        for name, data in {"cut.png": good[:-40], "bad.png": good[:60] + bytes([good[60] ^ 1]) + good[61:], "text.png": b"hello", "small.bmp": bmp(scene(40, 20)), "cut.bmp": bmp(scene(200, 120))[:-9]}.items():
            (self.at / name).write_bytes(data)
            code, text = self.run_main(self.at / name, self.at / "good.png", "--out", self.at / "out")
            self.assertEqual((name, code), (name, 2))
            self.assertIn("NOT COMPARED", text)
        self.assertEqual(self.run_main(self.at, self.at / "good.png", "--out", self.at / "out")[0], 2)

    def test_pictures_stay_private(self):
        (self.at / "a.bmp").write_bytes(bmp(scene(200, 120)))
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            self.run_main(self.at / "a.bmp", self.at / "a.bmp", "--out", ROOT / "docs")
        self.assertFalse((ROOT / "docs/a.bmp").exists())


if __name__ == "__main__":
    unittest.main()
