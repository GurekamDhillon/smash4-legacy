"""Change the colors inside a Smash 4 (Wii U) texture file (NUT) without unpacking it. Needs NumPy.

Only colors change. Sizes, layout, transparency and mipmaps stay, so the file fits where the old one was. The tile layout is
the one in runtime/gfx/surface.h. SPDX-License-Identifier: GPL-3.0-or-later
"""
import struct
from types import SimpleNamespace

import numpy as np

from dump import need

BC1, BC2, BC3, RGBA = 0, 1, 2, 14
SIZE = {BC1: 8, BC2: 16, BC3: 16, RGBA: 4}      # bytes in a 4x4 block, or in a pixel
SPLIT = 1 << 10                                 # a body texture's ID is its fighter, its costume slot and its number
PART = 1 << 7                                   # the same for weapons and other parts, with room for 16 slots


def parse(data, where):
    need(data[:4] == b"NTWU", where, "not a Wii U texture file")
    found, head = [], 16
    for _ in range(struct.unpack_from(">H", data, 6)[0]):
        size, header = struct.unpack_from(">IH", data, head + 8)
        width, height = struct.unpack_from(">HH", data, head + 20)
        start, mips, surface = struct.unpack_from(">III", data, head + 32)
        t = SimpleNamespace(width=width, height=height, form=data[head + 19], start=head + start, mips=head + mips if mips else 0)
        fields = struct.unpack_from(">16I", data, head + surface)
        t.top, small, t.mode, t.swizzle, t.pitch = fields[8], fields[10], fields[12], fields[13], fields[15]
        t.end = t.mips + small if t.mips else t.start + t.top
        t.id_at = data.index(b"GIDX", head, head + header) + 8
        t.id = struct.unpack_from(">I", data, t.id_at)[0]
        need(t.form in SIZE and t.mode in (2, 4), where, "a texture format no fighter of the game uses")
        need(size and max(t.start + t.top, t.end) <= len(data), where, "a texture outside the file")
        found.append(t)
        head += header
    return found


def places(t):
    """Where each block or pixel of the top level starts, as an array of rows."""
    step, unit = 1 if t.form == RGBA else 4, SIZE[t.form]
    y, x = np.mgrid[:(t.height + step - 1) // step, :(t.width + step - 1) // step]
    x0, x1, x2, y0, y1, y2 = (v >> i & 1 for v in (x, y) for i in range(3))
    order = {4: (x0, x1, y0, x2, y1, y2), 8: (x0, y0, x1, x2, y1, y2), 16: (y0, x0, x1, x2, y1, y2)}[unit]
    inside = sum(bit << i for i, bit in enumerate(order)) * unit
    if t.mode == 2:
        return t.start + ((y >> 3) * (t.pitch >> 3) + (x >> 3)) * 64 * unit + inside
    pipe = ((y >> 3) ^ (x >> 3)) & 1 ^ t.swizzle >> 8 & 1
    bank = (((y >> 5) ^ (x >> 3)) & 1 | (((y >> 4) ^ (x >> 4)) & 1) << 1) ^ t.swizzle >> 9 & 3
    offset = inside + (((x >> 5) + (t.pitch >> 5) * (y >> 4)) * 512 * unit >> 3)
    return t.start + (bank << 9 | pipe << 8 | offset & 255 | (offset & ~255) << 3)


def endpoints(blocks):
    """The two colors of each block as 0 to 255, and whether their order means four colors instead of three."""
    raw = blocks[..., 0:4:2].astype(int) | blocks[..., 1:4:2].astype(int) << 8
    colors = np.stack([(raw >> 11) * 255 / 31, (raw >> 5 & 63) * 255 / 63, (raw & 31) * 255 / 31], -1)
    return colors, raw[..., 0] > raw[..., 1]


def shares(blocks, four):
    """How much of the first color each of the 16 pixels has. Black or clear ones have none of either."""
    bits = blocks[..., 4:8].astype(np.uint32) @ (1 << np.arange(0, 32, 8, dtype=np.uint32))
    index = bits[..., None] >> np.arange(0, 32, 2, dtype=np.uint32) & 3
    third = np.where(four, 2 / 3, 1 / 2)[..., None]
    first = np.choose(index, (1., 0., third, np.where(four, 1 / 3, 0)[..., None]))
    return first, np.where(~four[..., None] & (index == 3), 0, 1 - first)


def picture(data, t):
    """The top level as rows of red, green, blue and alpha, 0 to 255."""
    raw = np.frombuffer(data, np.uint8)
    blocks = raw[places(t)[..., None] + np.arange(SIZE[t.form])]
    if t.form == RGBA:
        return blocks.astype(float)
    color = blocks[..., -8:]
    ends, four = endpoints(color)
    first, second = shares(color, four | (t.form != BC1))
    pixels = first[..., None] * ends[..., :1, :] + second[..., None] * ends[..., 1:, :]
    alpha = np.full(first.shape, 255.)
    if t.form == BC2:
        alpha = (blocks[..., :8, None] >> np.array([0, 4]) & 15).reshape(first.shape) * 17.
    elif t.form == BC3:
        a, b = (blocks[..., i, None].astype(float) for i in (0, 1))
        wide = [a, b] + [((7 - i) * a + i * b) / 7 for i in range(1, 7)]
        narrow = [a, b] + [((5 - i) * a + i * b) / 5 for i in range(1, 5)] + [0 * a, 0 * a + 255]
        bits = blocks[..., 2:8].astype(np.uint64) @ (np.uint64(1) << np.arange(0, 48, 8, dtype=np.uint64))
        index = (bits[..., None] >> np.arange(0, 48, 3, dtype=np.uint64) & np.uint64(7)).astype(int)
        alpha = np.choose(index, [np.where(a > b, w, n) for w, n in zip(wide, narrow)])
    rows, columns = first.shape[:2]
    both = np.concatenate([pixels, alpha[..., None]], -1).reshape(rows, columns, 4, 4, 4)
    return both.transpose(0, 2, 1, 3, 4).reshape(rows * 4, columns * 4, 4)[:t.height, :t.width]


def pack(blocks, colors, four, keep_order):
    """Put colors back. Where their order carries meaning it is kept, and the pixels follow a swap."""
    r, g, b = np.moveaxis(colors.clip(0, 255), -1, 0)
    raw = np.rint(r * 31 / 255).astype(int) << 11 | np.rint(g * 63 / 255).astype(int) << 5 | np.rint(b * 31 / 255).astype(int)
    out = blocks.copy()
    if keep_order:
        first, second = raw[..., 0], raw[..., 1]
        swap = np.where(four, first < second, first > second)
        raw = np.where(swap[..., None], raw[..., ::-1], raw)
        # Four colors: 0 and 1 trade places, and so do 2 and 3. Three colors: only 0 and 1 do.
        low = out[..., 4:8] & 0x55
        high = out[..., 4:8] >> 1 & 0x55
        flip = np.where(four[..., None], 0x55, 0x55 & ~high).astype(np.uint8)
        out[..., 4:8] = np.where(swap[..., None], (low ^ flip) | high << 1, out[..., 4:8])
        flat = four & (raw[..., 0] == raw[..., 1])      # both the same now, which would mean three colors
        out[..., 4:8] = np.where(flat[..., None], 0, out[..., 4:8])
    out[..., 0:4:2], out[..., 1:4:2] = raw & 255, raw >> 8
    return out


def recolor(data, t, mask, change):
    """Change this texture in a bytearray. mask has 0 to 1 for each pixel of the top level, change takes and gives colors."""
    raw = np.frombuffer(data, np.uint8)
    at = places(t)[..., None] + np.arange(SIZE[t.form])
    seen = picture(data, t)[..., :3]

    def mix(colors, part):
        return colors + (change(colors) - colors) * part[..., None]

    if t.form == RGBA:
        raw[at[..., :3]] = np.rint(mix(seen, mask).clip(0, 255)).astype(np.uint8)
    else:
        blocks = raw[at[..., -8:]]
        ends, four = endpoints(blocks)
        weights = np.stack(shares(blocks, four | (t.form != BC1)), -2)
        rows, columns = blocks.shape[:2]
        padded = np.pad(mask, ((0, rows * 4 - t.height), (0, columns * 4 - t.width)), "edge")
        inside = padded.reshape(rows, 4, columns, 4).transpose(0, 2, 1, 3).reshape(rows, columns, 1, 16)
        total = weights.sum(-1)
        part = np.where(total > 0, (weights * inside).sum(-1) / np.where(total > 0, total, 1), inside.mean(-1))
        raw[at[..., -8:]] = pack(blocks, mix(ends, part), four, t.form == BC1)
    if not t.mips:
        return
    # The small levels have other layouts. They go by color: what the top level did to it on average.
    sums, counts = np.zeros(4096), np.zeros(4096)
    np.add.at(sums, bucket(seen).ravel(), mask.ravel())
    np.add.at(counts, bucket(seen).ravel(), 1)
    table = np.where(counts > 0, sums / np.maximum(counts, 1), mask.mean())
    count = (t.end - t.mips) // SIZE[t.form]
    small = raw[t.mips:t.mips + count * SIZE[t.form]].reshape(count, -1)
    if t.form == RGBA:
        colors = small[:, :3].astype(float)
        small[:, :3] = np.rint(mix(colors, table[bucket(colors)]).clip(0, 255)).astype(np.uint8)
    else:
        ends, four = endpoints(small[:, -8:])
        small[:, -8:] = pack(small[:, -8:], mix(ends, table[bucket(ends)]), four, t.form == BC1)


def bucket(colors):
    red, green, blue = np.moveaxis((colors / 16).astype(int).clip(0, 15), -1, 0)
    return red << 8 | green << 4 | blue


def model_ids(data, where):
    """Where a model file (NUD) names its textures."""
    need(data[:4] == b"NDP3", where, "not a model file")
    meshes, found = struct.unpack_from(">H", data, 10)[0], set()
    try:
        for mesh in range(meshes):
            parts, start = struct.unpack_from(">HI", data, 0x30 + 0x30 * mesh + 0x2A)
            for part in range(parts):
                for material in struct.unpack_from(">4I", data, start + 0x30 * part + 0x10):
                    if material:
                        textures = struct.unpack_from(">H", data, material + 10)[0]
                        found.update(material + 0x20 + 0x18 * i for i in range(textures))
        need(all(at + 4 <= len(data) for at in found), where, "names a texture outside the file")
    except struct.error:
        need(False, where, "cut short")
    return found


def move(data, places_of_ids, old, new, split=SPLIT):
    """Give the IDs of one costume slot another slot, so both outfits can be on screen. Shared textures keep theirs."""
    for at in places_of_ids:
        value = struct.unpack_from(">I", data, at)[0]
        if value >> 24 == 0x40 and value // split % (64 if split == SPLIT else 16) == old:
            struct.pack_into(">I", data, at, value + (new - old) * split)
