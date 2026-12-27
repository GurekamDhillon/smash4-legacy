"""Count the outfits each fighter has in the player's own Smash 4 dump. Reads the index only.

    python tools/presentation/outfits.py --game "<game folder>" --update "<update folder>"

An outfit counts if it has a body and every picture the game shows for it. Miis are put together from parts and are
not counted. See docs/presentation/DUMP.md.
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import collections
from pathlib import Path
import re
import sys

from dump import Dump, Invalid

LEAST = 10
PICTURES = ("chr_00", "chr_11", "chr_12", "chr_13", "stock_90")     # the ones the game has for every single outfit
OTHER_NAME = {"mariod": "drmario"}                                  # pictures under another name than the fighter
NAMES = {   # the tracker's name for each fighter of the game's files
    "bayonetta": "Bayonetta", "captain": "Captain Falcon", "cloud": "Cloud", "dedede": "King Dedede", "diddy": "Diddy Kong",
    "donkey": "Donkey Kong", "duckhunt": "Duck Hunt", "falco": "Falco", "fox": "Fox", "gamewatch": "Mr. Game & Watch",
    "ganon": "Ganondorf", "gekkouga": "Greninja", "ike": "Ike", "kamui": "Corrin", "kirby": "Kirby", "koopa": "Bowser",
    "koopajr": "Bowser Jr.", "link": "Link", "littlemac": "Little Mac", "lizardon": "Charizard", "lucario": "Lucario",
    "lucas": "Lucas", "lucina": "Lucina", "luigi": "Luigi", "mario": "Mario", "mariod": "Dr. Mario", "marth": "Marth",
    "metaknight": "Meta Knight", "mewtwo": "Mewtwo", "miifighter": "Mii Brawler", "miigunner": "Mii Gunner",
    "miiswordsman": "Mii Swordfighter", "murabito": "Villager", "ness": "Ness", "pacman": "Pac-Man", "palutena": "Palutena",
    "peach": "Peach", "pikachu": "Pikachu", "pikmin": "Olimar", "pit": "Pit", "pitb": "Dark Pit", "purin": "Jigglypuff",
    "reflet": "Robin", "robot": "R.O.B.", "rockman": "Mega Man", "rosetta": "Rosalina & Luma", "roy": "Roy", "ryu": "Ryu",
    "samus": "Samus", "sheik": "Sheik", "shulk": "Shulk", "sonic": "Sonic", "szerosuit": "Zero Suit Samus",
    "toonlink": "Toon Link", "wario": "Wario", "wiifit": "Wii Fit Trainer", "yoshi": "Yoshi", "zelda": "Zelda"}
BODY = re.compile(r"fighter/([^/]+)/model/body/c(\d\d)/model\.nud")
PICTURE = re.compile(r"ui/replace/(?:append/)?chr/([a-z]+_\d\d)/\1_(\w+)_(\d\d)\.nut")
NAME = re.compile(r"ui/replace/(?:append/)?chr/(chrn_\d\d)/\1_(\w+)_(\d\d)\.nut")


def outfits(paths):
    """{fighter: (whole outfits, bodies)} for everyone with a body and a stock icon."""
    bodies, pictures = collections.defaultdict(set), collections.defaultdict(set)
    for path in paths:
        if m := BODY.fullmatch(path):
            bodies[m[1]].add(int(m[2]))
        elif m := PICTURE.fullmatch(path):
            pictures[m[2].lower(), m[1]].add(int(m[3]) - 1)         # pictures count from one, bodies from zero
    found = {}
    for fighter, slots in sorted(bodies.items()):
        name = OTHER_NAME.get(fighter, fighter)
        if pictures[name, "stock_90"] and not fighter.startswith("mii"):
            found[fighter] = len(slots.intersection(*(pictures[name, kind] for kind in PICTURES))), len(slots)
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--game", type=Path, required=True, help="extracted base game")
    parser.add_argument("--update", type=Path, required=True, help="extracted update")
    args = parser.parse_args(argv)
    try:
        found = outfits(Dump(args.game, args.update).files)
    except (Invalid, OSError) as error:
        print(f"Cannot be used. {error}", file=sys.stderr)
        return 2
    for fighter, (whole, bodies) in found.items():
        print(f"{fighter:14}{whole:3} whole of {bodies:2} bodies, {max(0, LEAST - whole)} more for {LEAST}")
    print(f"{len(found)} fighters, {sum(w for w, _ in found.values())} whole outfits, "
          f"{sum(max(0, LEAST - w) for w, _ in found.values())} more needed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
