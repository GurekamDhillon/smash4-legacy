"""Made-up game folders for the file test: a base game, its update and an older update that must lose.
SPDX-License-Identifier: GPL-3.0-or-later"""
import pathlib, random, struct, sys, zlib
root = pathlib.Path(sys.argv[1]); r = random.Random(5)
def noise(n, plain):
    return bytes(r.randrange(8) for _ in range(n)) if plain else r.randbytes(n)
base, new, old = root / "0005000010144F00_v0", root / "0005000E10144F00_v304", root / "0005000E10144F00_v32"
want = {}
def put(where, path, data, counts=True):
    p = where / path; p.parent.mkdir(parents=True, exist_ok=True); p.write_bytes(data)
    if counts: want[path] = data
for i, n in enumerate([0, 1, 63, 65535, 65536, 65537, 200001, 1500000, 700000]):
    put(base, "content/Data/File%02d.bin" % i, noise(n, i & 1))
for i in range(60):
    put(base, "content/many/%s_%d.txt" % ("aBcDeF"[i % 6] * (1 + i % 5), i), ("number %d\n" % i).encode())
put(base, "content/long/" + "n" * 200 + ".x", b"long name")
put(base, "meta/meta.xml", b"<old/>"); put(base, "code/app.xml", b"<app/>")
put(old, "content/Data/File01.bin", b"must not be seen", False); put(old, "content/only_old.txt", b"no", False)
put(new, "content/data/file02.BIN", noise(90000, False), False)            # another way of writing the same name
want["content/Data/File02.bin"] = (new / "content/data/file02.BIN").read_bytes()
put(new, "content/Data/new.bin", noise(300000, True)); put(new, "content/patch/deep/er/x", b"new folder"); put(new, "meta/meta.xml", b"<new/>")
m = struct.pack(">I", len(want))
for k, v in sorted(want.items()):
    m += struct.pack(">II", len(v), zlib.crc32(v)) + ("/vol/" + k).encode().ljust(256, b"\0")
put(base, "content/list.bin", m, False)
