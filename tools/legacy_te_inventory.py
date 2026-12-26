"""Print aggregate metadata from a local Legacy TE 2.5 ZIP, read-only.

    python tools/legacy_te_inventory.py "<archive.zip>"

Only menu labels, selected text headings and costume-slot metadata are read.
Stage, portrait and alternate file counts use directory entries only. No file
is extracted. A label or package count does not establish playable behavior,
the number of selectable stages, or redistribution rights.
"""
import collections
import json
import re
import sys
import zipfile
import zlib


PF = "legacyte/pf/"
SLOTS = PF + "info/costumeslots/"
TABLE = re.compile(SLOTS + r"([0-9]{2})\.masq")
METADATA = {
    "legacyte/cm.bin": 32 * 1024,
    "legacyte/rsbe01.txt": 1024 * 1024,
    "credits.txt": 256 * 1024,
    SLOTS + "ids and info.txt": 16 * 1024,
}


def _read(archive, member):
    """Read only a size-limited, explicitly recognized metadata member."""
    name = member.filename.casefold()
    limit = 102 if TABLE.fullmatch(name) else METADATA.get(name)
    if not limit or member.flag_bits & 1 or not 0 < member.file_size <= limit:
        raise ValueError("invalid metadata")
    with archive.open(member, "r") as stream:
        data = stream.read(limit + 1)
    if len(data) != member.file_size:
        raise ValueError("truncated metadata")
    return data


def _variants(names, pattern):
    """Keep multi-part stage components separate. Strip only the final W/X/Y/Z."""
    stems = collections.defaultdict(set)
    files = collections.Counter()
    for name in names:
        match = pattern.fullmatch(name)
        if not match:
            continue
        stem = match.group(1)
        root, _, tail = stem.rpartition("_")
        if root and tail in ("w", "x", "y", "z"):
            stem, suffix = root, tail
        else:
            suffix = "base"
        stems[stem].add(suffix)
        files[suffix] += 1
    return {
        "files": sum(files.values()),
        "suffixes": {key: files[key] for key in ("base", "w", "x", "y", "z")},
        "filename_stems": len(stems),
        "stems_without_base_file": sum("base" not in s for s in stems.values()),
        "stems_with_xyz": sum(set("xyz") <= s for s in stems.values()),
        "stems_with_wxyz": sum(set("wxyz") <= s for s in stems.values()),
    }


def _costumes(archive, files, guide):
    # IDs and Info.txt specifies a two-byte team / costume ID pair, at most
    # 50 pairs, then a two-byte footer. Ignore all unused bytes after it.
    ids = re.findall(rb"(?m)^([0-9]{2})\s*=\s*\S", guide)
    tables = {match.group(1).encode(): member for name, member in files.items()
              if (match := TABLE.fullmatch(name))}
    if not tables or len(set(ids)) != len(ids) or set(ids) != set(tables):
        raise ValueError("invalid slot index")
    teams = collections.Counter()
    sizes = collections.Counter()
    complete = repeats = 0
    for member in tables.values():
        data = _read(archive, member)
        pairs = list(zip(data[::2], data[1::2]))
        if len(data) % 2 or (12, 0) not in pairs:
            raise ValueError("invalid slot table")
        entries = pairs[:pairs.index((12, 0))]
        colors = [team for team, _ in entries]
        teams.update(colors)
        complete += {0, 1, 3} <= set(colors)
        repeats += len(entries) - len({costume for _, costume in entries})
        sizes[len(entries)] += 1
    return {
        "tables": len(tables), "mapped_slots": sum(teams.values()),
        "tables_by_size": {str(n): v for n, v in sizes.items()},
        "team_slots": {"red": teams[0], "blue": teams[1], "green": teams[3],
                       "other": sum(v for k, v in teams.items() if k not in (0, 1, 3))},
        "tables_with_all_three_teams": complete,
        "repeated_ids_within_tables": repeats,
    }


def _menu(data):
    # Compare known labels only. Never include extracted strings in the report.
    tokens = [s.decode("ascii").lstrip(",|$").split(":")[0]
              for s in re.findall(rb"[ -~]{2,}", data) if re.search(rb"[a-zA-Z]{2}", s)]
    if "Legacy TE 2.5 Code Menu" not in tokens:
        raise ValueError("unrecognized menu")

    def choices(label, expected):
        if tokens.count(label) != 1:
            return 0
        start = tokens.index(label) + 1
        return len(expected) if tokens[start:start+len(expected)] == expected else 0

    def count(labels):
        return sum(tokens.count(label) == 1 for label in labels)

    return {
        "activation_choices": choices("Code Menu Activation", ["Default", "PM 3.6", "OFF"]),
        "alternate_stage_choices": choices("Alternate Stages", ["Enabled", "Random", "OFF"]),
        "friendlies_choices": choices("Endless Friendlies",
                                      ["OFF", "Same Stage", "Random Stage", "Round Robin"]),
        "hitbox_display_choices": choices("Hitbox Display", ["OFF", "ON", "Interpolate"]),
        "navigation_hints": count(("A = Enter Submenu | B = Back/Exit",
                                   "X = Reset Selection | Y = Reset Page", "Hold Z = Scroll Faster")),
        "frame_advance_hints": count(("Start = Toggle Frame Advance",
                                      "Z = Frame Advance | Hold Z = Slow Motion")),
        "result_and_replay_controls": count(("Autoskip Results Screen", "Autosave Replays",
                                             "Save Previous Replay")),
        "debug_controls": count(("Debug Mode", "Hitbox Display", "Collision Display",
                                 "Ledgegrab Display", "Camera Lock", "Draw DI", "FPS Display")),
        "player_pages": count(f"Player {p} Codes >" for p in range(1, 5)),
        "player_character_selectors": count(f"P{p} Character Select" for p in range(1, 5)),
        "shield_controls": tokens.count("Infinite Shield"),
        "percent_controls": tokens.count("Select Percent"),
        "dpad_percent_controls": tokens.count("Press DPad to select percent"),
        "dpad_disable_controls": tokens.count("Disable DPad"),
        "tag_hex_controls": tokens.count("Tag Hex"),
    }


def _headings(codes, credits):
    # Only compare headings. Counts record documentary evidence, not execution.
    lines = {line.removeprefix("[Legacy TE] ").split(" [")[0].strip()
             for line in codes.decode("cp1252", errors="replace").splitlines()
             if line.startswith("[Legacy TE] ") or " [" in line}
    groups = {
        "code_menu": ("Code Menu V3.96",),
        "css_input": ("Customize Controls on CSS V9.1",
                      "CSS Tags with Rumble are teal, X To toggle V1.2",
                      "Holding L when new name at CSS goes to custom controls & back to CSS v1.21",
                      "Faster Name Scrolling with Shoulder Buttons v1.1"),
        "costume_input": ("Tag-based costumes V4.1", "Hold Z for AltZ Characters, R for AltR Characters V2",
                          "Hold L/R to inc/dec 1/4 of a character's costume count on the CSS"),
        "team_color": ("Unbounded Team Color Engine", "Team Glow CSS Toggle", "Team Coloured Shields V2",
                       "Team Colour Shade Modifier", "Team Colour Shade Check Fix"),
        "stage_selection": ("Alternate Stage Loader Data", "Alternate Stage Rel Loader Data",
                            "L+R+A during Stage Select goes to CSS V2 (GC & CC)"),
    }
    counts = {key: sum(any(line == title or line.startswith(title + " (") for line in lines)
                       for title in titles) for key, titles in groups.items()}
    counts["code_menu_button_credit"] = sum(line.startswith(b"Code Menu button by ") for line in credits.splitlines())
    return counts


def inventory(archive):
    """Return only counts and fixed category keys for an open, read-only ZIP."""
    files = {}
    for member in archive.infolist():
        if member.is_dir():
            continue
        name = member.filename.casefold()
        if name in files or "\\" in name or any(part in ("", ".", "..") for part in name.split("/")):
            raise ValueError("ambiguous ZIP directory")
        files[name] = member
    if not METADATA.keys() <= files.keys():
        raise ValueError("missing metadata")
    menu = _menu(_read(archive, files["legacyte/cm.bin"]))
    codes = _read(archive, files["legacyte/rsbe01.txt"])
    credits = _read(archive, files["credits.txt"])
    guide = _read(archive, files[SLOTS + "ids and info.txt"])

    def number(pattern):
        return sum(bool(re.fullmatch(pattern, name)) for name in files)

    return {
        "archive_files": len(files),
        "license_named_files": number(r"(?:.*/)?(?:licen[cs]e|copying)(?:[.-].*)?"),
        "menu_labels": menu,
        "documented_headings": _headings(codes, credits),
        "stage_packages": _variants(files, re.compile(PF + r"stage/melee/(stg[^/]+)\.pac")),
        "stage_modules": _variants(files, re.compile(PF + r"module/(st_[^/]+)\.rel")),
        "costumes": _costumes(archive, files, guide),
        "filename_counts": {
            "portrait_files": number(PF + r"info/portrite/infface[0-9]+\.brres"),
            "select_face_files": number(PF + r"menu/(?:[^/]+/)*menselchrfaceb[0-9]+\.brres"),
            "alt_r_packages": number(PF + r"fighter/[^/]+/[^/]+altr\.pac"),
            "alt_z_packages": number(PF + r"fighter/[^/]+/[^/]+altz\.pac"),
        },
    }


def main(args):
    if len(args) != 1:
        print("Usage: python tools/legacy_te_inventory.py <archive.zip>", file=sys.stderr)
        return 2
    try:
        with zipfile.ZipFile(args[0], "r") as archive:
            report = inventory(archive)
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile, EOFError, zlib.error):
        print("Cannot read a supported Legacy TE 2.5 metadata set.", file=sys.stderr)
        return 1
    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
