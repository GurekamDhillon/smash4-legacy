"""Private, read-only source coverage. No extraction, gameplay approval or tracker points.

Python 3.12: python -B tools/hero_roster.py --game BASE --update UPDATE --dlc DLC
    --legacy ARCHIVE.zip --melee DISC.iso --report private/roster-sources.json
Inputs stay local. A new report is created exclusively in the private directory.
"""
import argparse
import collections
import json
from pathlib import Path
import re
import struct
import sys
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / x) for x in ("tools/presentation", "tools", "game")]
import legacy_te_inventory as te
import outfits
import prepare
import tables as css
from dump import Dump, Invalid

DLC = {"roy", "lucas", "mewtwo", "ryu", "kamui", "cloud", "bayonetta"}
AERIALS = tuple("attackair" + side for side in ("n", "f", "b", "hi", "lw"))
MOVEMENT = ("dash", "turnrun", "run", "jumpsquat", "jumpfront", "fall", "escapeair")
MOTIONS = MOVEMENT + AERIALS + tuple(
    x.replace("attack", "landing") for x in AERIALS)


def require(ok):
    if not ok:
        raise ValueError("invalid or unsupported input")


def course():
    data = json.loads((ROOT / "tracker/public/course.json").read_text(encoding="utf8"))
    checks = next(s["checks"] for s in data["stages"] if s["id"] == "roster")
    fighters = [c for c in checks if c["id"].startswith("fighter-")]
    require(len(fighters) == len(outfits.NAMES) == 58 and
            {c["name"] for c in fighters} == set(outfits.NAMES.values()))
    return {c["name"]: c for c in fighters}


def legacy(path):
    # Costume slot assignments and PAC filenames are separate evidence.
    # Some vanilla slots inherit their body from the base game.
    with zipfile.ZipFile(path) as archive:
        entries = [i for i in archive.infolist() if not i.is_dir()]
        files = {i.filename.casefold(): i for i in entries}
        require(len(files) == len(entries))
        guide = te._read(archive, files[te.SLOTS + "ids and info.txt"])
        te._costumes(archive, files, guide)
        result = {}
        for idx, raw in re.findall(rb"(?m)^(\d\d)\s*=\s*([^\r\n]+)", guide):
            label = raw.decode("ascii").split(" / ")[0].strip()
            label = "King Dedede" if label == "Dedede" else label
            require(label not in result)
            data = te._read(archive, files[te.SLOTS + idx.decode() + ".masq"])
            pairs = list(zip(data[::2], data[1::2]))
            slots = [i for _, i in pairs[:pairs.index((12, 0))]]
            require(len(set(slots)) == len(slots))
            result[label] = slots
        return result, {k for k, i in files.items() if i.file_size and not i.flag_bits & 1}


def legacy_row(code, name, tables, members):
    folder = "pokelizardon" if code == "lizardon" else code
    slots = tables.get(name, [])
    prefix = f"{te.PF}fighter/{folder}/fit{folder}"
    return {"slots": slots, "pac_entries": [s for s in slots if f"{prefix}{s:02}.pac" in members],
            "without_pac_entry": [s for s in slots if f"{prefix}{s:02}.pac" not in members]}


def melee_refs(path, *, include_parameters=False):
    # Same FST / DAT layout as melee_stats.py. Read only the required ranges.
    with path.open("rb") as disc:
        size = path.stat().st_size

        def read(at, n):
            require(0 <= at <= size - n and 0 < n <= 8 << 20)
            disc.seek(at)
            data = disc.read(n)
            require(len(data) == n)
            return data

        require(read(0, 8) == b"GALE01\x00\x02")
        fst = read(*struct.unpack(">II", read(0x424, 8)))
        count, = struct.unpack_from(">I", fst, 8)
        require(12 * count < len(fst))
        wanted = {"Pl" + c + ".dat" for c in prepare.FILES.values()} | {"PlCo.dat"}
        found = {}
        for i in range(1, count):
            s, at, n = struct.unpack_from(">III", fst, 12*i)
            if s >> 24:
                continue
            start = count * 12 + s
            name = fst[start:fst.index(b"\0", start)].decode("ascii")
            if name in wanted:
                require(name not in found)
                found[name] = (at, n)

        def attrs(code, fields):
            base, length = found[f"Pl{code}.dat"]

            def field(at, fmt):
                require(0 <= at <= length - struct.calcsize(fmt))
                return struct.unpack(fmt, read(base + at, struct.calcsize(fmt)))

            data, relocs = field(4, ">II")
            root, = field(32 + data + 4 * relocs, ">I")
            offset, = field(32 + root, ">I")
            block = field(32 + offset, f">{max(fields.values())+4}s")[0]
            row = {key: round(struct.unpack_from(">f", block, at)[0], 6) for key, at in fields.items()}
            if code != "Co":
                row["max_jumps"], = struct.unpack_from(">i", block, 0x58)
            return row

        rows = {k: attrs(v, prepare.FLOATS) for k, v in prepare.FILES.items()}
        fox = rows["Fox"]
        require((fox["dash_max_velocity"], fox["gravity"], fox["weight"]) == (2.2, .23, 75.))
        list(prepare.encode({"rules": attrs("Co", prepare.RULES), "fighters": rows}))
        return rows if include_parameters else set(rows)


def aligned_params(blob, motion):
    # Group zero has six tagged byte fields per motion. As in
    # game/aerial_bindings.py, require the body table to agree before
    # associating an action with a row. No timing values are exported.
    if not motion or len(motion) % 4 or blob[:9] != b"\xff\xff" + bytes(6) + b"\x20":
        return False
    count = len(motion) // 4
    end = 13 + 12 * count
    return (len(blob) >= end and int.from_bytes(blob[9:13], "big") == count
            and blob[13:end:2] == b"\2" * (6 * count))


def actions(motion, game):
    # Count actual ACMD directory entries, never byte matches in script payloads.
    require(motion and len(motion) % 4 == 0 and game[:8] == b"ACMD\0\0\0\2")
    count, = struct.unpack_from(">I", game, 8)
    end = 16 + 8 * count
    require(0 < count and end <= len(game))
    commands = {}
    for key, at in struct.iter_unpack(">II", game[16:end]):
        require(end <= at < len(game) and key not in commands)
        commands[key] = at
    table = collections.defaultdict(list)
    for i, (key,) in enumerate(struct.iter_unpack(">I", motion)):
        table[key].append(i)
    result = {}
    for label in MOTIONS:
        crc = zlib.crc32(label.encode("ascii"))
        result[label] = {"motion_indices": table[crc], "game_script": crc in commands}
    return result


def inspect_fighter(dump, code, pictures, bodies, tables, members, refs, criterion, css_count=None):
    name = outfits.NAMES[code]
    alias = outfits.OTHER_NAME.get(code, code)
    base = "fighter/" + code + "/"
    missing = {}

    def check(label, path, signature=b""):
        if path not in dump.files:
            missing[label] = "not indexed"
            return b""
        try:
            _, stored, full, _ = dump.files[path]
            require(0 < stored <= 24 << 20 and 0 < full <= 24 << 20)
            data = dump.read(path)
            require(len(data) == full and data.startswith(signature))
            return data
        except (Invalid, OSError, ValueError, zlib.error):
            missing[label] = "unreadable or unexpected header"
            return b""

    mii = code.startswith("mii")
    complete = []
    picture_slots = set(pictures[alias])
    slots = bodies[code] | picture_slots
    # The stock table is authoritative for the number of selectable costumes.
    # A physical body beyond that range can still be required by other modes.
    spare = []
    if css_count is not None:
        require(type(css_count) is int and 1 <= css_count <= css.SLOTS)
        slots |= set(range(css_count))
    roy_spare = (code == "roy" and css_count == 8 and bodies[code] == set(range(9))
                 and picture_slots == set(range(8)))
    if mii and css_count is not None and (css_count != 1 or picture_slots != {0}):
        missing["shared_portraits"] = "unexpected modular picture slots"

    for slot in sorted(slots):
        prefix = f"c{slot:02}/"
        for ext, magic in (("nud", b"NDP3"), ("nut", b"NTWU"), ("vbn", b" NBV")):
            check(prefix + ext, base + "model/body/" + prefix + "model." + ext, magic)
        if roy_spare and slot == 8:
            if not any(k.startswith(prefix) for k in missing):
                spare.append(slot)
            continue
        if mii and slot != 0:
            continue
        for view in outfits.PICTURES:
            paths = pictures[alias].get(slot, {}).get(view, [])
            if len(paths) != 1:
                missing[prefix + view] = "missing" if not paths else "ambiguous"
            else:
                check(prefix + view, paths[0], b"NTWU")
        if not mii and not any(k.startswith(prefix) for k in missing):
            complete.append(slot)
    if not mii and css_count is not None and complete != list(range(css_count)):
        missing["selectable_slots"] = "stock table and complete outfits disagree"
    modular_sources = mii and css_count == 1 and not missing and set(range(outfits.LEAST)) <= bodies[code]
    check("motion_package", base + "motion/body/main.pac", b"KCAP")
    # Dr. Mario's portrait alias also has a different, shorter parameter
    # table in the dump. The body uses its own fighter code for this lookup.
    params = check("fighter_param_vl", "param/fighter/fighter_param_vl_" + code + ".bin", b"\xff\xff")
    scripts = base + "script/animcmd/body/"
    motion = check("motion_table", scripts + "motion.mtable")
    aligned = aligned_params(params, motion)
    if not aligned:
        missing["action_parameters"] = "group zero layout or motion count mismatch"
    game = check("game_script", scripts + "game.bin", b"ACMD")
    try:
        probes = actions(motion, game)
    except (ValueError, struct.error):
        probes = {}
        missing["action_directory"] = "unavailable or invalid"
    gaps = ["target movement and move test", "playable outfit review and provenance"]
    if mii:
        gaps.append("assembled Mii outfits and portraits")
    if name not in refs:
        gaps.append("newcomer movement tuning")
    return dict(name=name, check=criterion, dlc=code in DLC, modular=mii, body_indices=sorted(bodies[code]),
                stock_css_slots=css_count, extra_body_indices=spare, modular_sources=modular_sources,
                native_source_sets=complete, additional_sets_needed=max(0, 10-len(complete)),
                source_findings=missing, legacy_reference=legacy_row(code, name, tables, members),
                action_keys=probes, motion_parameters_aligned=aligned,
                melee_parameter_input_valid=name in refs, unverified=gaps)


def scan(args):
    dump = Dump(args.game, args.update)
    tables, members = legacy(args.legacy)
    refs = melee_refs(args.melee)
    criteria = course()
    bodies = collections.defaultdict(set)
    pictures = collections.defaultdict(lambda: collections.defaultdict(lambda: collections.defaultdict(list)))
    for path in dump.files:
        if m := outfits.BODY.fullmatch(path):
            bodies[m[1]].add(int(m[2]))
        if (m := outfits.PICTURE.fullmatch(path)) and m[1] in outfits.PICTURES and int(m[3]):
            pictures[m[2].lower()][int(m[3])-1][m[1]].append(path)
    stock = css.characters(dump.read(css.CHARACTERS))
    rows = [inspect_fighter(dump, k, pictures, bodies, tables, members, refs, criteria[name], stock[k][css.COUNT][2])
            for k, name in outfits.NAMES.items()]
    dlc = args.dlc / "content" if (args.dlc / "content").is_dir() else args.dlc
    files = [x for d in dlc.iterdir() if d.is_dir() for x in d.iterdir() if x.is_file()]
    summary = dict(fighters=len(rows), native_sets=sum(len(r["native_source_sets"]) for r in rows),
                   extra_bodies=sum(len(r["extra_body_indices"]) for r in rows),
                   modular_sources=sum(r["modular_sources"] for r in rows),
                   additional_sets=sum(r["additional_sets_needed"] for r in rows),
                   native_at_least_ten=sum(len(r["native_source_sets"]) >= 10 for r in rows),
                   dlc_with_source_sets=sum(bool(r["native_source_sets"]) and r["dlc"] for r in rows),
                   dlc_marker_files=sum(x.name == "dummy_content.txt" for x in files),
                   legacy_tables_matched=sum(bool(r["legacy_reference"]["slots"]) for r in rows),
                   melee_inputs=len(refs), action_directories=sum(bool(r["action_keys"]) for r in rows),
                   movement_keys=sum(bool(keys := r["action_keys"]) and
                                     all(len(keys[k]["motion_indices"]) == 1 for k in MOVEMENT) for r in rows),
                   aligned_action_params=sum(r["motion_parameters_aligned"] for r in rows),
                   five_aerial_pairs=sum(bool(keys := r["action_keys"]) and
                                         all(len(keys[k]["motion_indices"]) == 1 and keys[k]["game_script"] and
                                             len(keys[k.replace("attack", "landing")]["motion_indices"]) == 1
                                             for k in AERIALS) for r in rows))
    return dict(scope="private source inventory only", accepted=False, summary=summary, fighters=rows,
                limits="Headers and action keys do not prove execution. Legacy PAC entries are references only. "
                       "Mii components are not outfits. DLC markers do not establish unlocks.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("game", "update", "legacy", "melee", "dlc", "report"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    private = ROOT / "private"
    if private.resolve() != private or args.report.resolve().parent != private or args.report.suffix != ".json":
        parser.error("choose a fresh JSON path directly under private/")
    result = scan(args)
    with args.report.open("x", encoding="utf8") as out:
        json.dump(result, out, indent=2)
    print(json.dumps(result["summary"]))


if __name__ == "__main__":
    main()
