"""Check private update motion identities against the matching local reports.

Read only. No game, asset extractor, networking or guest memory access.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from dataclasses import dataclass
from enum import Enum
from hashlib import sha256
import json
from pathlib import Path
import re
import struct
import zlib


class Aerial(Enum):
    Neutral = "N"
    Forward = "F"
    Back = "B"
    Up = "Hi"
    Down = "Lw"


# This export contains a body motion table for just one fighter. Projectiles
# and other articles have their own scripts, sometimes with the same CRC.
ACTOR = "szerosuit"
BODY = f"data/fighter/{ACTOR}/script/animcmd/body"
TABLE = "source-updated-motion-table.json"
NAMES = "original-body-action-names.json"
MOVES = "source-updated-move-action-params.json"
GROUPS = "source-updated-fighter-params.json"
COMMANDS = "source-acmd-updated-commands.json"


@dataclass(frozen=True)
class DamageProbe:
    """Physical script coordinates only. No assignment of damage to a survivor."""
    word: int
    slot: int
    remaining: int
    set_request: int
    change_request: int
    clear_request: int


@dataclass(frozen=True)
class FlagSite:
    """Physical landing-flag instruction. A site says nothing about execution."""
    motion: int
    script_digest: str
    word: int
    enabled: bool


@dataclass(frozen=True)
class Pair:
    side: Aerial
    attack: int
    landing: int
    landing_script: bool
    script_digest: str | None = None
    damage_probe: DamageProbe | None = None
    # None if no verified command table was supplied. Empty means neither
    # script contains a direct flag instruction at a physical boundary.
    flag_sites: tuple[FlagSite, ...] | None = None


@dataclass(frozen=True)
class Bindings:
    pairs: tuple[Pair, ...]
    table_digest: str
    script_packages: int
    parameter_files: int
    shared_names: int
    actor: str = ACTOR

    def match_body(self, actor, table_digest, attack, landing):
        """Compare two reported body indices. This cannot detect a landing."""
        if (actor != self.actor or table_digest != self.table_digest or
                type(attack) is not int or type(landing) is not int):
            return None
        return next((p.side for p in self.pairs
                     if p.attack == attack and p.landing == landing), None)

    def match_damage_write(self, actor, table_digest, attack, landing, script_digest, word):
        """Locate a disputed body instruction in a trace. This cannot establish its effect."""
        side = self.match_body(actor, table_digest, attack, landing)
        if side is None or type(word) is not int or type(script_digest) is not str:
            return None
        return next((p.damage_probe for p in self.pairs if p.side == side and p.damage_probe and
                     p.script_digest == script_digest and p.damage_probe.word == word), None)

    def match_flag_write(self, actor, table_digest, attack, landing, motion, script_digest, word, enabled):
        """Match a direct write reported by an observer. Never infer a clear
        at end, a timer, a call target, or a landing from this lookup.
        """
        side = self.match_body(actor, table_digest, attack, landing)
        if (side is None or type(motion) is not int or type(script_digest) is not str
                or type(word) is not int or type(enabled) is not bool):
            return None
        site = FlagSite(motion, script_digest, word, enabled)
        return next((p.side for p in self.pairs if p.side == side and p.flag_sites
                     and site in p.flag_sites), None)


def require(valid, reason):
    if not valid:
        raise ValueError(reason)


def read(path, limit=1 << 20):
    with path.open("rb") as file:
        data = file.read(limit + 1)
    require(0 < len(data) <= limit, "empty or oversized input")
    return data


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), "duplicate JSON key")
    return obj


def load_reports(folder):
    manifest = json.loads(read(folder / "source-ticks.json", 12 << 20),
                          object_pairs_hook=unique)
    require(manifest["schema"] == "source-ticks/1", "unknown tick report")
    digests = manifest["inputs_sha256"]
    reports = {}
    # Open only fixed local names. Never treat manifest keys as paths.
    for name in (TABLE, NAMES, MOVES, GROUPS, COMMANDS):
        data = read(folder / name)
        require(sha256(data).hexdigest() == digests[name], "stale source report")
        reports[name] = json.loads(data, object_pairs_hook=unique)
    return reports


def check_motion_table(binary, report):
    require(sha256(binary).hexdigest() == report["sha256"] and len(binary) % 4 == 0,
            "body motion table mismatch")
    ids = [value for value, in struct.iter_unpack(">I", binary)]
    rows = report["rows"]
    require(len(rows) == len(ids), "incomplete motion table")
    for i, row in enumerate(rows):
        require(type(row["index"]) is int and row["index"] == i
                and type(row["hash"]) is int and row["hash"] == ids[i],
                "motion row mismatch")
    return ids


def bind(reports, binary):
    ids = check_motion_table(binary, reports[TABLE])
    require(isinstance(reports[NAMES], list), "invalid body name list")
    group, = (g for g in reports[GROUPS] if g["index"] == 0)
    require(type(group["index"]) is int and group["type"] == "ParamGroup"
            and group["entry_count"] == len(ids)
            and group["entry_size"] == 6 and len(group["values"]) == 6 * len(ids),
            "PARAM group 0 does not align with the body table")
    scripts = [s for s in reports[COMMANDS] if s["file"] == BODY + "/game.bin"]

    def motion(label):
        filename = f"FitSZerosuitBodyMainC05{label}.omo"
        require(reports[NAMES].count(filename) == 1, "missing or ambiguous body label")
        key = zlib.crc32(label.lower().encode("ascii"))
        require(ids.count(key) == 1, "missing or ambiguous motion slot")
        found = [s for s in scripts if s["hash"] == key]
        require(len(found) <= 1 and all(type(s["hash"]) is int
                and isinstance(s["commands"], list) and s["commands"] for s in found),
                "invalid body script")
        return ids.index(key), bool(found)

    pairs = []
    for side in Aerial:
        label = "AttackAir" + side.value
        attack, scripted = motion(label)
        landing, has_landing_script = motion("LandingAir" + side.value)
        require(scripted, "missing fighter body attack script")
        move, = (m for m in reports[MOVES]["moves"] if m["motion"] == label)
        fields = [v["value"] for v in group["values"][6 * attack:6 * attack + 6]]
        require(type(move["source_action_index"]) is int
                and move["source_action_index"] == attack and move["raw_values"] == fields
                and move["faf"] == fields[2], "attack action parameters disagree")
        pairs.append(Pair(side, attack, landing, has_landing_script))
    return tuple(pairs)


def inspect(patch: Path, reference: Path):
    """Use one extracted update's content/patch and the matching report root."""
    contracts = reference / "references/source-contracts-update"
    params = reference / "references/source-params-update"
    require(read(patch / "resource") == read(contracts / "resource") == read(params / "resource"),
            "different update resource indexes")
    entries = read(patch / "patchlist").split(b"\0")
    scripts = [part.split(b"/")[2].decode("ascii") for part in entries
               if re.fullmatch(rb"data/fighter/[a-z0-9_]+/script/packed", part)]
    actors = re.findall(r"^data/param/fighter/fighter_param_vl_([a-z0-9_]+)\.bin\tFILE\t",
                        read(params / "param_paths.txt").decode("utf-8-sig"), re.M)
    require(scripts.count(ACTOR) == actors.count(ACTOR) == 1
            and len(set(scripts)) == len(scripts) and len(set(actors)) == len(actors),
            "missing or duplicate actor record")
    package = patch / f"data/fighter/{ACTOR}/script/packed"
    require(package.is_file() and package.stat().st_size > 0, "missing body script package")
    reports = load_reports(reference / "reports")
    pairs = bind(reports, read(contracts / BODY / "motion.mtable"))
    return Bindings(pairs, reports[TABLE]["sha256"], len(scripts), len(actors),
                    len(set(scripts) & set(actors)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("patch", type=Path, help="extracted update content/patch")
    parser.add_argument("reference", type=Path, help="folder with references/ and reports/")
    args = parser.parse_args()
    try:
        b = inspect(args.patch, args.reference)
    except (OSError, ValueError, KeyError, TypeError, IndexError, AttributeError, RecursionError):
        parser.exit(1, "Aerial identity check failed. Incomplete or inconsistent private inputs.\n")
    print(f"Update contains {b.script_packages} script package names, {b.parameter_files} "
          f"fighter parameter names and {b.shared_names} exact matches.")
    print(f"Verified one body with {len(b.pairs)} aerial pairs. "
          f"{sum(p.landing_script for p in b.pairs)} of {len(b.pairs)} landings have "
          "a dedicated gameplay script. Live actor attribution remains unverified.")


if __name__ == "__main__":
    main()
