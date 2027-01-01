"""Run with the path to content_inventory. Synthetic WUAs only."""
# SPDX-License-Identifier: GPL-3.0-or-later
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def main(exe):
    with TemporaryDirectory() as folder:
        root = Path(folder) / "titles"
        archive = Path(folder) / "sample.wua"

        def check(expected):
            subprocess.run([sys.executable, "-B", Path(__file__).with_name("make_wua.py"),
                            root, archive], check=True)
            result = subprocess.run([exe, "--check-addons", archive], capture_output=True)
            if expected is None:
                if result.returncode != 1 or result.stdout:
                    raise AssertionError("invalid marker tree accepted")
            else:
                result.check_returncode()
                if json.loads(result.stdout) != dict(addon_present=bool(expected),
                                                      readable_markers=expected, runtime_verified=False):
                    raise AssertionError("incorrect inventory")

        for title in ("0005000010144f00_v16", "0005000e10144f00_v304"):
            content = root / title / "content"
            content.mkdir(parents=True)
            (content / "sample").write_bytes(b"synthetic")
        check(0)
        addon = root / "0005000c10144f00_v96" / "content"
        for name in ("0001", "000A"):
            (addon / name).mkdir(parents=True)
            (addon / name / "dummy_content.txt").write_bytes(b"x")
        check(2)
        marker = addon / "0001" / "dummy_content.txt"
        marker.write_bytes(b"")
        check(None)
        marker.write_bytes(b"x" * 4097)
        check(None)
        marker.write_bytes(b"x")
        wrong = root / "0005000c10144f00_v95"
        addon.parent.rename(wrong)
        check(None)
        wrong.rename(addon.parent)
        (marker.parent / "extra").write_bytes(b"x")
        check(None)
    print("PASS archive add-on presence, absence and malformed trees")


if __name__ == "__main__":
    main(sys.argv[1])
