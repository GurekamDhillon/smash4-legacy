"""Report aggregate import coverage, including the runtime's data exceptions.

The update is local. Never save its names, addresses or data. A registered
entry may be a partial implementation or a stub. This is not a boot test.
SPDX-License-Identifier: GPL-3.0-or-later
"""
from collections import Counter
from pathlib import Path
import argparse
import json
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "recomp"))
from rpx import Rpx


def coverage(update):
    imports = Rpx(update.read_bytes()).imports
    code = (ROOT / "runtime/os/os.cpp").read_text(encoding="utf-8")
    data = code.split("static bool ours(", 1)[1].split("return false;", 1)[0]
    owned = set(re.findall(r'"([^"]+)"', data))
    if not imports or not owned:
        raise ValueError("empty import or data list")
    program = ROOT / "build/driver-fixture/out" / ("import_coverage.exe" if sys.platform == "win32" else "import_coverage")
    query = "".join(f"{i.module}\n{i.name}\n" for i in imports)
    flags = subprocess.check_output([program], input=query, text=True, timeout=60).splitlines()
    if len(flags) != len(imports) or set(flags) - {"0", "1"}:
        raise ValueError("incomplete service-table scan")
    missing = Counter()
    builtin = 0
    for present, i in zip(flags, imports):
        if present == "1":
            continue
        if i.is_data and i.name in owned:
            builtin += 1
        else:
            missing[i.module] += 1
    return {"requested": len(imports), "registered": flags.count("1"), "data_exceptions": builtin,
            "resolved": len(imports) - missing.total(), "missing": missing.total(),
            "missing_by_module": dict(sorted(missing.items()))}


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("update", type=Path)
    result = coverage(ap.parse_args().update)
    print(json.dumps(result, indent=2))
    sys.exit(1 if result["missing"] else 0)
