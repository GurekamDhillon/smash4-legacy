"""Does cross_f.rpx keep sized function symbols (.symtab)? If yes, function boundaries are given, not guessed.

    python check_symtab.py "<update folder>/code/cross_f.rpx"

Reads only. Python 3.9+, no packages.
"""
import struct, sys, zlib

def main(path):
    d = open(path, "rb").read()
    if d[:4] != b"\x7fELF": sys.exit("not an RPX file")
    table = struct.unpack(">I", d[0x20:0x24])[0]; size, count, names = struct.unpack(">HHH", d[0x2E:0x34]); secs = []
    for i in range(count):
        h = struct.unpack(">10I", d[table + i * size:table + i * size + 40]); body = d[h[4]:h[4] + h[5]] if h[1] != 8 else b""
        if h[2] & 0x08000000 and body: body = zlib.decompress(body[4:])
        secs.append((h, body))
    st = secs[names][1]; name = lambda h: st[h[0]:st.index(b"\0", h[0])].decode()
    text = [(h[3], len(b)) for h, b in secs if name(h) == ".text"][0]
    tabs = [(h, b) for h, b in secs if h[1] == 2]
    if not tabs: print("NO symbol table: functions must be found by analysis"); return
    for h, b in tabs:
        funcs = sorted({(v, s) for _, v, s, info, _, sec in struct.iter_unpack(">IIIBBH", b) if info & 15 == 2 and s and text[0] <= v < text[0] + text[1]})
        named = sum(1 for n, _, s, info, _, _ in struct.iter_unpack(">IIIBBH", b) if info & 15 == 2 and s and n)
        cover = 0; end = text[0]; overlap = 0
        for v, s in funcs:
            if v < end: overlap += 1
            cover += max(0, v + s - max(v, end)); end = max(end, v + s)
        print("%d symbols, %d sized functions in .text (%d with a name)" % (len(b) // 16, len(funcs), named))
        print("they cover %.2f%% of .text, %d overlaps" % (100 * cover / text[1], overlap))

if __name__ == "__main__":
    main(sys.argv[1]) if len(sys.argv) == 2 else sys.exit(__doc__)
