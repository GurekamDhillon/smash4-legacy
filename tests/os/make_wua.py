"""Packs a folder into a .wua, so the tests need no game file.   make_wua.py <folder> <out.wua>
Every third full block is left unpacked, as the real tool does when packing gains nothing. Without the Python
module `zstandard` all of them are. SPDX-License-Identifier: GPL-3.0-or-later"""
import hashlib, pathlib, struct, sys
try:
    import zstandard
except ImportError:
    zstandard = None
root, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
names, name_at, data, nodes = bytearray(), {}, bytearray(), [None]
def name(s):
    if s not in name_at:
        name_at[s] = len(names)
        b = s.encode()
        names.extend((bytes([len(b)]) if len(b) < 128 else bytes([len(b) & 127 | 128, len(b) >> 7])) + b)
    return name_at[s]
queue = [(0, root)]
while queue:
    at, folder = queue.pop(0)
    kids, first = sorted(folder.iterdir(), key=lambda p: p.name.lower()), len(nodes)
    nodes[at] = struct.pack(">IIII", 0x7FFFFFFF if at == 0 else name(folder.name), first, len(kids), 0)
    for k in kids:
        nodes.append(None)
        if k.is_dir():
            queue.append((len(nodes) - 1, k))
        else:
            b = k.read_bytes()
            nodes[-1] = struct.pack(">IIIHH", 0x80000000 | name(k.name), len(data) & 0xFFFFFFFF, len(b) & 0xFFFFFFFF, len(b) >> 32, len(data) >> 32)
            data += b
data += b"\0" * (-len(data) % 65536)
blocks, records = bytearray(), bytearray()
for i in range(0, len(data), 65536):
    b = bytes(data[i:i + 65536])
    p = zstandard.ZstdCompressor(level=6).compress(b) if zstandard and i // 65536 % 3 else b
    if len(p) >= 65536:
        p = b
    if i // 65536 % 16 == 0:
        records += struct.pack(">Q", len(blocks)) + b"\0" * 32
    n = i // 65536 % 16
    records[len(records) - 32 + n * 2:len(records) - 30 + n * 2] = struct.pack(">H", len(p) - 1)
    blocks += p
blocks += b"\0" * (-len(blocks) % 8)
parts, body, table = [bytes(blocks), bytes(records), bytes(names), b"".join(nodes), b"", b""], b"", b""
for p in parts:
    table += struct.pack(">QQ", len(body), len(p))
    body += p
end = struct.pack(">QII", len(body) + 144, 0x61BF3A01, 0x169F52D6)
out.write_bytes(body + table + hashlib.sha256(body + table + b"\0" * 32 + end).digest() + end)
print("packed" if zstandard else "stored", len(data) // 65536, "blocks")
