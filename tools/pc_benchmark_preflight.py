"""Inventory local US title folders and optional PC comparison packages.

Pass the individual extracted title folders containing code/app.xml. Nothing
is launched, downloaded or unpacked. Exit 0 means the layout looks complete
and any supplied pinned files match. It says nothing about boot or speed.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys

if __name__ == "__main__":
    sys.dont_write_bytecode = True
if __package__:
    from . import base_readiness as layout
else:
    import base_readiness as layout


# Point-in-time file identities. New upstream releases need a separate review.
SMASH4PC = "a648dc89873b77d4e2b1ef3fdad2d9569566c3e43c5fa1eb43188969c9b58eb3"
FOURGLORY = "4c0ac5ebc5fd9fab4b5d1063f75460fab11fecd9b8e018fbde57d2d3c7450963"


def local(path):
    """Do not follow symlinks, junctions or explicit network paths."""
    if path is None or str(path).startswith(("//", "\\\\")) or ".." in path.parts:
        return False
    return all(layout._plain(parent, True) for parent in reversed(path.absolute().parents))


def title(root, kind):
    expected = layout.TITLE_IDS[kind]
    identity, version = (layout._title(root) if local(root) else None) or (None, None)
    match = identity == expected
    # The recorded US dump is v16. The extracted-layout tests also cover v0.
    versions = [304] if kind == "update" else [0, 16]
    valid = match and version in versions
    missing = [name for name in layout.EXPECTED[kind] if not match or not layout._has(root, name)]
    if not match:
        missing.insert(0, "code/app.xml")
    result = {"required_id": expected, "id_matches": match, "allowed_versions": versions,
              "version": version if match else None, "missing_or_invalid": missing}
    if kind == "update":
        rpx = "code/cross_f.rpx"
        result["rpx_matches_target"] = valid and rpx not in missing and layout._matching_update(root / rpx)
        valid = result["rpx_matches_target"]
    return result, valid and not missing


def package(path, pin=None):
    if path is None:
        return {"status": "not_supplied"}
    if not local(path) or not layout._plain(path, False):
        return {"status": "unreadable"}
    digest = hashlib.sha256()
    try:
        with path.open("rb") as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(block)
    except OSError:
        return {"status": "unreadable"}
    if pin is None:
        return {"status": "unverified_file", "sha256": digest.hexdigest()}
    return {"status": "matches_pin" if digest.hexdigest() == pin else "different_file"}


def inspect(base=None, update=None, smash4pc_zip=None, cemu=None, fourglory_installer=None):
    original, base_ok = title(base, "base")
    patch, update_ok = title(update, "update")
    missing = [name for name in layout.STARTUP_MEDIA if not (
        (patch["id_matches"] and layout._has(update, name)) or
        (original["id_matches"] and layout._has(base, name)))]
    packages = {"smash4pc_v0.1.2_zip": package(smash4pc_zip, SMASH4PC),
                "cemu": package(cemu),
                "fourglory_0.3.17_installer": package(fourglory_installer, FOURGLORY)}
    return {"layout": "candidate" if base_ok and update_ok and not missing else "incomplete",
            "base": original, "update": patch, "missing_startup_media": missing,
            "packages": packages, "content_integrity_verified": False,
            "benchmark": "not_run", "release_approved": False,
            "scope": "Shallow title layout and file identities only. A matching archive or installer "
                     "does not establish a working runtime. Cemu fingerprints are unverified."}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    for name in ("base", "update", "smash4pc-zip", "cemu", "fourglory-installer"):
        parser.add_argument("--" + name, type=Path)
    report = inspect(**vars(parser.parse_args(argv)))
    print(json.dumps(report, indent=2))
    bad = any(p["status"] in ("different_file", "unreadable") for p in report["packages"].values())
    return int(bad or report["layout"] != "candidate")


if __name__ == "__main__":
    sys.exit(main())
