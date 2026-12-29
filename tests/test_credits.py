"""Offline inventory of source credits. Distribution and artwork require review."""
# SPDX-License-Identifier: GPL-3.0-or-later
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import credit_inputs


class CreditInputs(unittest.TestCase):
    def test_versions_in_credits(self):
        credits = (ROOT / "CREDITS.md").read_text(encoding="utf8")
        vulkan = (ROOT / "third_party/vulkan/vulkan_core.h").read_text(encoding="utf8")
        self.assertIn("VK_MAKE_API_VERSION(0, 1, 3, VK_HEADER_VERSION)", vulkan)
        self.assertIn("1.3." + credit_inputs.version(vulkan, "VK_HEADER", "VERSION"), credits)
        zstd = (ROOT / "third_party/zstd/zstddeclib.c").read_text(encoding="utf8")
        self.assertIn(credit_inputs.version(zstd, "ZSTD_VERSION", "MAJOR MINOR RELEASE"), credits)
        tracker = json.loads((ROOT / "tracker/package.json").read_text(encoding="utf8"))
        self.assertIn("Three.js " + tracker["dependencies"]["three"], credits)
        with (ROOT / "tools/check_game/page/fzstd.js").open(encoding="utf8") as file:
            tag = file.readline().strip()
        self.assertRegex(tag, r"^/\* fzstd \d+\.\d+\.\d+$")
        self.assertIn(tag[3:], credits)

    def test_missing_or_ambiguous_header(self):
        header = "#define MY_MAJOR 2\n#define MY_MINOR 7\n"
        self.assertEqual(credit_inputs.version(header, "MY", "MAJOR MINOR"), "2.7")
        for bad in (header * 2, header.replace("7", "beta"), header.replace("MY_MINOR", "MY_PATCH")):
            with self.assertRaisesRegex(ValueError, "MY_"):
                credit_inputs.version(bad, "MY", "MAJOR MINOR")

    def test_unreviewed_external_source(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "enet/include/enet").mkdir(parents=True)
            (root / "enet/include/enet/enet.h").write_text(
                "#define ENET_VERSION_MAJOR 1\n#define ENET_VERSION_MINOR 3\n#define ENET_VERSION_PATCH 13\n")
            (root / "enet/LICENSE").write_text("Lee Salzman\nPermission is hereby granted")
            for unit in "callbacks compress host list packet peer protocol win32".split():
                (root / "enet" / (unit + ".c")).write_text("placeholder")
            (root / "monocypher").mkdir()
            (root / "monocypher/monocypher.c").write_text("// Monocypher version __git__")
            with self.assertRaisesRegex(ValueError, "Monocypher monocypher.c"):
                credit_inputs.windows(root)


class SourceCredits(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        index = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT)
        cls.files = set(index.decode().split("\0")) - {""}
        cls.credits = (ROOT / "CREDITS.md").read_text(encoding="utf8")

    def notice(self, path, *markers):
        self.assertIn(path, self.files)
        self.assertIn("(" + path + ")", self.credits)
        text = (ROOT / path).read_text(encoding="utf8")
        for marker in markers:
            self.assertIn(marker, text, path)

    def test_notices(self):
        self.notice("LICENSE", "GNU GENERAL PUBLIC LICENSE", "Version 3")
        self.notice("third_party/vulkan/LICENSE.txt", "Apache License", "Version 2.0")
        self.notice("third_party/zstd/LICENSE", "BSD License", "Meta Platforms")
        self.notice("tests/oracle/LICENSE-smash4pc.txt", "MIT License", "Petexy / Linexy")
        self.notice("tools/check_game/page/fzstd.js", "Arjun Barrett", "MIT License")
        self.notice("tracker/public/three-license.txt", "MIT License", "three.js authors")
        self.notice("tracker/public/lucide-license.txt", "Lucide", "Feather", "ISC License", "MIT License")

    def test_fonts(self):
        menu, web = "mod/menus/fonts/", "tracker/public/fonts/"
        families = {
            menu + "LICENSE-anton.txt": ["anton-latin-400-normal"],
            menu + "LICENSE-russo-one.txt": ["russo-one-latin-400-normal"],
            menu + "LICENSE-barlow-condensed.txt": ["barlow-condensed-latin-700-normal",
                                                   "barlow-condensed-latin-800-italic"],
            **{web + family + "-license.txt": [family]
               for family in ("ibm-plex-mono", "manrope", "oxanium")},
        }
        expected = set()
        for path, names in families.items():
            self.notice(path, "Copyright", "SIL Open Font License, Version 1.1")
            for name in names:
                font = path.rsplit("/", 1)[0] + "/" + name + ".woff2"
                expected.add(font)
                with (ROOT / font).open("rb") as stream:
                    self.assertEqual(stream.read(4), b"wOF2", font)
        self.assertEqual(expected, {f for f in self.files if f.lower().endswith(
            (".ttf", ".otf", ".woff", ".woff2", ".ttc", ".eot"))})

    def test_menu_layers(self):
        base = "mod/menus/"
        groups = json.loads((ROOT / base / "layers/layout.json").read_text(encoding="utf8"))["assets"]
        expected = {base + row["file"] for group in groups.values()
                    for row in group.values() if row.get("in_repo", True)}
        self.assertEqual(expected, {p for p in self.files if p.startswith(base) and p.endswith(".png")})

    def test_vendor_scope(self):
        self.assertEqual({p for p in self.files if p.startswith("third_party/")}, {
            "third_party/vulkan/LICENSE.txt", "third_party/vulkan/vulkan_core.h",
            "third_party/vulkan/vk_platform.h", "third_party/zstd/LICENSE",
            "third_party/zstd/zstddeclib.c",
        })
        for name in ("ENet", "Monocypher", "libusb", "Emscripten", "4XM", "Legacy TE", "Project M"):
            self.assertIn(name, self.credits)
        # A named package needs investigation. This cannot detect renamed assets.
        self.assertFalse([p for p in self.files if re.search(r"4[-_ ]?x[-_ ]?m", p, re.I)])


if __name__ == "__main__":
    unittest.main()
