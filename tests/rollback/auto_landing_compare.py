"""Cross-check two Legacy processes and one stock run of auto_landing_match."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
from pathlib import Path


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def read(path, mode):
    raw = path.read_bytes()
    rows = raw.decode("ascii").splitlines()
    require(len(rows) == 609, f"{mode} row count")
    end = rows.pop().split()
    require(len(end) == 9 and end[:6] == ["COMPLETE", mode, "608", "forward", "224", "replay"]
            and 10 <= int(end[6]) <= 32 and end[7:] == ["divergent", "predictions"], f"{mode} footer")
    legacy = mode != "stock"
    windows = [10, 10] if not legacy else [int(x) for x in mode.split(",")]
    data = {}
    for fast in (0, 1):
        for lead in (-1, 0, 1, 5):
            for frame in range(76):
                row = rows[len(data)].split()
                key = (fast, lead, frame)
                require(len(row) == 13 and row[0] == "row" and tuple(map(int, row[1:4])) == key, key)
                require(all(len(h) == 16 and 0 <= int(h, 16) < 1 << 64 for h in row[9:]), key)
                require(int(row[8]) > 0, key)
                states = tuple(map(int, row[4:8]))
                for i in range(2):
                    contact = ((38, 26) if fast else (52, 35))[i]
                    act = contact + ((7, 8) if legacy else (14, 16))[i]
                    jump = 0 <= lead <= windows[i]
                    takeoff = act + (5, 4)[i]
                    pair = states[2*i:2*i+2]
                    if frame < (5, 4)[i]:
                        want = (10, 24)
                    elif frame < (25, 17)[i]:
                        want = (11, 26)
                    elif frame < contact:
                        want = (52, 104)
                    elif frame < act:
                        want = (24, 109)
                    elif jump and frame < takeoff:
                        want = (10, 24)
                    elif jump and frame == takeoff:
                        want = (11, 26)
                    elif not jump and frame == act:
                        want = (24, 109)
                    else:
                        continue
                    require(pair == want, (mode, key, i, want, pair))
                data[key] = tuple(row[4:])
    return data, hashlib.sha256(raw).hexdigest()


def compare(stock, left, right):
    control, s = read(stock, "stock")
    a, x = read(left, "0,10")
    b, y = read(right, "10,0")
    require(len({s, x, y}) == 3, "duplicate evidence")
    matched = 0
    for key, v in a.items():
        fast, lead, t = key
        if lead in (-1, 0) or t < (34 if fast else 43) - lead:
            require(v == b[key], (key, "unexpected pre-input divergence"))
            matched += 1
        if lead == -1 and t <= (26 if fast else 35):
            require(v[:5] == control[key][:5], (key, "changed pre-landing behavior"))
    for mode, digest in zip(("stock", "0,10", "10,0"), (s, x, y)):
        print(mode, digest)
    print("PASS 3 x 608 forward rows, 3 x 224 replay steps,", matched, "common Legacy rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stock", "left", "right"):
        parser.add_argument(name, type=Path)
    paths = parser.parse_args()
    compare(paths.stock, paths.left, paths.right)
