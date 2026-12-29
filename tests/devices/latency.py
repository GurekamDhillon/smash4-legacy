"""Compare two private switch-to-photon edge exports. No controller or display access.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "release"))
from shootout import need, percentile

FIELDS = "game revision capture probe controller display refresh_mHz action trial press_us photon_us".split()


def read(path, game):
    with path.open(encoding="utf-8-sig", newline="") as f:
        rows = csv.reader(f, strict=True)
        need(next(rows, None) == FIELDS, "wrong capture header")
        identity = None
        previous = -1
        times = Counter()
        for n, row in enumerate(rows, 1):
            need(len(row) == len(FIELDS) and all(x.strip() == x and x for x in row), "invalid row")
            need(row[0] == game and re.fullmatch("[a-f0-9]{40}", row[1]), "wrong game or revision")
            need(all(re.fullmatch("[0-9]+", row[i]) for i in (6, 8, 9, 10)), "integer expected")
            need(int(row[6]) > 0 and int(row[8]) == n, "invalid refresh or missing trial")
            if identity is None:
                identity = row[:8]
            need(row[:8] == identity, "setup changed during capture")
            press, photon = map(int, row[-2:])
            need(previous < press < photon, "overlapping or reversed edges")
            previous = photon
            times[photon - press] += 1
        count = sum(times.values())
        need(count >= 30, "collect at least 30 complete presses")
        hist = [list(item) for item in sorted(times.items())]
        return identity, dict(presses=count, button_us=hist,
                              p50=percentile(hist, 50, count), p95=percentile(hist, 95, count),
                              worst=hist[-1][0])


def compare(mu, s4):
    need(not mu.samefile(s4), "capture reused")
    a, ref = read(mu, "mu")
    b, new = read(s4, "s4")
    need(a[2] != b[2] and a[1] != b[1], "capture or revision reused")
    need(a[3:] == b[3:] and ref["presses"] == new["presses"], "unmatched setup or count")
    return dict(mu=ref, s4=new, device_accepted=False,
                delta_us={k: new[k] - ref[k] for k in ("p50", "p95", "worst")},
                comparison=dict(referenceRevision=a[1], revision=b[1], presses=new["presses"],
                                muP95Us=ref["p95"], s4P95Us=new["p95"]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mu", type=Path)
    parser.add_argument("s4", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(compare(args.mu, args.s4), indent=2))
    except (OSError, csv.Error, ValueError) as e:
        parser.error(str(e))
