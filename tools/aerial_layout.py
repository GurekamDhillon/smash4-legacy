"""Optional physical command audit for the US v304 image.

The index gives instruction boundaries, never branch outcomes. It cannot
authorize an opcode for the timer parser or establish gameplay timing.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from collections import Counter
from hashlib import sha256
import json
import math
import struct

import hero_moves as moves
from hero_moves import need


TABLE_OFFSET = 46_604_228
COUNT = 584
TABLE_SHA = "14dc1dd8f048811fb00c79bea14674b15606ccc7fd0b3d5aac0dafe350b929e8"
NODE, REF, MII, START = 0xA1B6E607, 0xAC811479, 0x5143DD2A, 0x15F0023E
KNOWN = set(moves.LINEAR) | {moves.SET_LOOP, moves.GOTO}
FAMILIES = {NODE: "six_words", MII: "one_word", START: "three_words"}


def table(raw):
    need(len(raw) == COUNT * 12, "short width or index table")
    widths = struct.unpack_from(f">{COUNT}I", raw)
    idx = list(struct.iter_unpack(">II", raw[4*COUNT:]))
    need(all(idx[i-1][0] < idx[i][0] for i in range(1, COUNT)), "unordered command IDs")
    need({j for k, j in idx} == set(range(COUNT)), "ambiguous width index")
    sizes = {k: widths[j] for k, j in idx}
    need(all(sizes.get(k) == w for k, w in moves.LINEAR.items())
         and sizes.get(moves.SET_LOOP) == sizes.get(moves.GOTO) == 2, "known width mismatch")
    need(sha256(raw).hexdigest() == TABLE_SHA, "unsupported command table")
    return sizes


def walk(body, sizes):
    """Step through each command once in file order. No branch following."""
    offset, rows = 0, []
    while offset < len(body):
        need(len(body) - offset >= 4, "partial word")
        op, = struct.unpack_from(">I", body, offset)
        n = sizes.get(op, 0)
        need(n > 0, "unknown or zero-width command")
        end = offset + 4*n
        need(end <= len(body), "truncated command")
        need((op == moves.END) == (end == len(body)), "unexpected terminator")
        rows.append((op, struct.unpack_from(f">{n-1}I", body, offset+4)))
        offset = end
    need(rows and rows[-1][0] == moves.END, "no terminator")
    return rows


def anchors(sizes, archive, labels):
    """Use only linked archive paths from the title index and a pinned label export."""
    keys, ops, total = set(), set(), 0
    scripts = {}
    for r in labels:
        name, key = r["file"], r["hash"]
        path = name.removeprefix("data/")
        need(name.startswith("data/fighter/szerosuit/script/animcmd/") and path in archive.files
             and type(key) is int and (path, key) not in keys, "missing or duplicate command label")
        keys.add((path, key))
        if path not in scripts:
            scripts[path] = moves.scripts(archive.read(path))
        seq = walk(scripts[path][key], sizes)
        need(len(seq) == len(r["commands"]), "reference command count")
        for (k, args), label in zip(seq, r["commands"]):
            need("(" in label and label.endswith(")") and (k == moves.END) == (label == "Script_End()")
                 and len(args) == (0 if label.endswith("()") else 1 + label.count(",")), "label mismatch")
            ops.add(k)
            total += 1
    need(total, "missing references")
    return dict(scripts=len(keys), commands=total, distinct_ids=len(ops))


def link(seq):
    """Count forward links without treating differing coordinates as equal."""
    result = Counter()
    for i, (op, _) in enumerate(seq):
        if op != NODE or i and seq[i-1][0] == NODE:
            continue
        need(i > 0 and seq[i-1][0] in (moves.ABS, moves.DURATION), "unknown group prefix")
        j = i
        while j < len(seq) and seq[j][0] == NODE:
            j += 1
        need(j+2 < len(seq) and seq[j][0] == REF and seq[j+1][0] == moves.ABS, "missing reference or timer")
        p = j+2
        if seq[p] == (moves.SET[0], (moves.SET[1],)):
            p += 1
        hits = {}
        while p < len(seq) and seq[p][0] in moves.HITBOX_WIDTHS:
            hit = seq[p][1]
            need(len(hit) >= 12 and hit[0] not in hits, "ambiguous hitbox")
            hits[hit[0]] = hit
            p += 1
        seen = set()
        for _, entry in seq[i:j]:
            need(len(entry) == 5 and entry[0] not in seen and entry[0] in hits, "missing or repeated ID")
            seen.add(entry[0])
            hit = hits[entry[0]]
            need(entry[1] == hit[2], "different bone")
            for xyz in (entry[2:], hit[9:12]):
                need(all(math.isfinite(v) for v in struct.unpack(">fff", struct.pack(">III", *xyz))),
                     "nonfinite coordinate")
            result["id_and_bone"] += 1
            result["equal_xyz" if entry[2:] == hit[9:12] else "different_xyz"] += 1
        result["groups"] += 1
        result["additional_hits"] += len(hits)-len(seen)
    return result


def group(actor, seq):
    extra = {k for k, args in seq} - KNOWN
    if not extra or not extra <= FAMILIES.keys():
        return "other"
    if MII in extra:
        need(actor in ("miifighter", "miigunner", "miiswordsman") and extra == {MII}
             and len(seq) >= 5 and [i for i, x in enumerate(seq) if x[0] == MII] == [len(seq)-4]
             and seq[-4][1] == () and seq[-5][0] in (moves.REMOVE_ALL, 0x23A9AC4B)
             and seq[-3][0] in (moves.WAIT, moves.ABS)
             and seq[-2] == (moves.CLEAR[0], (moves.CLEAR[1],)), "unverified Mii suffix")
    if START in extra:
        need(actor in ("pit", "pitb") and seq[0][0] == START and seq[0][1] in ((0, 0), (0, 1))
             and all(k != START for k, args in seq[1:]), "unverified prefix")
    return "+".join(FAMILIES[k] for k in sorted(extra))


class Layout:
    def __init__(self, image, ref, original, current, labels):
        with image.open("rb") as f:
            f.seek(TABLE_OFFSET)
            self.sizes = table(f.read(COUNT*12))
        old = moves.bindings.read(ref/"reports/source-acmd-commands.json", 4 << 20)
        need(sha256(old).hexdigest() == "10c281bf1bc368025b59795ccd7f809ab6988915566a9ab434a29824d2d5e919",
             "unsupported original reference")
        self.counts = Counter()
        self.groups = Counter()
        self.links = Counter()
        self.flags = Counter()
        self.report = dict(verified_width_entries=len(self.sizes),
                           labels_original=anchors(self.sizes, original, json.loads(old)),
                           labels_update=anchors(self.sizes, current, labels),
                           physical_counts=self.counts, extra_command_families=self.groups,
                           six_word_records=self.links, physical_markers=self.flags, gameplay_accepted=False)

    def add(self, actor, old, new):
        if old:
            self.counts["base_commands"] += len(walk(old[0], self.sizes))
            self.counts["base_bodies"] += 1
        seq = walk(new[0], self.sizes)
        self.counts["update_bodies"] += 1
        self.counts["update_commands"] += len(seq)
        if new[3]["commands"] is not None:
            return
        self.counts["incomplete_bodies"] += 1
        self.counts["incomplete_commands"] += len(seq)
        key = group(actor, seq)
        self.groups[key] += 1
        if key == "other":
            return
        self.links.update(link(seq))
        flags = tuple(k for k, args in seq if k in (moves.SET[0], moves.CLEAR[0]) and args == (moves.SET[1],))
        need(flags in ((moves.SET[0], moves.CLEAR[0]), (moves.SET[0],)), "unexpected physical flag order")
        self.flags["set_and_clear" if len(flags) == 2 else "set_only"] += 1
        self.flags["with_loop"] += any(k in (moves.SET_LOOP, moves.GOTO) for k, args in seq)
