"""Headless host and in-memory peer contracts. No title, devices, sockets or generated game code.

python tests/host/run.py --dependencies <same local directory as S4_DEPENDENCIES>
Requires clang and clang++ on PATH. All outputs go to build/host-menu.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import os
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build/host-menu"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dependencies", type=Path, default=os.environ.get("S4_DEPENDENCIES"))
    args = parser.parse_args()
    if not args.dependencies:
        parser.error("set S4_DEPENDENCIES or supply --dependencies")
    mono = args.dependencies.resolve() / "monocypher"
    if not all((mono / name).is_file() for name in ("monocypher.c", "monocypher.h")):
        parser.error("expected monocypher/monocypher.c and monocypher/monocypher.h")
    OUT.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, TEMP=str(OUT), TMP=str(OUT), TMPDIR=str(OUT))
    obj = OUT / ("mono.obj" if os.name == "nt" else "mono.o")
    exe = OUT / ("menu_bridge.exe" if os.name == "nt" else "menu_bridge")
    subprocess.run(["clang", "-c", mono / "monocypher.c", "-o", obj], cwd=OUT, env=env, check=True)
    subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                    "-I", ROOT / "runtime/ppc", "-I", mono, ROOT / "tests/host/menu_bridge.cpp",
                    ROOT / "net/session_types.cpp", obj, "-o", exe], cwd=OUT, env=env, check=True)
    subprocess.run([exe], cwd=OUT, env=env, check=True, timeout=30)
    for test in ("play_controls", "peer_controls", "impact_rewind", "support_rewind", "ledge_rewind", "dash_rewind",
                 "ledgedash_timing", "fighter_motion"):
        peer = OUT / (test + ".exe" if os.name == "nt" else test)
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-ffp-contract=off",
                        "-I", ROOT / "runtime/ppc", ROOT / f"tests/host/{test}.cpp",
                        ROOT / "net/input_transport.cpp", "-o", peer], cwd=OUT, env=env, check=True)
        subprocess.run([peer], cwd=OUT, env=env, check=True, timeout=30)
    usb = args.dependencies.resolve() / "libusb" / "libusb"
    if (usb / "libusb.h").is_file():
        reconnect = OUT / ("gc_reconnect.exe" if os.name == "nt" else "gc_reconnect")
        subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                        "-I", ROOT / "runtime/ppc", "-I", usb, ROOT / "tests/host/gc_reconnect.cpp",
                        "-o", reconnect], cwd=OUT, env=env, check=True)
        subprocess.run([reconnect], cwd=OUT, env=env, check=True, timeout=30)
    else:
        print("SKIP GameCube reconnect (libusb/libusb/libusb.h unavailable)")
    if os.name == "nt":
        for test in ("xinput_provider", "audio_output"):
            native = OUT / f"{test}.exe"
            subprocess.run(["clang++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "runtime/ppc", ROOT / f"tests/host/{test}.cpp",
                            "-o", native], cwd=OUT, env=env, check=True)
            subprocess.run([native], cwd=OUT, env=env, check=True, timeout=30)


if __name__ == "__main__":
    main()
