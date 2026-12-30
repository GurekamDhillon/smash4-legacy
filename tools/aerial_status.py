"""Join private v304 actor scripts, landing attributes and simulated adapter events.

For each actor, use the existing local mscdec export of the actor's body
MSC as <actor>.mscdec.c under private/. Checked against the local default
mscdec output without symbols. A different source or export needs review.
Compile tests/game/aerial_entry.cpp with C++20, -I runtime/ppc and
-ffp-contract=off. Pass BASE UPDATE ZSS_FINISH PRIVATE_EXPORTS PROGRAM.
Never publish scripts, dumps or decompiled output.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from hashlib import sha256
import argparse
import json
from pathlib import Path
import re
import subprocess
import struct
import zlib

import aerial_revision as ar
from hero_moves import need, landing_rows, roster, SIDES

# Both original script and normalized local decompile. Pellet actor first
# matches the test protocol. The attack IDs come from each motion table.
REVIEWED = {
    "rockman": ("d3cf70bfbadcc1cd9fa2c8a3758078dd04f609d758631b9f7f2bafdcec3d2790",
                "1be501e11eaa408a64f2a8db2c6629ece8a23a6abdcaf28cd762ad56b5311fea"),
    "miifighter": ("073f37fe28cabe93de317b7f436e9a18e4c0ddbe0e8264268a5b972cacff1e0d",
                   "0eee1c24bc0f4d5b1d65b94bd35e8cf3ed36c2fdea6944302e2d16536bc0ca7c"),
    "diddy": ("004e6ed54f256e6fd8e68a3320c0132ded1957fc8672d292a3218566ce45c0e2",
              "fe1cbbf171fafb6b09e7f08df451c7f648315b54cd8d28ae46d9d1bccc7a1ed6"),
    "gamewatch": ("b6fd470effb2d0e5f2d19f04097215b6388091b45f4e636ea163d9a096b5c0fb",
                  "f6fd158ce43e98f157870fefc66e885a8fe606cbd3d907ebbfabe52409e39f5b"),
    "metaknight": ("b43f063ff3f08e6176b28fa49b50fc90c18ec7b78e97ca69c06e27871370f153",
                   "1f8fd6370efdec3c1b2a436664ffda86d978489a2c04d88c3737cdc9ae338d01"),
}


def registrations(text, status, slot):
    pattern = rf"sys_3\(0x1, {slot:#x}, {status:#x}, func_(\d+)\);"
    return [int(n) for n in re.findall(pattern, text)]


def witness(actor, text):
    """Check actual callback dispatch as well as the whole reviewed export.

    No script bytes are evaluated. A candidate call path is not proof that a
    match entered it. Interrupts can take precedence over common landing.
    """
    need(sha256(text.encode()).hexdigest() == REVIEWED[actor][1], "changed actor export")
    f = {int(n): " ".join(body.split()) for n, body in re.findall(
        r"^\w+ func_(\d+)\([^)]*\)\n\{\n(.*?)\n\}", text, re.M | re.S)}
    attack = registrations(text, 0x34, 1)
    landing = registrations(text, 0x18, 3)
    need(attack == [315] + {"rockman": [2280], "metaknight": [2276]}.get(actor, []),
         "different attack callback")
    need(landing == ([586, 2249] if actor == "miifighter" else [586]), "different landing callback")
    need("func_319" in f[315] and "func_318()" in f[319] and "func_317()" in f[318],
         "missing common route")
    # Ground test precedes the flag read. A set flag takes the lagged path,
    # a clear flag takes normal landing. Motion completion is tested later.
    order = ["global18 == 0", "0x2100000d", "func_16(0x18,", "func_16(0x16,", "sys_12(0x2712)"]
    pos = [f[317].find(token) for token in order]
    need(min(pos) >= 0 and pos == sorted(pos), "different landing condition")
    need("0x11000002" in f[310] and "0x11000002" in f[586] and "0x300001c" in f[586]
         and "func_587(" in f[586] and "0x20000be" in f[587], "different lag parameter path")
    if actor == "metaknight":
        need("func_2277" in f[2276] and "func_318()" in f[2277], "different interrupt route")
    if actor == "miifighter":
        # Neutral-only temporary flag, restored after the common initializer.
        body = f[2249]
        need("0x6d" in body and body.count("0x2000004e") == 3 and
             body.index("0x2710") < body.index("func_586()") < body.index("0x2711"), "Brawler gate")
    if actor == "rockman":
        need("0x68" in f[2280] and "func_2281" in f[2280] and
             f[2281].index("func_2309(") < f[2281].index("0xe,") <
             f[2281].index("global18") < f[2281].index("0x160,") and
             registrations(text, 0x160, 1) == [2344], "different pellet landing")
        need(all(hex(k) in f[2307] for k in (0x24b, 0x68, 0x24c)) and
             "0x10000084" in f[2309] and "< 0x3" in f[2309] and
             "0x2000007b" in f[2309], "different pellet sequence")


def inspect(view, decoded, attrs):
    need(next(iter(REVIEWED)) == "rockman" and len(REVIEWED) == 5, "adapter row order")
    rows = []
    nonpositive_fields = set()
    set_only = set()
    for actor, (expected, _) in REVIEWED.items():
        path = f"fighter/{actor}/script/msc/{actor}.mscsb"
        need(sha256(view.read(path)).hexdigest() == expected, "different actor bytecode")
        export = (decoded / (actor + ".mscdec.c")).resolve(strict=True)
        need(export.parent == decoded and export.stat().st_size < 2 << 20, "private export required")
        witness(actor, export.read_text(encoding="utf8"))
        actions = ar.actions(view, actor)
        raw = view.read(f"fighter/{actor}/script/animcmd/body/motion.mtable")
        ids = [n for n, in struct.iter_unpack(">I", raw)]
        for i, side in enumerate(SIDES):
            for prefix, motion in (("attackair", 0x68+i), ("landingair", 0x6d+i)):
                need(ids[motion] == zlib.crc32((prefix + side).encode()), "unexpected motion")
            meta = actions[side][3]
            if meta["field_2"] <= 0:
                nonpositive_fields.add((actor, side))
            if meta["signature"] == "set_only":
                set_only.add((actor, side))
        if actor == "rockman":
            for label, index in (("attackairnstart", 0x24b), ("attackairnend", 0x24c)):
                need(ids[index] == zlib.crc32(label.encode()), "different pellet motion")
        rows.append(attrs[roster.outfits.NAMES[actor]][1])
    need(nonpositive_fields == {("rockman", "n"), ("miifighter", "n")}, "different signed timing issues")
    need(set_only == {("diddy", "n"), ("gamewatch", "hi"), ("gamewatch", "lw"),
                      ("metaknight", "n")}, "different flag issues")
    return rows


def run(game, update, reference, decoded, program):
    decoded = decoded.resolve(strict=True)
    need(decoded.is_relative_to(roster.ROOT / "private"), "keep local exports private")
    view = ar.Dump(game, update)
    report = json.loads((reference / "reports/source-zss-attributes.json").read_text(encoding="utf8"))
    attrs = landing_rows(view.read("param/fighter/fighter_param.bin"), report)
    rows = inspect(view, decoded, attrs)
    data = "".join(" ".join(map(str, row)) + "\n" for row in rows)
    test = subprocess.run([program.resolve(strict=True)], input=data, text=True, timeout=30,
                          capture_output=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0) |
                          getattr(subprocess, "IDLE_PRIORITY_CLASS", 0))
    need(test.returncode == 0 and test.stdout.strip() == "branches=1000 restores=900 gameplay_accepted=0",
         "adapter comparison failed")
    return dict(actors=len(rows), motion_pairs=25, common=24, custom_neutral=1, branches=1000, restores=900,
                set_only=4, zero_fields=2, live_flag_observed=False, timing_verified=False, accepted=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("game", "update", "reference", "decoded", "program"):
        parser.add_argument(key, type=Path)
    print(json.dumps(run(**vars(parser.parse_args())), sort_keys=True))
