"""Read-only preflight for the extracted USA title layout, using Python 3.9+.

    python tools/base_readiness.py --game "<title parent>" --probe-base-files "<loose archives>"

Exit 0 means the expected paths and target update RPX are present. Exit 1
means the ordinary route needs attention, even if a partial probe is possible.
This is a shallow check. It does not verify base payloads, mount a title, or
establish a working game. For a .wua use tools/build_game.py --game directly.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

if __package__:
    from . import check_smash4_dump
else:
    import check_smash4_dump


TITLE_IDS = {"base": "0005000010144F00", "update": "0005000E10144F00",
             "dlc": "0005000C10144F00"}
ARCHIVES = ("dt00", "dt01", "ls", "resource")
# File opens observed on the US startup path. These are examples, not a
# manifest. Other languages and optional fallbacks need independent checks.
STARTUP_MEDIA = (
    "content/movie/crs-f_mov_01_OP_EN.mp4",
    "content/sound/bgm/snd_bgm_CRS01_Menu.nus3bank",
    "content/sound/bgm/snd_bgm_Z57_J_Youso01.nus3bank",
)
EXPECTED = {
    "base": ("code/cross_f.rpx", "content/", *("content/" + s for s in ARCHIVES),
             "content/movie/", "content/sound/"),
    "update": ("code/cross_f.rpx", "content/", "content/patch/",
               "content/patch/patchlist", "content/patch/resource", "content/patch/data/"),
    "dlc": ("content/",),
}


def _entry(path, directory):
    """Distinguish missing entries from invalid ones for layer precedence."""
    try:
        info = path.lstat()
    except FileNotFoundError:
        return None
    except OSError:
        return False
    if getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        return False
    if directory:
        return stat.S_ISDIR(info.st_mode)
    return stat.S_ISREG(info.st_mode) and 0 < info.st_size <= 0xffffffff


def _plain(path, directory):
    return _entry(path, directory) is True


def _layer_entry(root, relative):
    """None allows a lower layer. False means an invalid entry hides it."""
    if root is None:
        return None
    if not _plain(root, True):
        return False
    parts = relative.rstrip("/").split("/")
    for i, part in enumerate(parts):
        root = root / part
        # extracted.h merges directories, but an existing file or a
        # wrong-kind ancestor in the update takes precedence over the base.
        state = _entry(root, i < len(parts)-1 or relative.endswith("/"))
        if state is not True:
            return state
    return True


def _has(root, relative):
    return _layer_entry(root, relative) is True


def _embedded_resource(base):
    """Mirror content_inventory.cpp for an extracted title, without reading all of dt00/dt01."""
    if not _has(base, "content/ls"):
        return False
    try:
        with (base / "content/ls").open("rb") as stream:
            index = stream.read((1 << 20) + 1)
        if len(index) > 1 << 20 or len(index) < 8 or index[:4] != b"of\x02\x00":
            return False
        if len(index) != 8 + 16 * struct.unpack_from("<I", index, 4)[0]:
            return False
        wanted = zlib.crc32(b"resource", 0xffffffff)
        rows = [(offset, size, part) for key, offset, size, part in
                struct.iter_unpack("<IIIHxx", index[8:]) if key == wanted]
        if len(rows) != 1:
            return False
        offset, size, part = rows[0]
        if part not in (0, 1) or size <= 0x80 or not _has(base, f"content/dt0{part}"):
            return False
        with (base / f"content/dt0{part}").open("rb") as stream:
            if offset + size > os.fstat(stream.fileno()).st_size:
                return False
            stream.seek(offset)
            return stream.read(2) == b"RF"
    except OSError:
        return False


def missing_entries(root, kind):
    missing = [p for p in EXPECTED[kind] if not _has(root, p)]
    # A malformed loose entry masks a lower source. The embedded table only
    # applies to a real base directory, never to the four-file probe.
    if (kind == "base" and "content/resource" in missing
            and _layer_entry(root, "content/resource") is None and _embedded_resource(root)):
        missing.remove("content/resource")
    return missing


def _title(root):
    if not _has(root, "code/app.xml"):
        return None
    try:
        with (root / "code/app.xml").open("rb") as stream:
            xml = stream.read(65537)
        # Match runtime/files/extracted.h's single unpadded title ID. Reject
        # directives before parsing and never infer identity from folder names.
        if (len(xml) > 65536 or b"<!" in xml or b"\x00" in xml or
                xml.count(b"<title_id") != 1):
            return None
        app = ET.fromstring(xml)
        identity = app.findtext("title_id", "")
        if not re.fullmatch("[0-9a-fA-F]{16}", identity):
            return None
        if (b">" + identity.encode() + b"</title_id>") not in xml:
            return None
        versions = app.findall("title_version")
        version = versions[0].text if len(versions) == 1 else None
        version = int(version, 16) if version and re.fullmatch("[0-9a-fA-F]{1,8}", version) else None
        return identity.upper(), version
    except (OSError, ET.ParseError, LookupError, ValueError):
        return None


def _matching_update(path):
    # Same target as check_smash4_dump.py. Read only the update executable,
    # never the multi-gigabyte archives or the media inside the content tree.
    digest = hashlib.sha1()
    try:
        with path.open("rb") as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(block)
    except OSError:
        return False
    return digest.hexdigest() == check_smash4_dump.KNOWN


def inspect(game, archives=None):
    """Return fixed path labels and counts only. No host paths or file names from disk."""
    root = Path(game)
    issues = []
    titles = {key: [] for key in TITLE_IDS}
    if not _plain(root, True):
        issues.append("Expected a regular extracted game directory")
    else:
        direct = _title(root)
        try:
            if direct:
                found = [(root, direct)]
            else:
                found = []
                # The loader looks one directory down, never across the drive.
                with os.scandir(root) as children:
                    for entry in children:
                        if entry.is_dir(follow_symlinks=False):
                            path = Path(entry.path)
                            if _plain(path, True) and (metadata := _title(path)):
                                found.append((path, metadata))
            for path, (identity, version) in found:
                for key, target in TITLE_IDS.items():
                    if identity[:8] == target[:8]:
                        titles[key].append((path, identity, version))
        except OSError:
            issues.append("Cannot enumerate extracted game directory")

    report = {}
    selected = {}
    for key, target in TITLE_IDS.items():
        records = titles[key]
        matches = [entry for entry in records if entry[1] == target]
        path, _, version = matches[0] if len(matches) == 1 else (None, None, None)
        selected[key] = path
        if key != "dlc":
            if len(records) > 1:
                issues.append("Multiple " + key + " titles in the same directory")
            if not matches:
                issues.append("No matching USA " + key + " title in code/app.xml")
        missing = missing_entries(path, key)
        if path is None:
            missing.insert(0, "code/app.xml")
        report[key] = {"required_id": target, "matching_titles": len(matches),
                       "version": version, "missing_or_invalid": missing}

    update = report["update"]
    update["rpx_matches_target"] = ("code/cross_f.rpx" not in update["missing_or_invalid"] and
                                     _matching_update(selected["update"] / "code/cross_f.rpx"))
    if selected["update"] is not None:
        if update["version"] != 304:
            issues.append("Expected USA update version 304")
        if not update["rpx_matches_target"]:
            issues.append("Update RPX missing or different from the known build")

    loose = Path(archives) if archives is not None else None
    gaps = [name for name in ARCHIVES if not _has(loose, name)]
    shadowed = ["content/" + name for name in ARCHIVES
                if _layer_entry(selected["update"], "content/" + name) is False]
    # Missing localized media may fall through to the base. A malformed
    # update entry or ancestor wins the mount instead and hides that fallback.
    upper_media = {path: _layer_entry(selected["update"], path) for path in STARTUP_MEDIA}
    shadowed.extend(path for path, state in upper_media.items() if state is False)
    for path in shadowed:
        issues.append("Invalid update entry masks " + path)
    # A probe mounts the update directory alone. The four loose files may
    # satisfy that special route, never the base title's own directory checks.
    partial = (not titles["base"] and len(titles["update"]) == 1 and
               update["version"] == 304 and update["rpx_matches_target"] and
               not update["missing_or_invalid"] and not gaps and not shadowed)
    candidate = not issues and all(not report[k]["missing_or_invalid"] for k in ("base", "update"))
    base = selected["base"]
    missing_base = report["base"]["missing_or_invalid"]
    # Separate the original title layout from the subset that a local
    # diagnostic can use. A loose file never supplies title metadata, and
    # checking a directory alone says nothing about the media it contains.
    available = ["content/" + name for name in ARCHIVES
                 if name not in gaps and "content/" + name in missing_base]
    unchecked = [p for p in missing_base if p != "content/" and p not in available]
    media = {}
    for path, upper in upper_media.items():
        media[path] = "update" if upper else "missing"
        if upper is None and _has(base, path):
            media[path] = "base"
    return {
        "route": "layout_candidate" if candidate else "partial_probe_only" if partial else "blocked",
        "titles": report,
        "issues": issues,
        "loose_archives": {"supplied": loose is not None, "present": len(ARCHIVES)-len(gaps),
                           "missing_or_invalid": gaps},
        "base_recovery": {
            "loose_copies_available": available,
            "still_missing_from_base_inputs": unchecked,
            "recognized_base": base is not None,
            "update_supplies_executable": update["rpx_matches_target"],
            "observed_media_paths": media,
        },
        "complete_content_verified": False,
        "scope": "Paths and update RPX only. DLC is reported separately. No base payload or boot verification.",
    }


def guidance(report):
    """Describe the selected folder without exposing any local paths."""
    titles = report.get("titles")
    if not titles:
        return "Select the parent folder containing the extracted US base and update."
    if report["route"] == "layout_candidate":
        return "US base layout and update v304 found. Content and gameplay still need verification."
    lines = []
    if any(issue.startswith("Invalid update entry masks ") for issue in report["issues"]):
        lines.append("Repair the US v304 update in its own folder. Leave the original game unchanged.")
    for key in ("base", "update", "dlc"):
        row = titles[key]
        if row["matching_titles"] == 1:
            version = row["version"]
            lines.append("Found " + ("DLC" if key == "dlc" else key) +
                         (f" v{version}" if version is not None else "") + ".")
        elif key != "dlc" and not row["matching_titles"]:
            lines.append(f"No US {key} ({TITLE_IDS[key]}) recognized in code/app.xml.")
    for issue in report["issues"]:
        if not issue.startswith("No matching USA "):
            lines.append(issue + ".")
    for key in ("base", "update"):
        row = titles[key]
        if row["matching_titles"] == 1 and row["missing_or_invalid"]:
            lines.append(f"Missing or invalid in {key} folder: " + ", ".join(row["missing_or_invalid"]) + ".")
    if not titles["base"]["matching_titles"]:
        if report["loose_archives"]["present"] == len(ARCHIVES):
            lines.append("All four loose archives are present. They support a diagnostic only.")
        lines.append("Restore the complete original US game folder alongside the update, including "
                     "code/app.xml, code/cross_f.rpx, content/dt00, content/dt01, content/ls, "
                     "content/movie/ and content/sound/. The resource table can be inside dt00 or dt01.")
    lines.append("Select their common parent. Keep the base and update in separate folders.")
    return "\n".join(lines)


def main(args=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, help="extracted title or parent directory")
    parser.add_argument("--probe-base-files", help="optional loose archive directory")
    parser.add_argument("--explain", action="store_true", help="show setup guidance instead of JSON")
    options = parser.parse_args(args)
    report = inspect(options.game, options.probe_base_files)
    print(guidance(report) if options.explain else json.dumps(report, indent=2))
    return 0 if report["route"] == "layout_candidate" else 1


if __name__ == "__main__":
    sys.exit(main())
