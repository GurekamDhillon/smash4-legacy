"""Compile the production label for each target without starting a game or requiring an SDK."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]


class TraceTarget(unittest.TestCase):
    def test_native_and_cross_targets(self):
        clang = shutil.which("clang++")
        self.assertIsNotNone(clang, "clang++ required for target label regression")
        labels = {
            "arm64-apple-macos11": "macos arm64",
            "arm64-apple-ios15": "ios arm64",
            "arm64-apple-ios15-simulator": "ios simulator arm64",
            "arm64-apple-ios15-macabi": "ios catalyst arm64",
            "x86_64-apple-macos11": "unsupported target",
            "x86_64-pc-windows-msvc": "windows x86-64",
            "x86_64-linux-gnu": "linux x86-64",
            "aarch64-linux-gnu": "linux arm64",
        }
        for triple, name in labels.items():
            with self.subTest(triple=triple):
                src = ('#include "runtime/platform/trace_target.h"\n'
                       f'static_assert(__builtin_strcmp(platform_info::trace_target(),"{name}")==0);')
                flags = getattr(subprocess, "CREATE_NO_WINDOW", 0) | getattr(subprocess, "IDLE_PRIORITY_CLASS", 0)
                subprocess.run([clang, "-std=c++20", "-target", triple, "-fsyntax-only", "-x", "c++", "-"],
                               input=src, text=True, creationflags=flags, cwd=ROOT, check=True, timeout=60)


if __name__ == "__main__":
    unittest.main()
