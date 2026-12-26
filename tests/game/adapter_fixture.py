"""Link the adapter against the existing local synthetic Windows session build."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import os
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / "build/driver-fixture"
SESSION = ROOT / "build/session"
DRIVER = SESSION / "driver"


def main():
    if os.name != "nt":
        raise SystemExit("This optional linked check uses the Windows session object layout")
    cache = (SESSION / "CMakeCache.txt").read_text()
    generated = re.search(r"^S4_GENERATED:PATH=(.+)$", cache, re.M)
    if not generated or Path(generated[1]).resolve() != (FIXTURE / "gen").resolve():
        raise SystemExit("Expected the local synthetic driver fixture in build/session")
    if "S4_CHECK_RETURNS:BOOL=ON" not in cache:
        raise SystemExit("Rebuild the session fixture with S4_CHECK_RETURNS=ON")
    # The fixture's link script places its two participants together in BSS.
    # Never infer this address from a register value or search a game image.
    symbols = subprocess.check_output(["llvm-nm", "-S", FIXTURE / "guest.elf"], text=True)
    names = re.findall(r"^([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]+)\s+b\s+who$", symbols, re.M)
    if len(names) != 1 or int(names[0][1], 16) != 24:
        raise SystemExit("Expected exactly two fixture participants")
    scratch = re.findall(r"^([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]+)\s+b\s+work$", symbols, re.M)
    if len(scratch) != 1 or int(scratch[0][1], 16) != 4096:
        raise SystemExit("Missing the synthetic guest's work buffer")
    objects = []
    for group in ("engine", "game_code"):
        parts = sorted((DRIVER / "CMakeFiles" / (group + ".dir")).rglob("*.cpp.obj"))
        if not parts:
            raise SystemExit("Build session_trial and headless first")
        objects.extend(parts)
    out = ROOT / "build/adapter-check"
    out.mkdir(parents=True, exist_ok=True)
    exe = out / "runtime_adapter.exe"
    env = dict(os.environ, TEMP=str(out), TMP=str(out))
    subprocess.run(["clang++", "-std=c++20", "-O2", "-ffp-contract=off", "-fno-strict-aliasing",
                    "-DS4_CHECK_RETURNS", f"-DS4_TEST_WHO=0x{names[0][0]}u",
                    f"-DS4_TEST_SCANBUF=0x{scratch[0][0]}u",
                    "-Wall", "-Wextra", "-Werror", "-D_DLL", "-D_MT", "-Xclang",
                    "--dependent-lib=msvcrt", "-fuse-ld=lld-link", "-I", ROOT / "runtime/ppc",
                    ROOT / "tests/game/runtime_adapter.cpp", DRIVER / "fiber_switch.obj", *objects,
                    DRIVER / "content.lib", DRIVER / "zstd_reader.lib", "-lshell32", "-o", exe],
                   cwd=out, check=True, env=env)
    subprocess.run([exe, FIXTURE / "gen/image.bin"], cwd=out, check=True, timeout=90, env=env)


if __name__ == "__main__":
    main()
