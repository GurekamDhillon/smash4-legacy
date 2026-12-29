"""Offline aerial linkage audit, Python 3.12. No assets extracted, no tracker credit.

python -B tools/hero_moves.py --game BASE --update UPDATE --reference ZSS_FINISH
    --melee DISC.iso --report private/aerial-check.json
"""
import argparse
from hashlib import sha256
import json
import math
from pathlib import Path
import struct
import sys
import zlib

import hero_roster as roster
import aerial_bindings as bindings
import aerial_body

SIDES = ("n", "f", "b", "hi", "lw")
END = 0x5766F889
# Aligned word signatures from the locally decoded ZSS body game script.
# These are evidence to inspect, not an interpreter or a predicted cancel window.
SET = (0x661B30DA, 0x2100000D)
CLEAR = (0x17232732, 0x2100000D)
ABS, WAIT = 0x42ACFE7D, 0x4B7B6E51
REVERSE = 0x63623560
DURATION = 0x7172A764
DELETE_HITBOX, REMOVE_ALL = 0xFF379EB6, 0x9245E1A8
CHANGE_DAMAGE = 0xDFA4517A
SET_LOOP, GOTO = 0x0EB375E3, 0x38A3EC78
HITBOX_WIDTHS = {0xB738EABD: 25, 0x14FCC7E4: 42, 0x2988D50F: 28, 0x7075DC5A: 44}
# Width in words, including the opcode. Only straight-line operations with
# matching command boundaries in the independent ZSS command export.
LINEAR = {
    **aerial_body.WIDTHS,
    ABS: 2, WAIT: 2, SET[0]: 2, CLEAR[0]: 2, END: 1, REVERSE: 1, DURATION: 2,
    **HITBOX_WIDTHS, REMOVE_ALL: 1, DELETE_HITBOX: 2, CHANGE_DAMAGE: 3,
    0x96114CFC: 3, 0xF38E805D: 3,  # model changer, basic variable set
    0x23A9AC4B: 2, 0x425848C8: 3, 0xC436BF6E: 2,  # article generation, action, removal
    0xA4DE708D: 4, 0xAC811479: 3,  # momentum, attack reference node
}


def need(condition, label):
    if not condition:
        raise ValueError(label)


def landing_rows(blob, report):
    # Source labels are a separate, community-supplied identification of
    # rows. Bind them only to the exact decoded table behind that export.
    need(report["source"]["decoded_sha256"] == sha256(blob).hexdigest(), "wrong attribute revision")
    names = report["row_proof"]["all_rows"]
    count, width = len(names), report["table"]["values_per_entry"]
    need((count, width) == (65, 354) and blob[:9] == b"\xff\xff" + bytes(6) + b"\x20"
         and int.from_bytes(blob[9:13], "big") == count and len(blob) == 13+count*width*5,
         "attribute dimensions")
    result = {}
    tags = blob[13:13+width*5:5]
    need(set(tags) == {5, 7} and tags[0] == 5 and tags[28:34] == bytes([7])*6, "attribute schema")
    for i, meta in enumerate(names):
        start = 13+i*width*5
        need(blob[start:start+width*5:5] == tags and
             struct.unpack_from(">I", blob, start+1)[0] == i == meta["row"] == meta["fighter_id_value"],
             "fighter row identity")
        label = meta["label_file_name"]
        name = "Rosalina & Luma" if label == "Rosalina" else label
        weight, = struct.unpack_from(">f", blob, start+1+33*5)
        need(name not in result and math.isclose(weight, meta["weight"], rel_tol=1e-6), "fighter label or weight")
        values = [struct.unpack_from(">f", blob, start+1+j*5)[0] for j in range(28, 33)]
        result[name] = (i, values)
    need(set(roster.outfits.NAMES.values()) <= result.keys(), "missing fighter labels")
    original = report["requested_values"]["aerial_landing_lag_frames"]
    for i, side in enumerate("NFBUD"):
        need(original[side]["i"] == 28+i and
             original[side]["value"] == result["Zero Suit Samus"][1][i], "landing schema anchor")
    return result


def animation_fits(pack, start, size):
    # The directory range has already been checked. OMO offsets are relative
    # to this clip, never to the surrounding archive. These bounds do not
    # establish that a pose decodes or identify the first actionable tick.
    if size < 32 or pack[start:start+4] != b"OMO ":
        return False
    bones, frames, stride, nodes, inter, keys = struct.unpack_from(">HHHIII", pack, start+14)
    return (frames > 0 and stride % 2 == 0 and 32 <= nodes and
            nodes + 16*bones <= inter <= keys and keys + frames*stride <= size)


def animation_names(pack, *, frame_counts=None):
    need(pack[:4] == b"KCAP", "motion header")
    n, = struct.unpack_from(">I", pack, 8)
    need(0 < n <= 8192 and 16+12*n <= len(pack), "motion directory")
    table = struct.unpack_from(f">{3*n}I", pack, 16)
    names = {}
    for i, pos in enumerate(table[:n]):
        start, size = table[i+n], table[i+2*n]
        need(16+12*n <= pos < table[n] and table[n] <= start <= len(pack)-size, "motion range")
        end = pack.find(b"\0", pos, table[n])
        need(end > pos, "motion name")
        key = pack[pos:end].lower()
        valid = animation_fits(pack, start, size)
        names.setdefault(key, []).append(valid)
        if frame_counts is not None:
            # Preserve collisions, even when one of the two headers is invalid.
            frames = struct.unpack_from(">H", pack, start+16)[0] if valid else None
            frame_counts.setdefault(key, []).append(frames)
    return names


def scripts(game):
    need(game[:8] == b"ACMD\0\0\0\2", "ACMD version")
    count, = struct.unpack_from(">I", game, 8)
    end = 16+8*count
    need(0 < count <= 65536 and end <= len(game) and len(game) % 4 == 0, "ACMD dimensions")
    index = dict(struct.iter_unpack(">II", game[16:end]))
    need(len(index) == count, "duplicate script")
    offsets = sorted(set(index.values()))
    need(all(end <= off < len(game) and off % 4 == 0 for off in offsets), "script boundary")
    ends = dict(zip(offsets, offsets[1:] + [len(game)]))
    return {key: game[off:ends[off]] for key, off in index.items()}


def signature(script):
    need(len(script) >= 8 and len(script) % 4 == 0, "empty or truncated script")
    words = struct.unpack(f">{len(script)//4}I", script)
    need(words[0] not in (0, END) and words[-1] == END, "script boundary or terminator")
    markers = [words[i:i+2] for i in range(len(words)-1)]
    if SET not in markers:
        return "clear_only" if CLEAR in markers else "neither"
    if CLEAR not in markers:
        return "set_only"
    return "paired" if CLEAR in markers[markers.index(SET)+1:] else "reverse_only"


def probe(script):
    return signature(script) == "paired"


def flag13_commands(script, *, diagnostic=None, durations=None):
    """One-based script timers at actual flag instructions, or None for an
    unsupported body. Never treat a trailing timer or Script_End as a clear.
    Record a known prefix only at an unsupported opcode. Never resume parsing
    after that point or use the prefix to classify the complete script.
    Preserve frame duration operands separately. These timer coordinates
    are script positions only. No conversion to gameplay frames is implied."""
    if diagnostic is not None:
        diagnostic.clear()
    if durations is not None:
        durations.clear()
    offset, timer = 0, 1
    events, changes = [], []
    declared = set()
    while offset + 4 <= len(script):
        op, = struct.unpack_from(">I", script, offset)
        size = 4 * LINEAR.get(op, 0)
        if not size:
            if diagnostic is not None:
                diagnostic.update(stop_word=offset // 4, unsupported_opcode=f"{op:08x}",
                                  prefix_events=events)
                if changes:
                    diagnostic["prefix_frame_durations"] = changes
            return None
        if offset + size > len(script):
            return None
        if op == END:
            if offset + size != len(script):
                return None
            if durations is not None:
                durations.extend(changes)
            return events
        if op in (ABS, WAIT):
            value, = struct.unpack_from(">f", script, offset+4)
            if not value.is_integer() or not 1 <= value <= 1024 or (op == WAIT and timer == 1):
                return None
            target = int(value) + (timer if op == WAIT else 0)
            if not timer <= target <= 1024:
                return None
            timer = target
        elif op == DURATION:
            speed, = struct.unpack_from(">f", script, offset+4)
            if not math.isfinite(speed) or speed <= 0:
                return None
            changes.append(dict(word=offset // 4, timer=timer, speed=speed))
        elif op in HITBOX_WIDTHS:
            declared.add(struct.unpack_from(">I", script, offset+4)[0])
        elif op == REMOVE_ALL:
            declared.clear()
        elif op == CHANGE_DAMAGE:
            slot, damage = struct.unpack_from(">If", script, offset+4)
            if not math.isfinite(damage) or damage < 0:
                return None
            # A delete followed by a change to the same slot may involve
            # runtime reindexing. Do not infer that from command order alone.
            if slot not in declared:
                if diagnostic is not None:
                    diagnostic.update(stop_word=offset // 4, unresolved_damage_slot=slot,
                                      declared_slots=sorted(declared), prefix_events=events)
                    if changes:
                        diagnostic["prefix_frame_durations"] = changes
                return None
        elif op == DELETE_HITBOX:
            # Require a preceding declaration in this same linear script.
            # This checks the operand linkage only, not contact at runtime.
            slot, = struct.unpack_from(">I", script, offset+4)
            if slot not in declared:
                return None
            declared.remove(slot)
        elif op in (SET[0], CLEAR[0]):
            variable, = struct.unpack_from(">I", script, offset+4)
            if variable == SET[1]:
                events.append(dict(timer=timer, command="set" if op == SET[0] else "clear"))
        offset += size
    return None


def verify_loop_reference(body, labels):
    """Check operand units against independently named commands, never a word search."""
    rows = [r for r in labels if r["file"] == bindings.BODY+"/game.bin" and r["hash"] == 0xBF7EF5B8]
    need(len(rows) == 1, "missing or duplicate loop anchor")
    data = body.get(0xBF7EF5B8, b"")
    # Extra widths are only for locating the anchor in this reference.
    # Never admit the conditional or its branches into LINEAR.
    widths = {**LINEAR, SET_LOOP: 2, GOTO: 2, 0xC026EEC4: 2, 0xA21BC6EA: 2, 0xA5BD4F32: 2}
    names = {ABS: "Asynchronous_Timer", WAIT: "Synchronous_Timer", REMOVE_ALL: "Remove_All_Hitboxes",
             0xB738EABD: "Hitbox", SET[0]: "Bit_Variable_Set", END: "Script_End",
             0xC026EEC4: "EXECUTE", 0xA21BC6EA: "If_Bit_is_Set", 0xA5BD4F32: "TRUE",
             0x23A9AC4B: "Generate_Article", 0x425848C8: "Set_Anchored_Article_Action",
             0xC436BF6E: "Remove_Article", SET_LOOP: "Set_Loop", GOTO: "Goto"}
    offset, seen = 0, []
    for label in rows[0]["commands"]:
        need(offset+4 <= len(data), "short loop anchor")
        op, = struct.unpack_from(">I", data, offset)
        need(label.partition("(")[0] == names.get(op), "loop anchor command")
        size = widths.get(op, 0)
        need(label.endswith(")") and size == (1 if label.endswith("()") else 2+label.count(","))
             and offset+4*size <= len(data), "loop anchor boundary")
        if op in (SET_LOOP, GOTO):
            value, = struct.unpack_from(">i", data, offset+4)
            expected = f"Set_Loop(Iterations={value})" if op == SET_LOOP else f"Goto(Unknown={value})"
            need(label == expected, "loop operand mismatch")
            seen.append((offset//4, op, value))
        need((op == END) == (label == "Script_End()") == (offset+4*size == len(data)), "loop anchor end")
        offset += 4*size
    need(offset == len(data) and seen == [(45, SET_LOOP, 5), (127, GOTO, -80)], "loop anchor mismatch")


def flag13_path(script, *, diagnostic, durations, loops):
    """Decode finite hitbox repetitions separately from the straight-line audit.

    The signed branch displacement counts words from the Goto opcode to
    the first instruction of its own body. Never branch into operands.
    Only relative waits and hitbox operations may repeat. Preserve the
    original failure if the entire path cannot be checked.
    """
    loops.clear()
    plain = flag13_commands(script, diagnostic=diagnostic, durations=durations)
    if plain is not None or diagnostic.get("unsupported_opcode") != f"{SET_LOOP:08x}":
        return plain
    flat, records = bytearray(), []
    pos, start, count = 0, None, 0
    while pos+4 <= len(script):
        op, = struct.unpack_from(">I", script, pos)
        words = 2 if op in (SET_LOOP, GOTO) else LINEAR.get(op)
        if not words or pos+4*words > len(script) or op == DURATION:
            return None
        end = pos+4*words
        if op == SET_LOOP:
            count, = struct.unpack_from(">i", script, pos+4)
            if start is not None or not 1 <= count <= 32 or len(records) >= 8:
                return None
            start = end
            waited = hit = cleared = leading_clear = False
        elif op == GOTO:
            jump, = struct.unpack_from(">i", script, pos+4)
            if start is None or pos+jump*4 != start or not (waited and hit and (cleared or leading_clear)):
                return None
            if len(flat)+(pos-start)*count > 65536:
                return None
            flat.extend(script[start:pos]*count)
            records.append(dict(word=start//4-2, iterations=count, backedge=pos//4))
            start = None
        elif start is not None:
            if op == WAIT:
                waited = True
            elif op in HITBOX_WIDTHS:
                hit, cleared = True, False
            elif op == REMOVE_ALL:
                # Some repetitions clear at the start of the next pass.
                # Replay in order. Never append an implied final clear.
                leading_clear |= not hit
                cleared = hit
            elif op != 0x853CD75E:
                return None
        else:
            if len(flat)+4*words > 65536:
                return None
            flat.extend(script[pos:end])
        pos = end
    if pos != len(script) or start is not None or not records:
        return None
    result = flag13_commands(flat)
    if result is not None:
        diagnostic.clear()
        loops.extend(records)
    return result


def verify_damage_reference(dump, folder, labels):
    """Prove the damage command width against two independently labeled shots.

    Bind to the mounted update. No weapon action substitutes for a body action.
    """
    path = bindings.BODY.rsplit("/", 1)[0] + "/weapon/paralyzer_bullet/game.bin"
    native = path.removeprefix("data/")
    data = bindings.read(folder/"references/source-contracts-update"/path)
    need(dump.package(native)[0].is_relative_to(dump.patch) and dump.read(native) == data,
         "different weapon command revision")
    shots = scripts(data)
    anchors = {0x18DE2129: (2, 1), 0x1E08F097: (3.5, 2.8)}
    rows = [r for r in labels if r["file"] == path and r["hash"] in anchors]
    hit = 0x7075DC5A
    need(len(rows) == len(anchors) and {r["hash"] for r in rows} == anchors.keys()
         and LINEAR.get(hit) == 44 and LINEAR.get(CHANGE_DAMAGE) == 3, "weapon command anchors")
    for row in rows:
        key = row["hash"]
        before, after = anchors[key]
        cmds = row["commands"]
        need(len(cmds) == 4 and cmds[0].startswith(
             f"Extended_Special_Hitbox(ID=0x0, Part=0x0, Bone=0x0, Damage={before}, ")
             and cmds[0].endswith(")") and cmds[0].count(",") == 42
             and cmds[1:] == ["Asynchronous_Timer(Frames=8)",
                              f"Change_Hitbox_Damage(ID=0x0, Damage={after})", "Script_End()"],
             "different weapon command labels")
        script = shots.get(key, b"")
        need(script[:20] == struct.pack(">IIIIf", hit, 0, 0, 0, before)
             and script[44*4:] == struct.pack(">IfIIfI", ABS, 8, CHANGE_DAMAGE, 0, after, END)
             and flag13_commands(script) == [], "different weapon command operands")


def verify_reverse_reference(body, labels):
    """Bind the one-word direction command to two entire named scripts."""
    anchors = [row["hash"] for row in labels if row["file"] == bindings.BODY + "/game.bin"
               and row["commands"] == ["Reverse_Direction()", "Script_End()"]]
    expected = struct.pack(">II", REVERSE, END)
    need(len(anchors) == len(set(anchors)) == 2 and LINEAR[REVERSE] == 1
         and all(body.get(key) == expected for key in anchors), "direction command mismatch")


def verify_duration_reference(body, labels):
    """Bind the two-word float command alone, after reversal and across a timer."""
    anchors = {
        0x258F2AA5: ["Set_Frame_Duration(Speed=1.3)", "Script_End()"],
        0x8D4CAFDD: ["Reverse_Direction()", "Set_Frame_Duration(Speed=1.2)", "Script_End()"],
        0x171F025D: ["Reverse_Direction()", "Set_Frame_Duration(Speed=1.5)",
                     "Asynchronous_Timer(Frames=6)", "Set_Frame_Duration(Speed=1.2)", "Script_End()"],
    }
    rows = [r for r in labels if r["file"] == bindings.BODY + "/game.bin" and r["hash"] in anchors]
    need(len(rows) == len(anchors) and {r["hash"]: r["commands"] for r in rows} == anchors
         and LINEAR.get(DURATION) == 2, "duration labels mismatch")
    for key, commands in anchors.items():
        expected = bytearray()
        for command in commands:
            if command in ("Reverse_Direction()", "Script_End()"):
                expected.extend(struct.pack(">I", END if command == "Script_End()" else REVERSE))
            else:
                op = ABS if command.startswith("Asynchronous_Timer(") else DURATION
                expected.extend(struct.pack(">If", op, float(command.split("=")[1][:-1])))
        need(body.get(key) == expected, "duration command mismatch")


def verify_delete_reference(body, labels):
    """Check the single and paired deletions between known ZSS instructions."""
    anchors = {0xF0F84867: 1, 0xD8F8BB0D: 2, 0x60DC32D7: 2}
    rows = [r for r in labels if r["file"] == bindings.BODY + "/game.bin"
            and any(c.startswith("Delete_Hitbox(") for c in r["commands"])]
    need(LINEAR.get(DELETE_HITBOX) == 2 and len(rows) == len(anchors)
         and {r["hash"] for r in rows} == anchors.keys(), "delete labels mismatch")
    for row in rows:
        commands, key = row["commands"], row["hash"]
        count = anchors[key]
        # Only these three checked exports use this argument-count convention
        # here. Never recover an unknown binary boundary by searching its words.
        widths = [1 if c.endswith("()") else 2+c.count(",") for c in commands]
        raw = body.get(key, b"")
        need(len(raw) == 4*sum(widths) and commands[-1] == "Script_End()"
             and raw[-4:] == struct.pack(">I", END), "delete script length mismatch")
        start = commands.index("Asynchronous_Timer(Frames=24)")
        group = ["Asynchronous_Timer(Frames=24)"]
        expected = struct.pack(">If", ABS, 24)
        if count == 2:
            group.append("Set_Frame_Duration(Speed=1)")
            expected += struct.pack(">If", DURATION, 1)
        for slot in range(count):
            group.append(f"Delete_Hitbox(ID=0x{slot})")
            expected += struct.pack(">II", DELETE_HITBOX, slot)
        end = start + len(group)
        op, name = ((0x14FCC7E4, "Special_Hitbox") if count == 2 else
                    (0x7075DC5A, "Extended_Special_Hitbox"))
        expected += struct.pack(">II", op, count)
        offset = 4*sum(widths[:start])
        need(commands[start:end] == group and end < len(commands)
             and sum(c.startswith("Delete_Hitbox(") for c in commands) == count
             and commands[end].startswith(f"{name}(ID=0x{count},") and widths[end] == HITBOX_WIDTHS[op]
             and raw[offset:offset+len(expected)] == expected, "delete boundary mismatch")


def verify_flag_reference(script, commands):
    """Compare a supported body to independently named commands and timers."""
    expected, timer = [], 1
    for command in commands:
        if command.startswith(("Asynchronous_Timer(", "Synchronous_Timer(")):
            value = int(command.split("=", 1)[1].removesuffix(")"))
            timer = value if command.startswith("Asynchronous") else timer + value
        elif command in ("Bit_Variable_Set(Variable=RA-Bit[13])",
                         "Bit_Variable_Clear(Variable=RA-Bit[13])"):
            expected.append(dict(timer=timer, command="set" if "_Set(" in command else "clear"))
    need(expected and flag13_commands(script) == expected, "ZSS flag timer mismatch")


def link(actor, label, ids, params, names, commands):
    key = zlib.crc32(label.encode("ascii"))
    need(ids.count(key) == 1, label + " motion key")
    index = ids.index(key)
    expected = ("fit" + actor + "bodymainc05" + label + ".omo").encode("ascii")
    need(names.get(expected) == [True], label + " animation")
    # Group zero is aligned by the fighter-wide check. The third signed
    # field is an action timing candidate, not verified FAF or landing lag.
    values = struct.unpack("6b", params[14+12*index:26+12*index:2])
    return index, values, commands.get(key)


def audit_fighter(dump, actor, refs, row, zss):
    name = roster.outfits.NAMES[actor]
    number, native = row
    body = f"fighter/{actor}/script/animcmd/body/"

    def read(path):
        _, stored, full, _ = dump.files[path]
        need(0 < stored <= 24 << 20 and 0 < full <= 24 << 20, "invalid resource length")
        return dump.read(path)

    base = dict(name=name, attribute_row=number, veteran=name in refs, moves=[])
    try:
        binary = read(body + "motion.mtable")
        params = read(f"param/fighter/fighter_param_vl_{actor}.bin")
        need(roster.aligned_params(params, binary), "body parameter layout")
        ids = [x for x, in struct.iter_unpack(">I", binary)]
        names = animation_names(read(f"fighter/{actor}/motion/body/main.pac"))
        game = read(body + "game.bin")
        commands = scripts(game)
        if actor == bindings.ACTOR:
            need(sha256(binary).hexdigest() == zss.table_digest and game == zss.game,
                 "ZSS reference binary mismatch")
    except (KeyError, ValueError, OSError, struct.error):
        base["error"] = "invalid body package, reference or table"
        return base
    for n, side in enumerate(SIDES):
        move = dict(side=side)
        base["moves"].append(move)
        try:
            attack, fields, script = link(actor, "attackair"+side, ids, params, names, commands)
            landing, landing_fields, extra = link(actor, "landingair"+side, ids, params, names, commands)
            need(attack != landing and script is not None, "missing attack body script")
            flag = signature(script)
            # A landing script can be absent or linked without any markers.
            # Never borrow its clear marker to qualify the attack.
            landing_flag = signature(extra) if extra is not None else "absent"
            need(math.isfinite(native[n]) and native[n] > 0, "invalid native landing lag")
            if actor == bindings.ACTOR:
                need((attack, landing) == zss.indices[side], "ZSS pair disagreement")
                for index, linked in ((attack, fields), (landing, landing_fields)):
                    need(linked == zss.fields[index*6:index*6+6], "ZSS action parameters disagree")
            diagnostic, durations = {}, []
            loops = []
            commands13 = flag13_path(script, diagnostic=diagnostic, durations=durations, loops=loops)
            if loops:
                move["counted_loops"] = loops
            if durations:
                move["frame_durations"] = durations
            if diagnostic:
                move["flag13_incomplete"] = diagnostic
            move.update(attack=attack, landing=landing, landing_script=extra is not None,
                        landing_flag13_signature=landing_flag,
                        flag13_commands=commands13,
                        flag13_set_then_clear_signature=flag == "paired", flag13_signature=flag,
                        native_landing_lag=native[n],
                        attack_field_2=fields[2], attack_timing_review=fields[2] <= 0)
            if name in refs:
                target = refs[name]["landingair"+side+"_lag"]
                need(target > 0 and math.isfinite(target), "invalid veteran reference")
                move.update(melee_landing_lag=target, native_minus_melee=native[n]-target,
                            auto_reference=max(1, math.trunc(target/2)))
        except ValueError as e:
            move["error"] = str(e)
    return base


def summarize(rows):
    good = [m for r in rows for m in r["moves"] if "error" not in m]
    review = [m for m in good if m["attack_timing_review"] or not m["flag13_set_then_clear_signature"]]
    return dict(fighters=len(rows), linked=len(good), missing_links=5*len(rows)-len(good),
                linear_attacks=sum(m.get("flag13_commands") is not None and "counted_loops" not in m for m in good),
                counted_attacks=sum("counted_loops" in m for m in good),
                partial_flag_traces=sum(bool(m.get("flag13_incomplete", {}).get("prefix_events")) for m in good),
                actions_for_review=len(review),
                review_landing_absent=sum(m["landing_flag13_signature"] == "absent" for m in review),
                review_landing_no_markers=sum(m["landing_flag13_signature"] == "neither" for m in review),
                landing_scripts=sum(m["landing_script"] for m in good),
                signature_review=sum(not m["flag13_set_then_clear_signature"] for m in good),
                set_only=sum(m["flag13_signature"] == "set_only" for m in good),
                attack_timing_review=sum(m["attack_timing_review"] for m in good),
                veteran_comparisons=sum("native_minus_melee" in m for m in good),
                native_longer=sum(m.get("native_minus_melee", 0) > 0 for m in good),
                native_shorter=sum(m.get("native_minus_melee", 0) < 0 for m in good),
                native_equals_melee=sum(m.get("native_minus_melee") == 0 for m in good))


def audit(args):
    from types import SimpleNamespace
    dump = roster.Dump(args.game, args.update)
    refs = roster.melee_refs(args.melee, include_parameters=True)
    roster.course()
    verified = bindings.inspect(dump.patch, args.reference)
    reports = bindings.load_reports(args.reference / "reports")
    group, = (g for g in reports[bindings.GROUPS] if g["index"] == 0)
    zss = SimpleNamespace(table_digest=verified.table_digest,
                          fields=tuple(x["value"] for x in group["values"]),
                          indices={p.side.value.lower(): (p.attack, p.landing) for p in verified.pairs},
                          game=bindings.read(args.reference / "references/source-contracts-update" /
                                             bindings.BODY / "game.bin"))
    body = scripts(zss.game)
    verify_reverse_reference(body, reports[bindings.COMMANDS])
    verify_duration_reference(body, reports[bindings.COMMANDS])
    verify_delete_reference(body, reports[bindings.COMMANDS])
    verify_damage_reference(dump, args.reference, reports[bindings.COMMANDS])
    aerial_body.verify(body, reports[bindings.COMMANDS], bindings.BODY + "/game.bin", LINEAR)
    verify_loop_reference(body, reports[bindings.COMMANDS])
    for side in ("n", "f", "b", "hi"):
        key = zlib.crc32(("attackair" + side).encode("ascii"))
        source, = (r for r in reports[bindings.COMMANDS]
                   if r["file"] == bindings.BODY + "/game.bin" and r["hash"] == key)
        verify_flag_reference(body[key], source["commands"])
    report = json.loads(bindings.read(args.reference / "reports/source-zss-attributes.json"),
                        object_pairs_hook=bindings.unique)
    attrs = landing_rows(dump.read("param/fighter/fighter_param.bin"), report)
    rows = [audit_fighter(dump, actor, refs, attrs[name], zss) for actor, name in roster.outfits.NAMES.items()]
    summary = {label: summarize([r for r in rows if r["veteran"] == veteran])
               for label, veteran in (("veterans", True), ("others", False))}
    return dict(summary=summary, fighters=rows, accepted=False,
                limits="Community row labels anchored to a local export. Structural script checks and aligned "
                       "signatures do not establish execution, gameplay timing, actor identity in a match, "
                       "or cancellation behavior. Other fighters have no Melee target.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("game", "update", "melee", "reference", "report"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    private = roster.ROOT / "private"
    if private.resolve() != private or args.report.resolve().parent != private or args.report.suffix != ".json":
        parser.error("choose a fresh JSON path directly under private/")
    data = audit(args)
    with args.report.open("x", encoding="utf8") as f:
        json.dump(data, f, indent=2, allow_nan=False)
    print(json.dumps(data["summary"]))
    return int(any(r["missing_links"] for r in data["summary"].values()))


if __name__ == "__main__":
    sys.exit(main())
