"""Synthetic marker trees and table rows. No game installation needed."""
# SPDX-License-Identifier: GPL-3.0-or-later
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import dlc_inventory as inv


def field(kind, value):
    return (0, kind, value)


def ui(count, width, flag, enabled):
    fields = [field("group", count)]
    for i in range(count):
        row = [field(">b", 0)] * width
        row[0] = field(">I", i)
        row[flag] = field(">b", int(i in enabled))
        fields.extend(row)
    return fields


class Catalog(unittest.TestCase):
    def setUp(self):
        self.found = set(range(16, 139))
        fighters = [i for i, name in enumerate(inv.roster.css.FIGHTERS, 1) if name in inv.roster.DLC]
        stages = list(range(8))
        self.shop = []
        for index, keys in enumerate([fighters, stages, range(43), range(81), range(54), range(18), range(27)]):
            self.shop.append(field("group", len(keys)))
            kind = ">b" if index < 2 else ">i" if index == 4 else ">h"
            for j, key in enumerate(keys):
                self.shop.extend([field(kind, key), field(">h", 16 + j + 4 * index)])
        self.fighters = ui(82, 53, 10, fighters)
        self.stages = ui(78, 25, 3, stages)

    def inspect(self):
        with patch.object(inv.roster.css, "values", side_effect=lambda data, name: data):
            return inv.reconcile(self.found, self.shop, self.fighters, self.stages)

    def test_shared_packs_are_not_double_counted(self):
        result = self.inspect()
        self.assertEqual((result["fighter_rows"], result["stage_rows"]), (7, 8))
        self.assertEqual(result["shared_fighter_stage_markers"], 3)
        self.assertEqual(result["distinct_fighter_stage_markers"], 12)
        available = result["available_by_shop_row"]
        self.assertEqual(len(available), 12)
        self.assertEqual(available[4], {"fighter_row": 5, "stage_row": 1})
        for field, total in (("fighter_row", 7), ("stage_row", 8)):
            self.assertEqual(sorted(p[field] for p in available if p[field]), list(range(1, total + 1)))

    def test_missing_referenced_and_unreferenced_markers(self):
        for slot in (16, 138):
            self.found.remove(slot)
            with self.assertRaises(inv.Invalid):
                self.inspect()
            self.found.add(slot)

    def test_truncated_shop(self):
        self.shop.pop()
        with self.assertRaises(inv.Invalid):
            self.inspect()

    def test_duplicate_pack(self):
        self.shop[4] = self.shop[2]
        with self.assertRaises(inv.Invalid):
            self.inspect()

    def test_wrong_fighter_flag(self):
        self.fighters[11] = field(">b", 1)
        with self.assertRaises(inv.Invalid):
            self.inspect()

    def test_wrong_stage_flag(self):
        self.stages[4] = field(">b", 0)
        with self.assertRaises(inv.Invalid):
            self.inspect()

    def test_repeated_ui_id(self):
        self.stages[26] = self.stages[1]
        with self.assertRaises(inv.Invalid):
            self.inspect()


class LocalTitles(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.parent = Path(folder.name)
        self.title = self.parent / "arbitrary"
        self.meta = self.title / "meta/meta.xml"
        self.meta.parent.mkdir(parents=True)
        self.app = self.title / "code/app.xml"
        self.app.parent.mkdir()
        identity = inv.base.TITLE_IDS["dlc"]
        self.app.write_text(f"<app><title_id>{identity}</title_id><title_version>0060</title_version></app>")
        self.xml = (f"<menu><title_id>{identity}</title_id><region>00000002</region>"
                    "<title_version>96</title_version></menu>")
        self.meta.write_text(self.xml)

    def test_region_version_and_ambiguity(self):
        self.assertEqual(inv.title(self.parent, "dlc", 96), self.title)
        for bad in (self.xml.replace("00000002", "00000001"), self.xml.replace("96", "95"),
                    self.xml.replace("</menu>", "<region>00000002</region></menu>")):
            self.meta.write_text(bad)
            with self.assertRaises(inv.Invalid):
                inv.title(self.parent, "dlc", 96)
        self.meta.write_text(self.xml)
        other = self.parent / "duplicate/code/app.xml"
        other.parent.mkdir(parents=True)
        other.write_text(self.app.read_text())
        with self.assertRaises(inv.Invalid):
            inv.title(self.parent, "dlc", 96)

    def test_empty_or_ambiguous_marker(self):
        marker = self.title / "content/0010/dummy_content.txt"
        marker.parent.mkdir(parents=True)
        marker.touch()
        with self.assertRaises(inv.Invalid):
            inv.markers(self.title)
        marker.write_text("synthetic")
        self.assertEqual(inv.markers(self.title), {16})
        (marker.parent / "extra").touch()
        with self.assertRaises(inv.Invalid):
            inv.markers(self.title)

    def test_read_error_does_not_disclose_paths(self):
        output = io.StringIO()
        with patch.object(sys, "argv", ["inventory", "--game", ".", "--probe-base-files", "."]), \
                patch.object(inv, "inventory", side_effect=OSError("private-location")), \
                contextlib.redirect_stdout(output):
            self.assertEqual(inv.main(), 1)
        self.assertNotIn("private-location", output.getvalue())
        self.assertFalse(json.loads(output.getvalue())["inventory_complete"])


if __name__ == "__main__":
    unittest.main()
