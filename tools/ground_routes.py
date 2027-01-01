"""Private ground audit supplement. Never rewrite the exact body or gameplay counts.

Use roster_reconcile.py --ground-sources BASE UPDATE REFERENCE IMAGE. Only aggregate
counts are printed. The in-memory detail retains script positions, not gameplay
frames. No inferred dispatch from one animation name, cue or weapon table.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import json
import struct
import zlib

import hero_ground as ground
import aerial_roster
import aerial_layout as layout
import base_readiness as ready
from hero_moves import need


PAIRS = ("attack11", "attackhi3", "attacklw3")
WEAPONS = ("pikmin", "blue", "red", "white", "violet", "yellow")
THROWS = ("throwf", "throwhi", "throwlw")


def key(label):
    return zlib.crc32(label.encode("ascii"))


def motion_table(data):
    need(data and len(data) % 4 == 0, "truncated motion table")
    return [value for value, in struct.iter_unpack(">I", data)]


def pairs(ids, params, animation, frames, commands, sizes):
    result = {}
    for base in PAIRS:
        need(key(base) not in ids, "unexpected canonical motion")
        pair = {}
        for suffix in ("s", "w"):
            label = base + suffix
            group = ground.VARIANTS["ryu"][label]
            need(group == ground.ACTIONS[base] and
                 ground.action("ryu", label, group, ids, params, animation, commands)
                 == "positive_field_2", "variant identity")
            clip, = frames[f"fitryubodymain{group}{label}.omo".encode("ascii")]
            data = commands[key(label)]
            layout.walk(data, sizes)
            decoded = ground.linear(data, selective=True, variable_clear=True)
            need(decoded and decoded[0] and not decoded[2] and decoded[0][-1][1] <= clip
                 and ground.moves.flag13_commands(data) is not None, "variant command walk")
            pair[label] = dict(clip=clip, intervals=decoded[0])
        need(commands[key(base+"s")] != commands[key(base+"w")], "aliased variants")
        result[base] = pair
    return result


def pummel(data, clip):
    # One timer and one declaration. No clear command, so no end tick.
    need(ground.moves.flag13_commands(data) is not None and len(data) >= 16,
         "unsupported pummel")
    timer, at, hit = struct.unpack_from(">IfI", data)
    need(timer == ground.ABS and at.is_integer() and 1 <= at <= clip and hit in ground.HITS
         and len(data) == 4*(3 + ground.HITS[hit][1])
         and data[-4:] == struct.pack(">I", ground.moves.END), "wrong pummel boundary")
    return int(at)


def throw_layout(seq, down, clip):
    """Compare physical shapes only. The two opaque commands remain opaque."""
    need(len(seq) == (7 if down else 4), "different article sequence")
    ops = [op for op, _ in seq]
    first, last = seq[2 if down else 0], seq[-2]
    need(len(first[1])+1 == ground.OPS[ground.SPECIFY][1]
         and len(last[1])+1 == ground.OPS[ground.APPLY][1]
         and first[0] != last[0]
         and all(op not in ground.OPS and op not in layout.KNOWN for op in (first[0], last[0])),
         "different opaque instructions")
    expected = [first[0], ground.ABS, last[0], ground.moves.END]
    if down:
        need(ops[1] in ground.HITS, "missing article hitbox")
        expected = [ground.ABS, ops[1], *expected[:2], ground.CLEAR, *expected[2:]]
    need(ops == expected, "different article boundaries")
    timers = []
    for op, args in seq:
        if op == ground.ABS:
            at, = struct.unpack(">f", struct.pack(">I", *args))
            need(at.is_integer() and (timers[-1] if timers else 0) < at <= clip, "article timer")
            timers.append(int(at))
    return (first[0], last[0]), tuple(timers)


def articles(motions, animation, frames, directories, sizes):
    need(set(directories) == set(WEAPONS), "article scope")
    result = {}
    shapes, opaque = {}, set()
    for label in ("catchattack", *THROWS):
        ident = key(label)
        name = f"fitpikminymain{ground.ACTIONS[label]}{label}.omo".encode("ascii")
        need(motions.count(ident) == 1 and animation.get(name) == [True], "article identity")
        clip, = frames[name]
        row = {}
        for group, scripts in directories.items():
            need(ident in scripts, "missing article command")
            data = scripts[ident]
            ground.moves.probe(data)
            seq = layout.walk(data, sizes)
            ops = tuple(op for op, operands in seq)
            need(shapes.setdefault(label, ops) == ops, "article directories disagree")
            if label == "catchattack":
                row[group] = dict(declaration=pummel(data, clip))
            else:
                # Walk the physical layout through END, even when the timer
                # parser must stop. No inferred semantics from operand counts.
                note = {}
                need(ground.moves.flag13_commands(data, diagnostic=note) is None
                     and "unsupported_opcode" in note, "recheck article throw")
                pair, timers = throw_layout(seq, label == "throwlw", clip)
                opaque.add(pair)
                need(len(opaque) == 1, "different opaque pair")
                row[group] = dict(unsupported_word=note["stop_word"], commands=len(seq),
                                  physical_timers=timers)
        result[label] = row
    need(key("catchturn") not in motions and
         all(key("catchturn") not in scripts for scripts in directories.values()),
         "new pivot-grab article candidate")
    return result


def jab_scripts(read, sizes):
    """Require all three distinct rapid-jab motions; never pick a duplicate jab."""
    body = "fighter/metaknight/script/animcmd/body/"
    ids = motion_table(read(body+"motion.mtable"))
    scripts = ground.moves.scripts(read(body+"game.bin"))
    clips = ground.moves.animation_names(read("fighter/metaknight/motion/body/main.pac"))
    slots = {}
    for label in ("attack100start", "attack100", "attack100end"):
        ident = key(label)
        need(ids.count(ident) == 1, "rapid motion")
        slots[label] = ids.index(ident)
        if label != "attack100end":
            name = f"fitmetaknightbodymainc00{label}.omo".encode("ascii")
            need(clips.get(name) == [True], "rapid animation")
        if label == "attack100start":
            need(ident not in scripts, "recheck rapid start")
        else:
            seq = layout.walk(scripts[ident], sizes)
            need(any(op in ground.HITS for op, _ in seq), "rapid script")
    need(len(set(slots.values())) == 3, "aliased rapid motion")
    body = "fighter/rockman/script/animcmd/body/"
    duplicates = motion_table(read(body+"motion.mtable"))
    jab = key("attack11")
    seq = layout.walk(ground.moves.scripts(read(body+"game.bin"))[jab], sizes)
    need(duplicates.count(jab) == 2 and any(op in ground.HITS for op, _ in seq), "duplicate jab")
    return dict(rapid=slots, ambiguous=[i for i, k in enumerate(duplicates) if k == jab])


def inspect_sources(base_game, update, reference, image, floor):
    """Recheck raw source, independent command anchors and prior actor evidence."""
    for path, kind, version in ((base_game, "base", 16), (update, "update", 304)):
        need(ready._title(path) == (ready.TITLE_IDS[kind], version), "wrong title revision")
    need(ready._matching_update(update/"code/cross_f.rpx"), "different program")
    dump = ground.moves.roster.Dump(base_game, update)
    sizes = aerial_roster.command_widths(image)

    def read(path):
        _, stored, size, _ = dump.files[path]
        need(0 < stored <= 24 << 20 and 0 < size <= 24 << 20, "bad resource length")
        return dump.read(path)

    def same(value):
        return json.dumps(value, sort_keys=True, allow_nan=False)

    expected = {
        "ryu": dict.fromkeys(PAIRS, "no_exact_motion"),
        "pikmin": dict.fromkeys(("catchturn", "catchattack", *THROWS), "no_body_script"),
        "rockman": {"attack11": "ambiguous_motion"},
        "metaknight": {"attack11": "no_exact_motion"},
    }
    fresh = {}
    need(reference is not None, "missing independent anchors")
    for actor in (ground.moves.bindings.ACTOR, *expected):
        for entry in ("motion.mtable", "game.bin"):
            path = f"fighter/{actor}/script/animcmd/body/{entry}"
            need(dump.package(path)[0].is_relative_to(dump.patch), "wrong body package")
        ground.fighter(dump, actor, fresh, reference)
        need(same(fresh[actor]) == same(floor["fighters"][actor]), "different ground record")
    for actor, missing in expected.items():
        statuses = fresh[actor]["status"]
        need({k: v for k, v in statuses.items() if v not in ("positive_field_2", "review_field_2")}
             == missing, "different gap identities")
    need(fresh["rockman"]["duplicate_jab_equal_fields"] is True
         and fresh["metaknight"]["variants"]["attack100"] == "review_field_2"
         and fresh["pikmin"]["weapon_only"] == ["catchattack", *THROWS], "different route")

    body = "fighter/ryu/script/animcmd/body/"
    frames = {}
    animation = ground.moves.animation_names(read("fighter/ryu/motion/body/main.pac"),
                                             frame_counts=frames)
    variants = pairs(motion_table(read(body+"motion.mtable")),
                     read("param/fighter/fighter_param_vl_ryu.bin"), animation, frames,
                     ground.moves.scripts(read(body+"game.bin")), sizes)
    base = "fighter/pikmin/script/animcmd/"
    frames = {}
    animation = ground.moves.animation_names(read("fighter/pikmin/motion/y/main.pac"),
                                             frame_counts=frames)
    weapon = base+"weapon/"
    # The five other tables have no named motion. This is one shared
    # animation identity and six command directories, never six animations.
    for group in WEAPONS[1:]:
        need(motion_table(read(weapon+group+"/motion.mtable")) == [0], "new weapon selector")
    article = articles(motion_table(read(weapon+"pikmin/motion.mtable")), animation, frames,
                       {g: ground.moves.scripts(read(weapon+g+"/game.bin")) for g in WEAPONS}, sizes)
    for cue in ("expression", "sound"):
        data = ground.moves.scripts(read(base+"body/"+cue+".bin"))[key("catchturn")]
        ground.moves.probe(data)
        layout.walk(data, sizes)
    jabs = jab_scripts(read, sizes)
    # These describe supplemental observations. No link in the canonical
    # roster changes and none of these identifies a live command dispatch.
    summary = dict(variant_pairs=len(variants), variant_scripts=sum(map(len, variants.values())),
                   article_pummel_scripts=len(article["catchattack"]),
                   article_throw_identities=len(article)-1, article_throw_applications_verified=0,
                   article_throw_layouts=sum(len(article[k]) for k in THROWS),
                   article_throw_timer_patterns=sum(len({r["physical_timers"] for r in article[k].values()})
                                                    for k in THROWS),
                   pivot_grabs_without_game_script=1, ambiguous_jab_selectors=1,
                   separate_rapid_jabs=1, gameplay_accepted=False)
    return summary, dict(variants=variants, articles=article, jabs=jabs)
