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
CALL = 0xFA1BC28A
CALL_ANCHORS = {0x06690ABA: 0x7EFCFF98, 0x14B86FF8: 0x36783DB2}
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


def verify_calls(scripts, labels, sizes):
    """Two whole, independently named ZSS calls with local game.bin targets."""
    need(sizes.get(CALL) == 2, "unexpected call width")
    for source, target in CALL_ANCHORS.items():
        path = moves.bindings.BODY + "/game.bin"
        rows = [r["commands"] for r in labels if r["file"] == path and r["hash"] == source]
        need(rows == [[f"External_Subroutine(Unknown=0x{target:X})", "Script_End()"]]
             and scripts.get(source) == struct.pack(">III", CALL, target, moves.END)
             and target in scripts and len(walk(scripts[target], sizes)) > 1,
             "unverified external subroutine")


def call_evidence(body, scripts, sizes):
    """Model a single level of local dispatch, without approving execution.

    A key match in the same directory doesn't prove which table is selected
    at runtime. Keep the original unresolved trace and never add CALL to LINEAR.
    """
    seq = walk(body, sizes)
    if not any(op == CALL for op, _ in seq):
        return None
    result = dict(sites=[], hypothetical_commands=None, runtime_verified=False)
    expanded = bytearray()
    pos = 0
    complete = all(op == CALL or op in moves.LINEAR and op not in (moves.DURATION, moves.CHANGE_DAMAGE)
                   for op, _ in seq)
    for op, args in seq:
        end = pos + 4*(1+len(args))
        if op != CALL:
            chunk = body[pos:end]
        else:
            need(len(args) == 1, "unexpected call operands")
            target = scripts.get(args[0])
            site = dict(word=pos//4, key=f"{args[0]:08x}", local=target is not None)
            result["sites"].append(site)
            need(len(result["sites"]) <= 16, "excessive call expansion")
            if target is None:
                complete = False
                pos = end
                continue
            need(0 < len(target) <= 4096, "excessive call expansion")
            nested = walk(target, sizes)
            site["instructions"] = len(nested)-1
            # No nested control flow, duration changes, flag writes, absolute
            # timers or cross-call slot assumptions. Only two leaf shapes.
            ops = [k for k, _ in nested[:-1]]
            if ops == [0xF13BFE8D]*8:
                site["leaf"] = "bone_modes"
            elif (ops == [0xB738EABD]*2 + [moves.WAIT, moves.REMOVE_ALL]
                  and nested[2][1] == (0x3F800000,)):
                site["leaf"] = "hitboxes_wait_remove"
            else:
                complete = False
                pos = end
                continue
            chunk = target[:-4]
        need(len(expanded) + len(chunk) <= 65536, "excessive call expansion")
        expanded.extend(chunk)
        pos = end
    if complete:
        result["hypothetical_commands"] = moves.flag13_commands(expanded)
    return result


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


def link(seq, *, records=None):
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
        first_hit = p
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
        if records is not None:
            # Slots can be reused in a later group. Match groups in file order,
            # including their adjacent timers, reference, flag and hit layout.
            context = (seq[i-1], tuple(seq[j:first_hit]),
                       tuple((op, args[0], args[2]) for op, args in seq[first_hit:p]),
                       tuple(entry[:2] for _, entry in seq[i:j]))
            pairs = tuple((entry[2:], hits[entry[0]][9:12]) for _, entry in seq[i:j])
            records.append((context, pairs))
    return result


def compare_nodes(current, previous):
    """Compare paired XYZ words only. No claim about the NODE handler or timing."""
    new, old = [], []
    result = dict(update=link(current, records=new), alignment="update_only", runtime_verified=False)
    need(new, "missing six-word records")
    if previous is None:
        return result
    result["base"] = link(previous, records=old)
    if [ctx for ctx, _ in old] != [ctx for ctx, _ in new]:
        result["alignment"] = "different_context"
        return result
    result["alignment"] = "aligned"
    changes, mismatches = Counter(), Counter()
    categories = {(False, False): "unchanged", (True, True): "both",
                  (True, False): "node_only", (False, True): "hit_only"}
    for (_, before), (_, after) in zip(old, new, strict=True):
        for (node, hit), (new_node, new_hit) in zip(before, after, strict=True):
            category = categories[node != new_node, hit != new_hit]
            changes[category] += 1
            if node == hit and new_node != new_hit:
                mismatches[category] += 1
    result["xyz_changes"] = changes
    result["new_xyz_mismatches"] = mismatches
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
        previous = None
        if old:
            previous = walk(old[0], self.sizes)
            self.counts["base_commands"] += len(previous)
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
        comparison = compare_nodes(seq, previous) if key == "six_words" else None
        self.links.update(comparison["update"] if comparison else link(seq))
        flags = tuple(k for k, args in seq if k in (moves.SET[0], moves.CLEAR[0]) and args == (moves.SET[1],))
        need(flags in ((moves.SET[0], moves.CLEAR[0]), (moves.SET[0],)), "unexpected physical flag order")
        self.flags["set_and_clear" if len(flags) == 2 else "set_only"] += 1
        self.flags["with_loop"] += any(k in (moves.SET_LOOP, moves.GOTO) for k, args in seq)
        return comparison
