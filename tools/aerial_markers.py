"""Inspect flag operands in unresolved physical scripts, never execution time.

The current clip length and signed action field are comparison points only.
Keep each request at its original word offset, even after an opaque command.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from collections import Counter
import struct

import aerial_layout as layout
import hero_moves as moves
from hero_moves import need


def whole(args):
    need(len(args) == 1, "invalid timer width")
    value, = struct.unpack(">f", struct.pack(">I", args[0]))
    need(value.is_integer() and 1 <= value <= 1024, "invalid timer operand")
    return int(value)


def request(seq, words, i):
    command = "set" if seq[i][0] == moves.SET[0] else "clear"
    result = dict(command=command, word=words[i])
    if i == 0:
        return dict(result, kind="entry")
    prev, args = seq[i-1]
    if prev == moves.ABS:
        return dict(result, kind="frame", requested=whole(args), timer_word=words[i-1])
    if prev == moves.WAIT:
        return dict(result, kind="wait", relative=whole(args), timer_word=words[i-1])
    # Only these two exact, straight-line patterns have nonadjacent evidence.
    # Never scan backward across unknown commands or borrow another flag.
    if command == "set" and i >= 2 and prev == layout.REF and seq[i-2][0] == moves.ABS:
        return dict(result, kind="frame_with_intervening", requested=whole(seq[i-2][1]),
                    timer_word=words[i-2], intervening=["attack_reference"])
    if (command == "clear" and i >= 3 and prev == moves.CLEAR[0] and args != (moves.CLEAR[1],)
            and seq[i-2][0] == moves.REMOVE_ALL and seq[i-3][0] == moves.ABS):
        return dict(result, kind="frame_with_intervening", requested=whole(seq[i-3][1]),
                    timer_word=words[i-3], intervening=["remove_all", "clear_other_flag"])
    return dict(result, kind="unresolved", preceding_opcode=f"{prev:08x}")


def scan(seq):
    """Read flag instructions only. A rate change never becomes elapsed time."""
    words, markers, descending = [], [], []
    pos, cursor = 0, None
    for i, (op, args) in enumerate(seq):
        words.append(pos)
        if (op, *args) in (moves.SET, moves.CLEAR):
            markers.append(request(seq, words, i))
        if op not in moves.LINEAR:
            cursor = None  # Includes loop boundaries and every unknown instruction.
        elif op == moves.ABS:
            value = whole(args)
            if cursor is not None and value < cursor:
                descending.append(dict(word=pos, earlier_request=cursor, request=value))
            cursor = value
        elif op == moves.WAIT and cursor is not None:
            cursor += whole(args)
        pos += 1+len(args)
    return dict(markers=markers, descending_requests=descending)


def without_offsets(markers):
    return [{k: v for k, v in event.items() if k not in ("word", "timer_word")} for event in markers]


class MarkerAudit:
    """One clip directory at a time. Keep detailed evidence in the private row."""
    def __init__(self, current, sizes):
        self.current, self.sizes = current, sizes
        self.actor, self.frames = None, {}
        self.counts, self.kinds, self.mii = Counter(), Counter(), Counter()
        self.report = dict(counts=self.counts, marker_kinds=self.kinds, mii_clear_operands=self.mii,
                           runtime_verified=False)

    def clip(self, actor, side):
        if self.actor != actor:
            path = f"fighter/{actor}/motion/body/main.pac"
            _, stored, full, _ = self.current.files[path]
            need(0 < stored <= 24 << 20 and 0 < full <= 24 << 20, "invalid motion pack length")
            frames = {}
            moves.animation_names(self.current.read(path), frame_counts=frames)
            self.actor, self.frames = actor, frames
        name = ("fit"+actor+"bodymainc05attackair"+side+".omo").encode("ascii")
        values = self.frames.get(name, [])
        need(len(values) == 1 and type(values[0]) is int and values[0] > 0, "invalid or ambiguous attack clip")
        return values[0]

    def add(self, actor, side, old, new):
        body, _, fields, check = new
        need(check["commands"] is None, "expected unresolved script")
        seq = layout.walk(body, self.sizes)
        result = scan(seq)
        markers = result["markers"]
        if layout.group(actor, seq) == "one_word":
            # This suffix can affect playback. Even adjacent FRAME and WAIT
            # operands cannot establish whether or when the clear executes.
            stop = sum(1+len(args) for _, args in seq[:-4])
            trace = check.get("incomplete", {})
            need(trace.get("unsupported_opcode") == f"{layout.MII:08x}" and trace.get("stop_word") == stop
                 and [m["command"] for m in markers] == ["set", "clear"]
                 and markers[-1]["kind"] in ("frame", "wait")
                 and not any(op in (moves.SET_LOOP, moves.GOTO) for op, _ in seq), "Mii suffix disagreement")
            result.update(rate_word=stop, dynamic_timing_unresolved=True)
            self.mii[markers[-1]["kind"]] += 1
        if old is not None:
            previous = scan(layout.walk(old[0], self.sizes))["markers"]
            result["same_base_markers"] = previous == markers
            result["same_base_operands"] = without_offsets(previous) == without_offsets(markers)
            self.counts["compared_to_base"] += 1
            self.counts["changed_marker_records"] += int(not result["same_base_markers"])
            self.counts["changed_operands"] += int(not result["same_base_operands"])

        frames, field = self.clip(actor, side), fields[2]
        need(type(field) is int and -128 <= field <= 127, "invalid action field")
        requested = [m for m in markers if "requested" in m]
        result["clip_frames"] = frames
        result["requests_after_clip"] = [m["word"] for m in requested if m["requested"] > frames]
        if field > 0:
            result["requests_after_field"] = [m["word"] for m in requested if m["requested"] > field]
        self.counts["bodies"] += 1
        self.kinds.update(m["command"]+"_"+m["kind"] for m in markers)
        self.counts["no_clear"] += int(not any(m["command"] == "clear" for m in markers))
        for name in ("requests_after_clip", "requests_after_field", "descending_requests"):
            self.counts[name] += int(bool(result.get(name)))
        return result
