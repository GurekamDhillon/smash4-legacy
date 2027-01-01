"""Synthetic records only. No title, image or reference folder required."""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ground_routes as routes

g = routes.ground
m = g.moves
HIT = next(iter(g.HITS))
UNKNOWN = 731
SIZES = {**m.LINEAR, UNKNOWN: 2, UNKNOWN+1: 18, UNKNOWN+2: 6}


def words(*args):
    return struct.pack(f">{len(args)}I", *args)


def timer(at):
    return struct.pack(">If", g.ABS, at)


def hit():
    return words(HIT) + bytes(4*(g.HITS[HIT][1]-1))


def strike(t):
    return timer(t)+hit()+timer(t+1)+words(g.CLEAR, m.CLEAR[0], m.END, m.END)


def article_throw(down, t=8):
    first = words(UNKNOWN+1, g.APPLY)+bytes(64)
    last = words(UNKNOWN+2, m.END)+bytes(16)
    return ((timer(3)+hit() if down else b"")+first+timer(t)
            +(words(g.CLEAR) if down else b"")+last+words(m.END))


class GroundRoutes(unittest.TestCase):
    def test_rapid_sequence_and_duplicate_jab(self):
        rapid = ("attack100start", "attack100", "attack100end")
        start, loop, finish = map(routes.key, rapid)
        jab = routes.key("attack11")
        def table(*ids):
            body = hit()+words(m.END)
            base = 16+8*len(ids)
            entries = b"".join(words(slot, base+i*len(body)) for i, slot in enumerate(ids))
            return b"ACMD"+words(2, len(ids), 0)+entries+body*len(ids)
        files = {"metaknight": {"motion.mtable": words(0, start, loop, finish),
                                "game.bin": table(loop, finish), "main.pac": b"clips"},
                 "rockman": {"motion.mtable": words(jab, 0, jab), "game.bin": table(jab)}}
        names = {("fitmetaknightbodymainc00"+name+".omo").encode("ascii"): [True]
                 for name in rapid[:2]}
        def read(path):
            return files[path.split("/")[1]][path.split("/")[-1]]
        with patch.object(m, "animation_names", return_value=names):
            self.assertEqual(routes.jab_scripts(read, SIZES),
                             dict(rapid=dict(zip(rapid, [1, 2, 3])), ambiguous=[0, 2]))
            for fighter, name, content in (
                    ("metaknight", "game.bin", table(start, loop, finish)),
                    ("metaknight", "motion.mtable", words(start, loop, loop, finish)),
                    ("metaknight", "motion.mtable", words(finish, loop)+b"x"),
                    ("rockman", "motion.mtable", words(jab)),
                    ("rockman", "motion.mtable", words(jab, jab, jab))):
                with self.subTest(fighter=fighter, name=name), patch.dict(files[fighter], {name: content}):
                    self.assertRaises(ValueError, routes.jab_scripts, read, SIZES)
            names.clear()
            self.assertRaises(ValueError, routes.jab_scripts, read, SIZES)

    def setUp(self):
        self.ids = []
        self.params = bytes(14)+bytes([1])*72
        self.animation, self.frames, self.scripts = {}, {}, {}
        for label, group in g.VARIANTS["ryu"].items():
            name = f"fitryubodymain{group}{label}.omo".encode()
            self.ids.append(routes.key(label))
            self.animation[name], self.frames[name] = [True], [12]
            self.scripts[routes.key(label)] = strike(2 if label.endswith("s") else 3)
        self.motions = []
        self.weapons = {name: {} for name in routes.WEAPONS}
        for label in ("catchattack", *routes.THROWS):
            name = f"fitpikminymain{g.ACTIONS[label]}{label}.omo".encode()
            self.animation[name], self.frames[name] = [True], [12]
            self.motions.append(routes.key(label))
            for directory in self.weapons.values():
                directory[routes.key(label)] = (timer(5)+hit()+words(m.END) if label == "catchattack"
                                                 else article_throw(label == "throwlw"))

    def pairs(self):
        return routes.pairs(self.ids, self.params, self.animation, self.frames, self.scripts, SIZES)

    def articles(self):
        return routes.articles(self.motions, self.animation, self.frames, self.weapons, SIZES)

    def test_names_and_operands(self):
        self.assertIsNone(g.linear(strike(2)))  # no change to canonical report
        result = self.pairs()
        self.assertEqual(len(result), 3)
        self.assertEqual(result["attack11"]["attack11s"]["intervals"], [(2, 3)])
        self.assertEqual(result["attack11"]["attack11w"]["intervals"], [(3, 4)])
        self.assertEqual(self.articles()["throwf"]["blue"],
                         dict(unsupported_word=0, commands=4, physical_timers=(8,)))
        self.assertEqual(self.articles()["catchattack"]["red"], dict(declaration=5))

    def test_require_both_variants(self):
        weak = routes.key("attack11w")
        self.ids.append(weak)
        self.assertRaises(ValueError, self.pairs)
        self.ids.pop()
        self.scripts[weak] = self.scripts[routes.key("attack11s")]
        self.assertRaises(ValueError, self.pairs)
        self.scripts.pop(weak)
        self.assertRaises(ValueError, self.pairs)

    def test_reject_wrong_clip_and_field(self):
        name = b"fitryubodymainc00attack11s.omo"
        self.frames[name] = [2]
        self.assertRaises(ValueError, self.pairs)
        self.frames[name] = [12]
        self.animation[name] = [True, True]
        self.assertRaises(ValueError, self.pairs)
        self.animation[name] = [True]
        self.params = bytes(len(self.params))
        self.assertRaises(ValueError, self.pairs)

    def test_bad_script_boundaries(self):
        for data in (timer(1)+words(HIT, m.END), words(m.END)+strike(1), strike(2)+words(m.END),
                     strike(2)[:-8]+words(m.END), timer(1)+words(UNKNOWN, HIT, m.END)):
            self.scripts[routes.key("attackhi3s")] = data
            self.assertRaises(ValueError, self.pairs)

    def test_require_all_articles(self):
        self.motions.append(self.motions[0])
        self.assertRaises(ValueError, self.articles)
        self.motions.pop()
        self.weapons["red"].pop(routes.key("throwf"))
        self.assertRaises(ValueError, self.articles)
        self.weapons.pop("red")
        self.assertRaises(ValueError, self.articles)

    def test_truncated_or_different_article(self):
        for data in (words(UNKNOWN, m.END), words(UNKNOWN, 0, m.END, m.END),
                     timer(1)+words(UNKNOWN, 0, m.END)):
            self.weapons["white"][routes.key("throwhi")] = data
            self.assertRaises(ValueError, self.articles)

    def test_separate_timers_without_inferred_application(self):
        for at in (3, 2, 7.5, 13, float("nan")):
            self.weapons["blue"][routes.key("throwlw")] = article_throw(True, at)
            self.assertRaises(ValueError, self.articles)
        self.weapons["blue"][routes.key("throwlw")] = article_throw(True, 6)
        rows = self.articles()["throwlw"]
        self.assertEqual(rows["blue"]["physical_timers"], (3, 6))
        self.assertEqual(rows["white"]["physical_timers"], (3, 8))
        self.assertNotIn("application", rows["blue"])

    def test_pummel_requires_timer_and_hit(self):
        for data in (timer(float("nan"))+hit(), timer(13)+hit(), timer(4.5)+hit(),
                     timer(3)+hit()+hit(), timer(3)+words(m.CLEAR[0], HIT)):
            self.weapons["yellow"][routes.key("catchattack")] = data+words(m.END)
            self.assertRaises(ValueError, self.articles)

    def test_pivot_candidate_requires_review(self):
        self.weapons["blue"][routes.key("catchturn")] = strike(1)
        self.assertRaises(ValueError, self.articles)


if __name__ == "__main__":
    unittest.main()
