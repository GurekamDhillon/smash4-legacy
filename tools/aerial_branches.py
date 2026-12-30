"""Bounded comparison of conditional landing markers in the v304 script audit.

Model two-way, forward, non-nested If_Bit_is_Set blocks. Separately inspect
Villager's repeated three-arm physical shape with an unnamed selector.
This is static evidence, never a substitute for the live actor trace.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from itertools import product

from aerial_layout import walk, moves, need

IF_BIT, YES, NO = 0xA21BC6EA, 0xA5BD4F32, 0x895B9275
ALLOWED = {moves.ABS, moves.WAIT, moves.REMOVE_ALL, moves.DELETE_HITBOX,
           moves.SET[0], moves.CLEAR[0], *moves.HITBOX_WIDTHS}


def choice_model(body, sizes):
    """Villager up/down only. The selector is unidentified. Keep the two
    groups independent and never infer execution from matching operands.
    """
    if not body or len(body) > 65536:
        return None
    seq = walk(body, sizes)
    offsets = [0]
    for _, args in seq:
        offsets.append(offsets[-1] + len(args) + 1)

    def chunk(start, end):
        return body[4*offsets[start]:4*offsets[end]]

    if (len(seq) < 26 or seq[0][0] != moves.ABS or seq[1] != (moves.SET[0], (moves.SET[1],))
            or seq[-5][0] != moves.ABS or seq[-4] != (moves.REMOVE_ALL, ())
            or seq[-3][0] != moves.ABS or seq[-2] != (moves.CLEAR[0], (moves.CLEAR[1],))):
        return None
    cursor, groups, extra = 2, [], []
    for group in range(2):
        start = cursor
        # Each TRUE spans its hit and the next FALSE header. The first
        # FALSE lands on the second FALSE, the second on the group end.
        for arm in (1, 2):
            if (cursor+3 >= len(seq) or seq[cursor] != (0x477705C2, (0x11000004, 0, arm))
                    or seq[cursor+1] != (YES, (offsets[cursor+4]-offsets[cursor+1],))
                    or seq[cursor+2][0] != 0xB738EABD or seq[cursor+2][1][0] != 0
                    or seq[cursor+3][0] != NO):
                return None
            cursor += 4
        if cursor >= len(seq) or seq[cursor][0] != 0xB738EABD or seq[cursor][1][0] != 0:
            return None
        cursor += 1
        extra.append(cursor < len(seq) and seq[cursor][0] in (0xB738EABD, moves.DELETE_HITBOX))
        if extra[-1]:
            if (seq[cursor][0] != (0xB738EABD if group == 0 else moves.DELETE_HITBOX)
                    or seq[cursor][1][0] != 1):
                return None
            cursor += 1
        if (seq[start+3] != (NO, (offsets[start+7]-offsets[start+3],)) or
                seq[start+7] != (NO, (offsets[cursor]-offsets[start+7],))):
            return None
        groups.append((chunk(start+2, start+3), chunk(start+6, start+7), chunk(start+8, cursor)))
        if not group:
            if cursor >= len(seq) or seq[cursor][0] != moves.WAIT:
                return None
            wait = chunk(cursor, cursor+1)
            cursor += 1
    if cursor != len(seq)-5:
        return None
    traces, unlinked = [], []
    for left, right in product(range(3), repeat=2):
        script = chunk(0, 2) + groups[0][left] + wait + groups[1][right] + chunk(cursor, len(seq))
        events = moves.flag13_commands(script)
        if extra[1] and right == 2 and not (extra[0] and left == 2):
            if events is not None:
                return None
            unlinked.append([left+1, right+1])
        elif events is None:
            return None
        else:
            traces.append(events)
    same = not unlinked and all(events == traces[0] for events in traces)
    return dict(candidate_paths=9, unlinked_deletes=unlinked, selector_verified=False,
                common_commands=traces[0] if same else None, runtime_verified=False)


def verify_branches(current, labels, sizes):
    """Independently named empty and nonempty arms with a common join."""
    path = moves.bindings.BODY + "/sound.bin"
    scripts = moves.scripts(current.read(path.removeprefix("data/")))
    for key, distance in ((0x9B6B7EF6, 4), (0x126E356F, 8)):
        label = f"(Unknown=0x{distance:X})"
        names = ["Asynchronous_Timer(Frames=2)", "If_Bit_is_Set(Variable=RA-Bit[20])", "TRUE"+label]
        ops = [(moves.ABS, (0x40000000,)), (IF_BIT, (0x21000014,)), (YES, (distance,))]
        tail = ["Synchronous_Timer(Frames=24)", "Sound_Effect(SFX=0x6E)"]
        pair = [(moves.WAIT, (0x41C00000,)), (0xE5751F0A, (0x6E,))]
        if distance == 8:
            names.extend(tail)
            ops.extend(pair)
        names.extend(["FALSE"+label, "Sound_Effect(SFX=0x1B0031)"])
        ops.extend([(NO, (distance,)), (0xE5751F0A, (0x1B0031,))])
        if distance == 8:
            names.extend(tail)
            ops.extend(pair)
        names.append("Script_End()")
        ops.append((moves.END, ()))
        rows = [r["commands"] for r in labels if r["file"] == path and r["hash"] == key]
        need(rows == [names] and walk(scripts.get(key, b""), sizes) == ops, "conditional anchor")


def flag_paths(body, sizes):
    """Only Robin's two nonempty arms. Never search operand words for a join."""
    if not body or len(body) > 65536:
        return None
    rows = walk(body, sizes)
    offsets = {}
    pos = 0
    for i, (op, args) in enumerate(rows):
        offsets[pos] = i
        pos += 1 + len(args)
    paths = [b""]
    tests = 0
    cursor = 0
    copy_from = 0
    for word, i in offsets.items():
        if i < cursor:
            continue
        op, args = rows[i]
        if op == moves.END:
            break
        if op in ALLOWED:
            continue
        if op != IF_BIT or tests >= 2 or args != (0x2000007A,) or rows[i+1][0] != YES:
            return None
        # TRUE skips its own arm and the FALSE header. FALSE skips its arm.
        yes = word+2
        if len(rows[i+1][1]) != 1:
            return None
        no = yes+rows[i+1][1][0]-2
        j = offsets.get(no)
        if j is None or j <= i+2 or rows[j][0] != NO or len(rows[j][1]) != 1:
            return None
        join = no+rows[j][1][0]
        cursor = offsets.get(join)
        if cursor is None or cursor <= j+1:
            return None
        arms = rows[i+2:j], rows[j+1:cursor]
        if any(k not in ALLOWED for arm in arms for k, _ in arm):
            return None
        chunks = body[4*(yes+2):4*no], body[4*(no+2):4*join]
        common = body[4*copy_from:4*word]
        paths = [p+common+chunk for p in paths for chunk in chunks]
        copy_from = join
        tests += 1
    if not tests:
        return None
    suffix = body[4*copy_from:]
    traces = [moves.flag13_commands(p+suffix) for p in paths]
    if any(events is None for events in traces):
        return None
    same = all(events == traces[0] for events in traces)
    return dict(tests=tests, paths=len(paths), common_commands=traces[0] if same else None,
                runtime_verified=False)
