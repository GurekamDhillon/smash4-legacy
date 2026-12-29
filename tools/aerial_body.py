"""Straight-line command widths for flag timing, without interpreting combat effects."""
# SPDX-License-Identifier: GPL-3.0-or-later
import math
import struct


# The export uses the spelling Intangability. Match it exactly.
COMMANDS = {
    0x26E9C6BE: ("Add/Set_Momentum2", ">ffII", ("Horizontal", "Vertical", "Add/SetHorizontal", "Add/SetVertical")),
    0x6D8D18B7: ("Disallow_Certain_Movements", ">I", ("Type",)),
    0x3D155C42: ("Enable_Certain_Movements", ">I", ("Type",)),
    0xF1FBEFEE: ("Add_Momentum", ">ff", ("Horizontal", "Vertical")),
    0xF13BFE8D: ("Set_Bone_Intangability", ">II", ("Bone", "Mode")),
    0xCEDC237E: ("Undo_Bone_Collision", ">I", ("State",)),
    0x853CD75E: ("Set_Weight_All_Hitboxes", ">I", ("Flag",)),
}
WIDTHS = {op: 1 + struct.calcsize(fmt)//4 for op, (_, fmt, _) in COMMANDS.items()}

# Each selected body must contain exactly these new commands, in order.
ANCHORS = {
    0xDE3CDC95: (0x26E9C6BE, 0x6D8D18B7, 0x26E9C6BE, 0x3D155C42),
    0x211A601B: (0xF13BFE8D, 0xF13BFE8D, 0xCEDC237E),
    0xF0F84867: (0x853CD75E,)*4,
    0x9AE29B92: (0xF1FBEFEE,),
}

OTHER = {
    0x661B30DA: "Bit_Variable_Set", 0x17232732: "Bit_Variable_Clear",
    0x42ACFE7D: "Asynchronous_Timer", 0x4B7B6E51: "Synchronous_Timer",
    0xAC811479: "ATK_REFERENCE_NODE", 0x7172A764: "Set_Frame_Duration",
    0xB738EABD: "Hitbox", 0x14FCC7E4: "Special_Hitbox",
    0x2988D50F: "Extended_Hitbox", 0x7075DC5A: "Extended_Special_Hitbox",
    0x9245E1A8: "Remove_All_Hitboxes", 0xFF379EB6: "Delete_Hitbox",
    0x5766F889: "Script_End",
}


def _check(ok):
    if not ok:
        raise ValueError("different aerial body command reference")


def verify(body, labels, path, widths):
    """Walk four independent full scripts from offset zero, never searching operands."""
    rows = [r for r in labels if r["file"] == path and r["hash"] in ANCHORS]
    _check(len(rows) == len(ANCHORS) and {r["hash"] for r in rows} == ANCHORS.keys())
    for row in rows:
        data = body.get(row["hash"], b"")
        pos, seen = 0, []
        for i, label in enumerate(row["commands"]):
            _check(pos+4 <= len(data))
            op, = struct.unpack_from(">I", data, pos)
            size = widths.get(op, 0)
            end = pos + 4*size
            name, sep, args = label.partition("(")
            _check(sep and args.endswith(")") and end <= len(data)
                   and size == (1 if args == ")" else 2 + args.count(","))
                   and (op == 0x5766F889) == (label == "Script_End()") == (i == len(row["commands"])-1))
            if op in COMMANDS:
                expected, fmt, fields = COMMANDS[op]
                _check(name == expected and size == WIDTHS[op])
                encoded = args[:-1].split(", ")
                _check(len(encoded) == len(fields))
                for index, (arg, field, kind) in enumerate(zip(encoded, fields, fmt[1:])):
                    key, equals, value = arg.partition("=")
                    _check(key == field and equals)
                    offset = pos+4*(index+1)
                    raw = data[offset:offset+4]
                    if kind == "I":
                        _check(value == f"0x{int.from_bytes(raw, 'big'):X}")
                    else:
                        v = float(value)
                        _check(math.isfinite(v) and abs(v) <= 3.40282347e38 and struct.pack(">f", v) == raw)
                seen.append(op)
            else:
                _check(OTHER.get(op) == name)
            pos = end
        _check(pos == len(data) and tuple(seen) == ANCHORS[row["hash"]])
