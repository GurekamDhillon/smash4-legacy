"""Offline stock-file checks based on https://4glory.gg/setup/."""
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import os
from pathlib import Path
import zlib

from tools import base_readiness as layout

UPDATE_CRC32 = 0x63FAA900


def _local(root):
    # Avoid traversing redirected ancestors and Windows network shares.
    if str(root).startswith(("//", "\\\\")) or ".." in root.parts:
        return False
    root = root.absolute()
    if os.name == "nt":
        import ctypes
        if ctypes.windll.kernel32.GetDriveTypeW(root.anchor) not in (2, 3, 5, 6):
            return False
    return all(layout._plain(p, True) for p in (*reversed(root.parents), root))


def _update(path):
    crc, sha = 0, hashlib.sha1()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            crc = zlib.crc32(block, crc)
            sha.update(block)
    return crc == UPDATE_CRC32, sha.hexdigest() == layout.check_smash4_dump.KNOWN


def inspect(parent):
    """Only fixed labels leave this check. No credentials, stored reports or launch."""
    issues = []
    report = {"profile": "vanilla", "file_check_passed": False, "crossplay_verified": False,
              "titles": {}, "issues": issues, "update_crc32_matches": None,
              "legacy_update_matches": None}
    root = Path(parent)
    found = {key: [] for key in layout.TITLE_IDS}
    try:
        if not _local(root):
            issues.append("Select a regular local parent directory of extracted titles.")
            return report
        for path in root.iterdir():
            if not layout._plain(path, True):
                continue
            metadata = layout._title(path)
            if not metadata:
                if layout._has(path, "code/"):
                    issues.append("A title has missing or invalid code/app.xml.")
                continue
            identity, version = metadata
            for key, target in layout.TITLE_IDS.items():
                if identity[:8] == target[:8]:
                    found[key].append((path, identity, version))
    except (OSError, ValueError):
        issues.append("Cannot read the extracted title directory.")
        return report

    for key, target in layout.TITLE_IDS.items():
        records = found[key]
        if not records:
            if key == "dlc":
                report["titles"][key] = "absent (optional)"
            else:
                report["titles"][key] = "missing"
                issues.append(f"Missing USA {key} title {target}.")
            continue
        if len(records) != 1:
            report["titles"][key] = "ambiguous"
            issues.append(f"Multiple {key} titles. Select a parent with one USA title per type.")
            continue
        path, identity, version = records[0]
        if identity != target:
            report["titles"][key] = "wrong title"
            issues.append(f"Expected USA {key} title {target}.")
            continue
        report["titles"][key] = "USA identity matched"
        missing = layout.missing_entries(path, key)
        if not layout._has(path, "meta/"):
            missing.append("meta/")
        if missing:
            issues.append(f"{key} missing or invalid entries: " + ", ".join(missing))
        if key == "update":
            if version != 304:
                issues.append("Expected USA update v304 in code/app.xml.")
            if "code/cross_f.rpx" not in missing:
                try:
                    crc, legacy = _update(path / "code/cross_f.rpx")
                except OSError:
                    issues.append("Cannot read the update executable.")
                else:
                    report.update(update_crc32_matches=crc, legacy_update_matches=legacy)
                    if not crc:
                        issues.append("Whole update code/cross_f.rpx CRC32 differs from 4Glory's published 0x63FAA900.")
    report["file_check_passed"] = not issues
    return report
