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

SIDES = ("n", "f", "b", "hi", "lw")
END = 0x5766F889
# Aligned word signatures from the locally decoded ZSS body game script.
# These are evidence to inspect, not an interpreter or a predicted cancel window.
SET = (0x661B30DA, 0x2100000D)
CLEAR = (0x17232732, 0x2100000D)
ABS, WAIT = 0x42ACFE7D, 0x4B7B6E51
# Width in words, including the opcode. Only straight-line operations with
# matching command boundaries in the independent ZSS command export.
LINEAR = {
    ABS: 2, WAIT: 2, SET[0]: 2, CLEAR[0]: 2, END: 1,
    0xB738EABD: 25, 0x14FCC7E4: 42, 0x2988D50F: 28, 0x7075DC5A: 44,  # hitboxes
    0x9245E1A8: 1,  # remove all hitboxes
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


def flag13_commands(script, *, diagnostic=None):
    """One-based script timers at actual flag instructions, or None for an
    unsupported body. Never treat a trailing timer or Script_End as a clear.
    Record a known prefix only at an unsupported opcode. Never resume parsing
    after that point or use the prefix to classify the complete script."""
    if diagnostic is not None:
        diagnostic.clear()
    offset, timer = 0, 1
    events = []
    while offset + 4 <= len(script):
        op, = struct.unpack_from(">I", script, offset)
        size = 4 * LINEAR.get(op, 0)
        if not size:
            if diagnostic is not None:
                diagnostic.update(stop_word=offset // 4, unsupported_opcode=f"{op:08x}",
                                  prefix_events=events)
            return None
        if offset + size > len(script):
            return None
        if op == END:
            return events if offset + size == len(script) else None
        if op in (ABS, WAIT):
            value, = struct.unpack_from(">f", script, offset+4)
            if not value.is_integer() or not 1 <= value <= 1024 or (op == WAIT and timer == 1):
                return None
            target = int(value) + (timer if op == WAIT else 0)
            if not timer <= target <= 1024:
                return None
            timer = target
        elif op in (SET[0], CLEAR[0]):
            variable, = struct.unpack_from(">I", script, offset+4)
            if variable == SET[1]:
                events.append(dict(timer=timer, command="set" if op == SET[0] else "clear"))
        offset += size
    return None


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
            diagnostic = {}
            commands13 = flag13_commands(script, diagnostic=diagnostic)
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
                linear_attacks=sum(m.get("flag13_commands") is not None for m in good),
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
