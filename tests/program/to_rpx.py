"""Turns the linked test program into an RPX like the console's: packed sections, relocations, sized
symbols without names, imports far away. --stripped leaves out the symbols, to test finding functions.
SPDX-License-Identifier: GPL-3.0-or-later"""
import pathlib, struct, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
from rpx_builder import Builder

src, dst = sys.argv[1:3]
stripped = "--stripped" in sys.argv
d = pathlib.Path(src).read_bytes()
entry, table = struct.unpack(">I", d[24:28])[0], struct.unpack(">I", d[32:36])[0]
size, count, names = struct.unpack(">HHH", d[46:52])
heads = [struct.unpack(">10I", d[table + i * size:table + i * size + 40]) for i in range(count)]
text = lambda s, o: d[heads[s][4] + o:d.index(b"\0", heads[s][4] + o)].decode()
b, moved, shift = Builder(), {}, {}
FAR = {".fimport_testlib": 0xC0000000, ".dimport_testlib": 0xC1000000, ".fimport_coreinit": 0xC2000000, ".dimport_coreinit": 0xC3000000, ".fimport_nn_save": 0xC4000000,
       ".fimport_gx2": 0xC5000000,
       ".fimport_vpad": 0xC6000000,
       ".fimport_padscore": 0xC7000000,
       ".fimport_nn_hpad": 0xC8000000,
       ".fimport_proc_ui": 0xC9000000,
       ".fimport_snd_core": 0xC9100000, ".fimport_snd_user": 0xC9200000, ".fimport_zlib125": 0xC9300000, ".fimport_nn_act": 0xC9400000, ".fimport_nn_ac": 0xC9500000, ".fimport_nn_acp": 0xC9600000, ".fimport_nn_aoc": 0xC9700000, ".fimport_nn_boss": 0xC9800000, ".fimport_nn_fp": 0xC9900000, ".fimport_nn_ndm": 0xC9A00000, ".fimport_nn_nfp": 0xC9B00000, ".fimport_nn_olv2": 0xC9C00000, ".fimport_nn_temp": 0xC9D00000, ".fimport_nn_uds": 0xC9E00000, ".fimport_nsysnet": 0xC9F00000, ".fimport_nlibcurl": 0xCA000000, ".fimport_h264": 0xCA100000, ".fimport_mic": 0xCA200000, ".fimport_dmae": 0xCA300000, ".fimport_sysapp": 0xCA400000}
for i, h in enumerate(heads):
    n = text(names, h[0])
    if h[2] & 2 and h[1] in (1, 8):
        far = FAR.get(n)
        data = b"" if h[1] == 8 else d[h[4]:h[4] + h[5]]
        moved[i] = b.section(n, 0x80000002 if far else h[1], h[2], far or h[3], data, size=h[5])
        shift[i] = (far - h[3]) if far else 0
symtab = next(i for i, h in enumerate(heads) if h[1] == 2)
index = {0: 0}
for k in range(1, heads[symtab][5] // 16):
    n, v, s, info, _, sec = struct.unpack(">IIIBBH", d[heads[symtab][4] + k * 16:heads[symtab][4] + k * 16 + 16])
    if sec in moved:
        far = shift[sec]
        if stripped and info & 15 == 2:
            info = info & 0xF0
        index[k] = b.symbol(text(heads[symtab][6], n) if far and info & 15 != 3 else "", (v + far) & 0xFFFFFFFF, s, info, moved[sec])
    elif sec == 0:                                   # an optional function that is absent
        index[k] = b.symbol("", 0, 0, info, 0)
for k in range(1, heads[symtab][5] // 16):           # a function the console calls by name before the entry
    n, v = struct.unpack(">II", d[heads[symtab][4] + k * 16:heads[symtab][4] + k * 16 + 8])
    if text(heads[symtab][6], n) == "__preinit_user":
        b.section(".fexports", 0x80000001, 0, 0, struct.pack(">IIII", 1, 0, v, 16) + b"__preinit_user\0\0")
rel = [(i, h) for i, h in enumerate(heads) if h[1] == 4 and h[7] in moved]
for i, h in rel:
    out = bytearray()
    for o in range(h[4], h[4] + h[5], 12):
        site, info, add = struct.unpack(">IIi", d[o:o + 12])
        out += struct.pack(">IIi", site, index[info >> 8] << 8 | info & 255, add)
    b.section(text(names, h[0]), 4, 0, 0, bytes(out), len(b.sections) + (len(rel) - rel.index((i, h))), moved[h[7]], 12)
b.write(dst, entry)
