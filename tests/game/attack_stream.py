"""Private script-to-host replay. Never exports game files or certifies play."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from hero_hitboxes import bindings, compare, decode, ground, need, roster, scripts


def mask(fields):
    # Independent line distance via cross product, with endpoint clamping.
    a = tuple(fields[k] for k in "XYZ")
    b = tuple(fields.get(k+"2", fields[k]) for k in "XYZ")
    dx, dy, dz = (v-u for u, v in zip(a, b))
    length = dx*dx + dy*dy + dz*dz
    result = 0
    for side in (-1, 1):
        for y in (-6, 0, 6):
            for z in (-9, -3, 0, 3, 9):
                i, j, k = -2*side-a[0], y-fields["Bone"]%3-a[1], z-side-a[2]
                projection = i*dx + j*dy + k*dz
                if projection <= 0:
                    distance = i*i+j*j+k*k
                elif projection >= length:
                    distance = (i-dx)**2+(j-dy)**2+(k-dz)**2
                else:
                    distance = ((j*dz-k*dy)**2+(k*dx-i*dz)**2+(i*dy-j*dx)**2)/length
                result = result*2 + (distance <= (fields["Size"]+1.5)**2)
    return result


def encode(events):
    yield f"{len(events)} {events[-1][0]}"
    for tick, kind, f in events:
        if kind == "Delete_Hitbox":
            yield f"{tick} 1 {f}"
        elif f is None:
            yield f"{tick} 2"
        else:
            coords = [f[x] for x in "XYZ"] + [f.get(x+"2", f[x]) for x in "XYZ"]
            yield " ".join(map(str, [tick, 0, f["ID"], f["Bone"], f["Damage"], f["Size"], *coords]))


def verify(events, intervals, output, counts):
    pending = iter(enumerate(events))
    event = next(pending, None)
    slots = {}
    eligible = False
    for tick in range(1, events[-1][0]+1):
        while event and event[1][0] == tick:
            index, (_, kind, f) = event
            if kind == "Delete_Hitbox":
                del slots[f]
                counts["selective"] += 1
            elif f is None:
                slots.clear()
            else:
                slots[f["ID"]] = (index, mask(f))
            event = next(pending, None)
        need(bool(slots) == any(a <= tick < b for a, b in intervals), "window mismatch")
        expected = [len(slots)]
        for slot, (index, hits) in sorted(slots.items()):
            expected.extend([slot, index, hits])
            damage = events[index][2]["Damage"]
            eligible |= 1 <= damage <= 100 and damage.is_integer()
            counts["overlaps"] += hits.bit_count()
            counts["probes"] += 30
        need(next(output, None) == " ".join(map(str, expected)), "tick or geometry mismatch")
        counts["ticks"] += 1
    need(not slots and event is None, "unfinished timeline")
    need(next(output, None) == ("replayed" if eligible else "skipped"), "impact replay")
    counts["restores"] += 4*eligible
    counts["scripts"] += 1
    counts["intervals"] += len(intervals)


def run(args):
    dump = roster.Dump(args.game, args.update)
    roster.course()
    report = json.loads(bindings.read(args.reference/"reports/source-ticks.json", 12 << 20),
                        object_pairs_hook=bindings.unique)
    cases, counts = [], Counter()
    for actor in roster.outfits.NAMES:
        evidence = {}
        ground.fighter(dump, actor, evidence, args.reference)
        commands = scripts(dump.read(f"fighter/{actor}/script/animcmd/body/game.bin"))
        anchors = {v.lower(): v for v in ground.ANCHORS} if actor == bindings.ACTOR else {}
        for label, intervals in evidence[actor]["intervals"].items():
            events = decode(commands[zlib.crc32(label.encode("ascii"))])
            need(events, "empty script")
            if label in anchors:
                ticks = report["motions"][anchors[label]]["variants"]["default"]["ticks"]
                counts["independent_checks"] += compare(events, ticks)[1]
                counts["anchors"] += 1
            cases.append((events, intervals))
    need(counts["anchors"] == len(ground.ANCHORS), "missing source labels")
    stream = [str(len(cases))]
    for events, _ in cases:
        stream.extend(encode(events))
    proc = subprocess.run([args.runner.resolve()], input="\n".join(stream)+"\n",
                          stdout=subprocess.PIPE, text=True, timeout=60, check=True)
    output = iter(proc.stdout.splitlines())
    for events, intervals in cases:
        verify(events, intervals, output, counts)
    need(next(output, None) is None and 0 < counts["overlaps"] < counts["probes"]
         and counts["selective"] and counts["restores"], "missing coverage or trailing output")
    return dict(counts, synthetic_poses=True, gameplay_accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("game", "update", "reference", "runner"):
        parser.add_argument("--"+arg, type=Path, required=True)
    print(json.dumps(run(parser.parse_args()), sort_keys=True))
