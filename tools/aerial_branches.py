"""Bounded comparison of conditional landing markers in the v304 script audit.

Only model two-way, forward, non-nested If_Bit_is_Set blocks. The two
encountered tests can read different values even when they test the same bit.
This is static evidence, never a substitute for the live actor trace.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from aerial_layout import walk, moves, need

IF_BIT, YES, NO = 0xA21BC6EA, 0xA5BD4F32, 0x895B9275
ALLOWED = {moves.ABS, moves.WAIT, moves.REMOVE_ALL, moves.DELETE_HITBOX,
           moves.SET[0], moves.CLEAR[0], *moves.HITBOX_WIDTHS}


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
