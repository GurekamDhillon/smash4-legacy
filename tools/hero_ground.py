"""Read-only ground action source audit, aggregate stdout only.

python -B tools/hero_ground.py --game BASE --update UPDATE [--reference ZSS_FINISH] [--report private/ground.json]
Checks exact labels only. A gap may be a variant, article or shared action.
Positive field 2 and a bounded script do not establish in-game timing.
Optional reference verifies the linear decoder against twelve local body scripts.
Only the private report lists actors, one-based throw application command
ticks, and half-open, one-based hitbox intervals. Neither implies a connection.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import struct
import zlib

import hero_moves as moves

# Use the full animation namespace. Do not infer e.g. attacks3 from attacks3s.
GROUPS = {
    "c00": ("attack11", "attackdash"),
    "c02": ("attackhi3", "attacklw3"),
    "c04": ("attackhi4", "attacklw4"),
    "e00": ("catch", "catchdash", "catchturn", "catchattack"),
    "e01": ("throwf", "throwb", "throwhi", "throwlw"),
    "f03": ("downattacku",),
    "f04": ("downattackd",),
    "g02": ("cliffattackquick",),
    "g03": ("slipattack",),
}
ACTIONS = {label: group for group, labels in GROUPS.items() for label in labels}
DASH_PAIR = ("attackdash", "attackhi4")
# Separately count other exact actor-specific labels. Never substitute a rapid
# jab for a first jab or collapse distinct weak and strong attacks.
VARIANTS = {
    "metaknight": {"attack100": "c00"},
    "ryu": {"attack11s": "c00", "attack11w": "c00", "attackhi3s": "c02",
            "attackhi3w": "c02", "attacklw3s": "c02", "attacklw3w": "c02"},
    "rockman": {"attacks3fast": "c02", "attacks3middle": "c02", "attacks3slow": "c02"},
}


def action(actor, label, group, ids, params, names, commands):
    key = zlib.crc32(label.encode("ascii"))
    if ids.count(key) != 1:
        return "ambiguous_motion" if key in ids else "no_exact_motion"
    expected = f"fit{actor}bodymain{group}{label}.omo".encode("ascii")
    if names.get(expected) != [True]:
        return "unresolved_animation"
    if key not in commands:
        return "no_body_script"
    # probe also looks for aerial-only flags. Here only its boundary checks apply.
    moves.probe(commands[key])
    index = ids.index(key)
    field, = struct.unpack_from("b", params, 14 + 12*index + 4)
    return "positive_field_2" if field > 0 else "review_field_2"


# Command widths in 32-bit words, including the opcode. No scanning inside
# operands. Unknown commands, subroutines, loops and frame-rate changes stop
# the entire probe. Only simultaneous presence of any hitbox is considered.
ABS, WAIT, CLEAR = 0x42ACFE7D, 0x4B7B6E51, 0x9245E1A8
HITS = {0xB738EABD: ("Hitbox", 25), 0x14FCC7E4: ("Special_Hitbox", 42),
        0x2988D50F: ("Extended_Hitbox", 28), 0x7075DC5A: ("Extended_Special_Hitbox", 44)}
SPECIFY, APPLY, REVERSE = 0xDF057B20, 0xD8DF1DCC, 0x63623560
OPS = {**HITS, SPECIFY: ("Throw_Specifier", 18), APPLY: ("Throw_Applier", 6),
       REVERSE: ("Reverse_Direction", 1), ABS: ("Asynchronous_Timer", 2), WAIT: ("Synchronous_Timer", 2),
       moves.SET[0]: ("Bit_Variable_Set", 2), CLEAR: ("Remove_All_Hitboxes", 1),
       moves.END: ("Script_End", 1)}
ANCHORS = ("Attack11", "AttackDash", "AttackLw3", "AttackLw4", "CatchAttack",
           "DownAttackU", "DownAttackD", "CliffAttackQuick", "SlipAttack", "ThrowB", "ThrowHi", "ThrowLw")


def linear(data):
    """Return intervals, names and throw application ticks for a complete linear body."""
    pos, tick, active = 0, 1, None
    intervals, names, applications = [], [], []
    while pos + 4 <= len(data):
        op, = struct.unpack_from(">I", data, pos)
        if op not in OPS:
            return None
        name, size = OPS[op]
        if pos + 4*size > len(data):
            return None
        names.append(name)
        if op in (ABS, WAIT):
            value, = struct.unpack_from(">f", data, pos+4)
            if not value.is_integer() or not 1 <= value <= 1024 or (op == WAIT and tick == 1):
                return None
            nxt = int(value) + (tick if op == WAIT else 0)
            if not tick <= nxt <= 1024:
                return None
            tick = nxt
        elif op == APPLY:
            if "Throw_Specifier" not in names or applications:
                return None
            applications.append(tick)
        elif op in HITS:
            if active is None:
                active = tick
        elif op == CLEAR:
            if active is None or tick <= active:
                return None
            intervals.append((active, tick))
            active = None
        elif op == moves.END:
            if pos+4 != len(data) or active is not None or not (intervals or applications):
                return None
            return intervals, names, applications
        pos += 4*size
    return None


def verify_anchor(label, motion, ids, params, data, reports):
    key = zlib.crc32(label.lower().encode("ascii"))
    index = ids.index(key)
    fields = list(struct.unpack("6b", params[14+12*index:26+12*index:2]))
    moves.need(motion["name"] == label and motion["owner"] == "body" and motion["hash_decimal"] == key
               and motion["motion_table_index"] == index and motion["raw_action_values"] == fields,
               "reference action mismatch")
    decoded = linear(data)
    moves.need(decoded is not None, "unsupported reference script")
    windows, commands, applications = decoded
    ab = moves.bindings
    rows = [r for r in reports[ab.COMMANDS] if r["file"] == ab.BODY+"/game.bin" and r["hash"] == key]
    moves.need(len(rows) == 1 and [c.split("(")[0] for c in rows[0]["commands"]] == commands,
               "reference commands differ")
    pos = 0
    for command in rows[0]["commands"]:
        op, = struct.unpack_from(">I", data, pos)
        name, width = OPS[op]
        if op in (ABS, WAIT):
            value, = struct.unpack_from(">f", data, pos+4)
            moves.need(command == f"{name}(Frames={int(value)})", "different reference timer")
        if op in HITS or op in (SPECIFY, APPLY):
            moves.need(len(command.split(",")) == width-1, "different command width")
        pos += width*4
    variant = motion["variants"]["default"]
    ticks = variant["ticks"]
    # linear() requires at least one window or application. A throw may
    # have no collateral hitbox, or its application may follow the clear.
    required_tick = max([end for _, end in windows] + applications)
    moves.need(set(motion["variants"]) == {"default"} and not variant["conditions"]
               and not variant["anomalies"] and variant["uses_frame_speed_change"] is False
               and variant["hitbox_timing_same_in_other_clock_modes"] == {"exact": True, "f32acc": True}
               and len(ticks) >= required_tick and len(ticks) == variant["tick_count"]
               and all(t["t"] == i and type(t["hitboxes"]) is list for i, t in enumerate(ticks, 1))
               and [t["t"] for t in ticks if t["hitboxes"]] == [i for a, b in windows for i in range(a, b)],
               "reference active ticks differ")
    if label.startswith("Throw"):
        observed = [t["t"] for t in ticks for e in t["events"]
                    if e["script"] == "game" and e["cmd"] == "Throw_Applier"]
        moves.need(len(applications) == 1 and applications == observed, "different throw timing")
    else:
        moves.need(not applications, "unexpected throw")


def verify_reference(dump, folder, binary, game, params, ids, commands, status):
    ab = moves.bindings
    digest = ab.inspect(dump.patch, folder).table_digest
    source = folder/"references/source-contracts-update"/ab.BODY
    moves.need(moves.sha256(binary).hexdigest() == digest and game == ab.read(source/"game.bin"),
               "different body revision")
    reports = ab.load_reports(folder/"reports")
    ticks = json.loads(ab.read(folder/"reports/source-ticks.json", 12 << 20), object_pairs_hook=ab.unique)
    for label in ANCHORS:
        name = label.lower()
        moves.need(status[name] in ("positive_field_2", "review_field_2"), "unlinked anchor")
        verify_anchor(label, ticks["motions"][label], ids, params,
                      commands[zlib.crc32(name.encode("ascii"))], reports)


def pikmin_articles(read, status):
    """Independent weapon evidence only. Never identify a weapon as a fighter body."""
    base = "fighter/pikmin/"
    anim = moves.animation_names(read(base+"motion/y/main.pac"))
    script = base+"script/animcmd/weapon/"
    motion = read(script+"pikmin/motion.mtable")
    ids = [value for value, in struct.iter_unpack(">I", motion)]
    groups = ("pikmin", "blue", "red", "white", "violet", "yellow")
    commands = [moves.scripts(read(script+group+"/game.bin")) for group in groups]
    found = []
    for label in ("catchattack", "throwf", "throwhi", "throwlw"):
        key = zlib.crc32(label.encode("ascii"))
        name = f"fitpikminymain{ACTIONS[label]}{label}.omo".encode("ascii")
        if (status[label] == "no_body_script" and ids.count(key) == 1 and anim.get(name) == [True]
                and all(key in directory for directory in commands)):
            for directory in commands:
                moves.probe(directory[key])
            found.append(label)
    return found


def duplicate_jab(ids, params, names, commands):
    # Same six parameter fields on both records would still not identify which
    # motion the game requests. Never choose the first CRC match.
    key = zlib.crc32(b"attack11")
    rows = [params[14+12*i:26+12*i:2] for i, value in enumerate(ids) if value == key]
    if (len(rows) != 2 or len(rows[0]) != 6 or rows[0] != rows[1] or key not in commands
            or names.get(b"fitrockmanbodymainc00attack11.omo") != [True]):
        return False
    moves.probe(commands[key])
    return True


def fighter(dump, actor, evidence=None, reference=None):
    def read(path):
        _, stored, size, _ = dump.files[path]
        moves.need(0 < stored <= 24 << 20 and 0 < size <= 24 << 20, "bad resource length")
        return dump.read(path)

    body = f"fighter/{actor}/script/animcmd/body/"
    binary = read(body + "motion.mtable")
    params = read(f"param/fighter/fighter_param_vl_{actor}.bin")
    moves.need(moves.roster.aligned_params(params, binary), "unaligned parameters")
    ids = [value for value, in struct.iter_unpack(">I", binary)]
    names = moves.animation_names(read(f"fighter/{actor}/motion/body/main.pac"))
    game = read(body + "game.bin")
    commands = moves.scripts(game)

    def check(labels):
        return {label: action(actor, label, group, ids, params, names, commands)
                for label, group in labels.items()}

    status, variants = check(ACTIONS), check(VARIANTS.get(actor, {}))
    if reference is not None and actor == moves.bindings.ACTOR:
        verify_reference(dump, reference, binary, game, params, ids, commands, status)
    if evidence is not None:
        windows, throws, other = {}, {}, {}
        if reference is not None:
            for label, result in status.items():
                if result in ("positive_field_2", "review_field_2"):
                    decoded = linear(commands[zlib.crc32(label.encode("ascii"))])
                    if decoded and decoded[0]:
                        windows[label] = decoded[0]
                    if decoded and decoded[2] and label.startswith("throw"):
                        throws[label] = decoded[2]
            if actor == "pikmin":
                other["weapon_only"] = pikmin_articles(read, status)
            if actor == "rockman" and status["attack11"] == "ambiguous_motion":
                other["duplicate_jab_equal_fields"] = duplicate_jab(ids, params, names, commands)
        evidence[actor] = dict(status=status, variants=variants, intervals=windows,
                               throw_applications=throws, **other)
    return status, variants


def summarize(rows):
    counts = {label: Counter(row[label] for row, _ in rows) for label in ACTIONS}
    total = sum(counts.values(), Counter())
    return dict(fighters=len(rows), probes=len(rows)*len(ACTIONS),
                linked=total["positive_field_2"] + total["review_field_2"],
                dash_and_up_smash_positive=sum(all(row[k] == "positive_field_2" for k in DASH_PAIR)
                                               for row, _ in rows),
                separate_variants=Counter(result for _, extra in rows for result in extra.values()),
                totals=total, actions=counts, gameplay_accepted=False)


def interval_summary(evidence):
    moves.need(moves.bindings.ACTOR in evidence, "missing reference actor")
    rows = [(record["status"][label], spans) for record in evidence.values()
            for label, spans in record["intervals"].items()]
    records = list(evidence.values())
    return dict(reference_scripts=len(ANCHORS), linked_scripts=len(rows),
                weapon_only=sum(len(r.get("weapon_only", [])) for r in records),
                equal_field_duplicates=sum(r.get("duplicate_jab_equal_fields", False) for r in records),
                throw_applications=sum(len(r.get("throw_applications", {})) for r in records),
                nonpositive_with_event=sum(r["status"][label] == "review_field_2" for r in records
                                           for label in set(r["intervals"]) | set(r.get("throw_applications", {}))),
                fighters_with_intervals=sum(bool(r["intervals"]) for r in evidence.values()),
                intervals=sum(len(spans) for _, spans in rows),
                nonpositive_field_scripts=sum(result == "review_field_2" for result, _ in rows))


def write_private(path, summary, evidence):
    private = moves.roster.ROOT / "private"
    moves.need(private.resolve() == private and path.resolve().parent == private
               and path.suffix == ".json" and ":" not in path.name, "invalid report destination")
    with path.open("x", encoding="utf8") as out:
        json.dump(dict(summary=summary, fighters=evidence, interval_units="1-based [start,end) script ticks"),
                  out, sort_keys=True, allow_nan=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--update", required=True, type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    try:
        moves.roster.course()
        dump = moves.roster.Dump(args.game, args.update)
        evidence = {}
        rows = [fighter(dump, actor, evidence, args.reference) for actor in moves.roster.outfits.NAMES]
        summary = summarize(rows)
        if args.reference:
            summary["linear_hitboxes"] = interval_summary(evidence)
        if args.report:
            write_private(args.report, summary, evidence)
    except (ValueError, KeyError, OSError, struct.error, TypeError, IndexError, AttributeError):
        raise SystemExit("Ground action audit incomplete. Check source files and update.") from None
    print(json.dumps(summary, sort_keys=True))


if __name__ == "__main__":
    main()
