"""Read the names of stages and fighters from the player's own Smash 4 dump, and give every fighter ten costume slots.

    python tools/presentation/tables.py --game "<game folder>" --update "<update folder>" --out private/tables

Writes stages.txt with the names, and param/ui/ui_character_db.bin, the game's own table with room for the outfits of
recolor.py. Without --out it only says what it found. Both are made from the game: keep them in private/.
See docs/presentation/TABLES.md. SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from pathlib import Path
import re
import struct
import sys

from dump import Dump, Invalid, need
import outfits
import recolor
import stages

CHARACTERS, MESSAGES = "param/ui/ui_character_db.bin", "ui/message/melee.msbt"
# The table's rows 1 to 58 are the fighters in this order. The select screen's own order in it fits the real one.
FIGHTERS = """miifighter miiswordsman miigunner mario donkey link samus yoshi kirby fox pikachu luigi captain ness peach koopa zelda
sheik marth gamewatch ganon falco wario metaknight pit szerosuit pikmin diddy dedede ike lucario robot toonlink lizardon sonic
mariod rosetta wiifit littlemac murabito palutena reflet duckhunt koopajr shulk purin lucina pitb gekkouga pacman rockman mewtwo
ryu lucas roy cloud bayonetta kamui""".split()
WIDTH, ID, COUNT, VOICES, NAMES, SLOTS = 53, 0, 7, 21, 37, 16      # columns. Voices and names have one for each slot
FORMS = {1: "B", 2: "b", 3: "H", 4: "h", 5: "I", 6: "i", 7: "f"}
OTHER_NAME = {"mariod": "Drmario"}
STAGE_LABELS = {"DxShrine": "Temple", "BattleFieldL_f": "BattleField_l", "PunchOut2": "PunchOut"}    # not named like their folder


def values(data, where):
    """[(where it is, its form, value)] of a parameter file. A group's value is its number of rows."""
    need(data[:2] == b"\xff\xff" and len(data) > 8, where, "not a parameter file")
    at, found = 8, []
    try:
        while at < len(data):
            kind, at = data[at], at + 1
            if kind in FORMS:
                form = ">" + FORMS[kind]
                found.append((at, form, struct.unpack_from(form, data, at)[0]))
                at += struct.calcsize(form)
            elif kind == 8:
                size = struct.unpack_from(">I", data, at)[0]
                need(at + 4 + size <= len(data), where, "cut short")
                found.append((at + 4, "text", data[at + 4:at + 4 + size].decode("utf-8", "replace")))
                at += 4 + size
            else:
                need(kind == 0x20, where, "an unknown kind of value")
                found.append((at, "group", struct.unpack_from(">I", data, at)[0]))
                at += 4
    except struct.error:
        raise Invalid(f"{where}: cut short") from None
    return found


def characters(data):
    """{fighter: its row of (where, form, value)} from the character table."""
    found = values(data, CHARACTERS)
    need(found and found[0][1] == "group" and len(found) - 1 == found[0][2] * WIDTH, CHARACTERS, "another layout")
    rows = [found[i:i + WIDTH] for i in range(1, len(found), WIDTH)]
    table = {row[ID][2]: row for row in rows}
    need(len(table) == len(rows) and all(n in table for n in range(1, len(FIGHTERS) + 1)), CHARACTERS, "a fighter is missing")
    for name, row in zip(FIGHTERS, (table[n] for n in range(1, len(FIGHTERS) + 1))):
        need(1 <= row[COUNT][2] <= SLOTS, name, "a number of costumes out of range")
        need(all(row[start + slot][2] for start in (VOICES, NAMES) for slot in range(row[COUNT][2])), name, "a slot without a name")
    return {name: table[n + 1] for n, name in enumerate(FIGHTERS)}


def with_new_slots(data, recipes):
    """The same table with the outfits of recolor.py. A new slot has the names of the costume it was made from."""
    out = bytearray(data)
    table = characters(data)

    def put(cell, value):
        at, form, _ = cell
        struct.pack_into(form, out, at, value)

    for fighter, two in recipes.items():
        row = table[fighter]
        need(row[COUNT][2] == recolor.FIRST, fighter, "does not have eight costumes")
        for slot, recipe in enumerate(two, recolor.FIRST):
            for start in (VOICES, NAMES):
                put(row[start + slot], row[start + recipe["from"]][2])
        put(row[COUNT], recolor.FIRST + len(two))
    return bytes(out)


def messages(data, where):
    """{label: text} of a message file (MSBT)."""
    need(data[:8] == b"MsgStdBn", where, "not a message file")
    end = ">" if data[8:10] == b"\xfe\xff" else "<"
    labels, texts = {}, []
    try:
        at = 32
        for _ in range(struct.unpack_from(end + "H", data, 14)[0]):
            kind, size = struct.unpack_from(end + "4sI", data, at)
            start = at + 16
            need(start + size <= len(data), where, "cut short")
            if kind == b"LBL1":
                for group in range(struct.unpack_from(end + "I", data, start)[0]):
                    count, place = struct.unpack_from(end + "II", data, start + 4 + 8 * group)
                    place += start
                    for _ in range(count):
                        size_of = data[place]
                        labels[data[place + 1:place + 1 + size_of].decode("ascii")] = struct.unpack_from(end + "I", data, place + 1 + size_of)[0]
                        place += 5 + size_of
            elif kind == b"TXT2":
                count = struct.unpack_from(end + "I", data, start)[0]
                places = [*struct.unpack_from(f"{end}{count}I", data, start + 4), size]
                form = "utf-16-be" if end == ">" else "utf-16-le"
                texts = [data[start + a:start + b].decode(form, "replace").rstrip("\0") for a, b in zip(places, places[1:])]
            at = start + (size + 15) // 16 * 16
    except (struct.error, IndexError, UnicodeDecodeError):
        raise Invalid(f"{where}: damaged") from None
    need(all(n < len(texts) for n in labels.values()), where, "a label without a text")
    return {label: texts[n] for label, n in labels.items()}


def plain_text(text):
    return re.sub(r"\s+", " ", re.sub(r"[\x00-\x08\x0e-\x1f]", "", text)).strip()


def stage_names(dump, texts):
    """{stage ID: name} for every normal stage the game has a name for."""
    ids = [stage.split("/")[1] for stage in stages.stages(dump) if stage.startswith("melee/")]
    return {i: name for i in ids if (name := plain_text(texts.get("MmelStageN_" + STAGE_LABELS.get(i, i), "")))}


def costume_names(row, fighter, texts):
    """The name the game shows for each costume, such as Larry for the second one of Bowser Jr."""
    label = OTHER_NAME.get(fighter, fighter).casefold()
    own = {m[1]: plain_text(text) for key, text in texts.items()
           if (m := re.fullmatch(r"MmelCharaN_(\d\d)_(\w+)", key)) and m[2].casefold() == label}
    return [own.get(f"{row[NAMES + slot][2]:02}", "") for slot in range(row[COUNT][2])]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--game", type=Path, required=True, help="extracted base game")
    parser.add_argument("--update", type=Path, required=True, help="extracted update")
    parser.add_argument("--out", type=Path, help="write stages.txt and the new table here")
    args = parser.parse_args(argv)
    try:
        if args.out:
            recolor.check_output(args.out, folder=True)
        dump = Dump(args.game, args.update)
        data, texts = dump.read(CHARACTERS), messages(dump.read(MESSAGES), MESSAGES)
        table, names = characters(data), stage_names(dump, texts)
        bodies = outfits.outfits(dump.files)
        # The inventory skips fighters with no body or stock icon. Check IDs before counting their slots.
        expected = set(FIGHTERS).difference(recolor.MIIS)
        need(bodies.keys() == expected, CHARACTERS, "missing or unexpected fighter in the outfit inventory")
        for fighter, (whole, _) in bodies.items():      # the table and the files say the same, or the order above is wrong
            need(table[fighter][COUNT][2] == whole, fighter, "has another number of costumes in the table than in the files")
            need(all(costume_names(table[fighter], fighter, texts)), fighter, "has a costume without a name")
        new = with_new_slots(data, recolor.recipes())
        if args.out:
            recolor.publish(args.out / CHARACTERS, new)
            recolor.publish(args.out / "stages.txt", ("s4-names-1\n" + "".join(f"{i}\t{n}\n" for i, n in sorted(names.items()))).encode())
    except (Invalid, OSError) as error:
        print(f"Cannot be used. {error}", file=sys.stderr)
        return 2
    counts = [row[COUNT][2] for row in characters(new).values()]
    print(f"{len(names)} stage names. {len(bodies)} fighters checked against their files. "
          f"{sum(c >= outfits.LEAST for c in counts)} have {outfits.LEAST} slots or more in the new table.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
