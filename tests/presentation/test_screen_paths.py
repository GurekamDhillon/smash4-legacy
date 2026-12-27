"""Synthetic preview path checks. Neither compile a preview nor read a player profile."""
# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import redirect_stderr
from io import StringIO
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/presentation"))
import screen


class PreviewPaths(unittest.TestCase):
    def test_private_destinations(self):
        cases = [("tracked-canary", "private/p.png", "--profile"),
                 ("private/../tracked-canary", "private/p.png", "--profile"),
                 (".", "private/p.png", "--profile"),
                 ("private/profile", "out.png", "--out"),
                 ("private/profile", "private/p.png", ""),
                 ("private", "private/p.png", "")]
        for profile, output, rejected in cases:
            with self.subTest(profile=profile, output=output), patch.object(Path, "cwd", return_value=ROOT), \
                    patch.object(screen, "draw") as draw, redirect_stderr(StringIO()) as errors:
                status = screen.main(["--profile", profile, "--out", output, "--outfits", "synthetic"])
                if rejected:
                    self.assertEqual(status, 2)
                    self.assertIn(rejected, errors.getvalue())
                    draw.assert_not_called()
                else:
                    self.assertEqual(status, 0)
                    draw.assert_called_once()


if __name__ == "__main__":
    unittest.main()
