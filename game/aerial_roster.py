"""Build in-memory fighter body lookups from a local USA v16/v304 installation.

python -B game/aerial_roster.py --game BASE --update UPDATE --reference ZSS_FINISH [--image IMAGE]

Trace identity only. No guest access, runtime timing or gameplay approval.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
import hero_moves as moves
import aerial_layout as layout
from aerial_markers import whole
import base_readiness as ready
from game.aerial_bindings import (ACTOR, BODY, COMMANDS, Aerial, Bindings, DamageProbe, FlagSite, Pair,
                                  inspect, load_reports, read, require)


def damage_probe(script):
    """Locate delete → change on a deleted ID. Never infer slot compaction.

    Independently walk physical command boundaries after the incomplete
    timer trace. No inferred resume of the interpreter at this write.
    """
    trace = {}
    if moves.flag13_commands(script, diagnostic=trace) is not None or "unresolved_damage_slot" not in trace:
        return None
    seq = layout.walk(script, moves.LINEAR)
    # An optional attack-reference command separates the first timer and SET.
    start = 2 if len(seq) > 1 and seq[1][0] == layout.REF else 1
    ops = [op for op, _ in seq[start:]]
    if (seq[0][0] != moves.ABS or len(ops) != 12 or ops[4] not in (moves.ABS, moves.WAIT)
            or ops != [moves.SET[0], moves.ABS, 0x14FCC7E4, 0x7075DC5A, ops[4],
                       moves.DELETE_HITBOX, moves.CHANGE_DAMAGE, moves.ABS, moves.REMOVE_ALL,
                       moves.ABS, moves.CLEAR[0], moves.END]):
        return None
    args = [values for _, values in seq[start:]]
    removed, remaining = args[2][0], args[3][0]
    if (args[0] != moves.SET[1:] or args[10] != moves.CLEAR[1:] or removed == remaining
            or args[2][1] != 0 or args[3][1] != 0
            or args[5] != (removed,) or args[6][0] != removed or trace["declared_slots"] != [remaining]):
        return None
    word = sum(1+len(values) for _, values in seq[:start+6])
    require(trace["stop_word"] == word, "different damage instruction offset")
    opened, hit = whole(seq[0][1]), whole(args[1])
    changed = whole(args[4]) + (hit if ops[4] == moves.WAIT else 0)
    if not opened <= hit < changed < whole(args[7]) < whole(args[9]):
        return None
    return DamageProbe(word, removed, remaining, opened, changed, whole(args[9]))


def command_widths(image):
    with image.open("rb") as stream:
        stream.seek(layout.TABLE_OFFSET)
        return layout.table(stream.read(layout.COUNT * 12))


def bind_pair(side, attack, landing, script, extra, *, sizes=None):
    """Bind physical sites without treating unsupported opcodes as no-ops."""
    require(attack != landing and script is not None, "missing fighter attack")
    sites = []
    for motion, body in ((attack, script), (landing, extra)):
        if body is None:
            continue
        moves.signature(body)  # only the boundary and terminator checks
        if sizes is not None:
            digest = sha256(body).hexdigest()
            word = 0
            for op, args in layout.walk(body, sizes):
                if (op, *args) in (moves.SET, moves.CLEAR):
                    sites.append(FlagSite(motion, digest, word, op == moves.SET[0]))
                word += 1 + len(args)
    return Pair(side, attack, landing, extra is not None, sha256(script).hexdigest(),
                damage_probe(script), None if sizes is None else tuple(sites))


def bind_actor(dump, actor, verified, *, sizes=None):
    require(actor in moves.roster.outfits.NAMES, "unknown roster actor")
    body = f"fighter/{actor}/script/animcmd/body/"

    def resource(path):
        _, stored, size, _ = dump.files[path]
        require(0 < stored <= 24 << 20 and 0 < size <= 24 << 20, "invalid fighter resource size")
        return dump.read(path)

    binary = resource(body+"motion.mtable")
    params = resource(f"param/fighter/fighter_param_vl_{actor}.bin")
    require(moves.roster.aligned_params(params, binary), "misaligned fighter parameters")
    ids = [x for x, in struct.iter_unpack(">I", binary)]
    names = moves.animation_names(resource(f"fighter/{actor}/motion/body/main.pac"))
    scripts = moves.scripts(resource(body+"game.bin"))
    pairs = []
    for side in Aerial:
        suffix = "air"+side.value.lower()
        attack, _, script = moves.link(actor, "attack"+suffix, ids, params, names, scripts)
        landing, _, extra = moves.link(actor, "landing"+suffix, ids, params, names, scripts)
        pairs.append(bind_pair(side, attack, landing, script, extra, sizes=sizes))
    return Bindings(tuple(pairs), sha256(binary).hexdigest(), verified.script_packages,
                    verified.parameter_files, verified.shared_names, actor)


def inspect_roster(game, update, reference, image=None):
    for path, kind, version in ((game, "base", 16), (update, "update", 304)):
        require(ready._title(path) == (ready.TITLE_IDS[kind], version), "wrong title revision")
    require(ready._matching_update(update/"code/cross_f.rpx"), "different program")
    dump = moves.roster.Dump(game, update)
    verified = inspect(dump.patch, reference)
    labels = load_reports(reference/"reports")[COMMANDS]
    path = BODY+"/game.bin"
    script = read(reference/"references/source-contracts-update"/path)
    require(script == dump.read(path.removeprefix("data/")), "different body revision")
    moves.verify_delete_reference(moves.scripts(script), labels)
    moves.verify_damage_reference(dump, reference, labels)
    sizes = None if image is None else command_widths(image)
    result = {}
    for actor in moves.roster.outfits.NAMES:
        package, _, _ = dump.package(f"fighter/{actor}/script/animcmd/body/game.bin")
        require(package.is_relative_to(dump.patch), "different body package")
        result[actor] = bind_actor(dump, actor, verified, sizes=sizes)
    zss = result[ACTOR]
    require(all(verified.match_body(ACTOR, zss.table_digest, p.attack, p.landing) == p.side
                for p in zss.pairs), "different reference pair")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("game", "update", "reference"):
        parser.add_argument("--"+key, required=True, type=Path)
    parser.add_argument("--image", type=Path, help="verify command widths and bind direct landing-flag sites")
    try:
        bindings = inspect_roster(**vars(parser.parse_args()))
    except (OSError, ValueError, KeyError, TypeError, IndexError, AttributeError, struct.error, zlib.error):
        parser.exit(1, "Cannot verify this revision or fighter body package.\n")
    pairs = [pair for b in bindings.values() for pair in b.pairs]
    if all(p.flag_sites is not None for p in pairs):
        print(f"Located {sum(len(p.flag_sites) for p in pairs)} direct landing-flag sites without inferring execution.")
    print(f"Bound {len(pairs)} aerial pairs on {len(bindings)} fighters. "
          f"{sum(p.damage_probe is not None for p in pairs)} unresolved damage sites located. "
          "No live dispatch or damage attribution verified.")
