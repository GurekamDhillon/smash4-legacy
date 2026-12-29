"""Compare the reviewed Windows session sources and WOFF2 metadata offline."""
# SPDX-License-Identifier: GPL-3.0-or-later
import argparse
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]

# These files carry the version placeholder __git__. Normalize CRLF checkouts.
MONO = {
    "monocypher.c": "f1f838cdd483bdebe0df0ff5c5ed60535e496f769c6a2f933ac4c0b114207123",
    "monocypher.h": "fcaf6ed771358bb4f40fba016f6518ae86ec02b1b877d2cc35ad92d3a26fd7b3",
    "monocypher-ed25519.c": "ce0d2f8e32ca8f66398ba5b3456cc74327c3eff14e7b950ce7d57be9025cc453",
    "monocypher-ed25519.h": "3a3035181f991a158d0e1c7567258f0bae8ba0f1f23c5512b4a1db1b3c9730ce",
    "LICENCE.md": "a5781770269d2516e52ba4863f790c10a16da4089a1e81823aee19ff1e9026b0",
}


def require(ok, item):
    if not ok:
        raise ValueError(item)


def version(text, prefix, parts):
    numbers = []
    for part in parts.split():
        key = prefix + "_" + part
        values = re.findall(r"^#define[ \t]+" + key + r"[ \t]+(\d+)[ \t]*$", text, re.M)
        require(len(values) == 1, key)
        numbers.extend(values)
    return ".".join(numbers)


def windows(deps):
    def read(path):
        return (deps / path).read_text(encoding="utf-8")

    enet = version(read("enet/include/enet/enet.h"), "ENET_VERSION", "MAJOR MINOR PATCH")
    require(enet == "1.3.13", "ENet version")
    notice = read("enet/LICENSE")
    require("Lee Salzman" in notice and "Permission is hereby granted" in notice, "ENet notice")
    for unit in "callbacks compress host list packet peer protocol win32".split():
        require((deps / "enet" / (unit + ".c")).stat().st_size > 0, "ENet " + unit)
    for name, expected in MONO.items():
        data = (deps / "monocypher" / name).read_bytes().replace(b"\r\n", b"\n")
        require(hashlib.sha256(data).hexdigest() == expected, "Monocypher " + name)
    result = {"enet": enet, "enet_unix_source_present": (deps / "enet/unix.c").is_file(),
              "monocypher": "__git__", "monocypher_matching_tag": "4.0.3",
               "monocypher_files_matched": len(MONO), "libusb": None}
    if (deps / "libusb").exists():
        usb = version(read("libusb/libusb/version.h"), "LIBUSB", "MAJOR MINOR MICRO")
        usb += "." + version(read("libusb/libusb/version_nano.h"), "LIBUSB", "NANO")
        require(usb == "1.0.27.11882", "libusb version")
        require("version 2.1 of the License, or (at your option) any later version" in
                read("libusb/libusb/libusb.h"), "libusb header")
        require("Version 2.1, February 1999" in read("libusb/COPYING"), "libusb notice")
        result["libusb"] = usb
    return result


def fonts():
    from fontTools.ttLib import TTFont
    menu = ROOT / "mod/menus/fonts"
    web = ROOT / "tracker/public/fonts"
    rows = [
        (menu, "anton-latin-400-normal", "Anton-Regular", 400, "anton", "Anton Project Authors"),
        (menu, "russo-one-latin-400-normal", "RussoOne-Regular", 400, "russo-one", "Jovanny Lemonad"),
        (menu, "barlow-condensed-latin-700-normal", "BarlowCondensed-Bold", 700,
         "barlow-condensed", "Barlow Project Authors"),
        (menu, "barlow-condensed-latin-800-italic", "BarlowCondensed-ExtraBoldItalic", 800,
         "barlow-condensed", "Barlow Project Authors"),
        (web, "ibm-plex-mono", "IBMPlexMono-Medium", 500, "ibm-plex-mono", "IBM Corp."),
        (web, "oxanium", "Oxanium-ExtraLight", 200, "oxanium", "Oxanium Project Authors"),
        (web, "manrope", "Manrope-ExtraLight", 200, "manrope", "Manrope Project Authors"),
    ]
    discrepancies = []
    upstream_pairs = []
    for folder, stem, psname, weight, family, holder in rows:
        name = "LICENSE-" + family if folder == menu else family + "-license"
        notice = (folder / (name + ".txt")).read_text(encoding="utf-8")
        require(holder in notice and "SIL Open Font License, Version 1.1" in notice, stem + " notice")
        with TTFont(folder / (stem + ".woff2"), lazy=True) as font:
            names = font["name"]
            require(names.getDebugName(6) == psname, stem + " PostScript name")
            require(font["OS/2"].usWeightClass == weight, stem + " weight")
            require(bool(font["head"].macStyle & 2) == stem.endswith("-italic"), stem + " slant")
            embedded = names.getDebugName(0) or ""
            require(holder in embedded, stem + " embedded credit")
            if family in ("manrope", "oxanium"):
                axes = [(a.minValue, a.maxValue) for a in font["fvar"].axes if a.axisTag == "wght"]
                require(axes == [(200, 800)], stem + " weight axis")
            year = re.search(r"\b(19|20)\d\d\b", embedded)
            require(year, stem + " copyright date")
            if year.group() not in notice.splitlines()[0]:
                discrepancies.append(stem)
            if family == "manrope":
                # google/fonts b31870af, ofl/manrope/OFL.txt, words in order.
                digest = hashlib.sha256(" ".join(notice.split()).encode()).hexdigest()
                require(digest == "2e1d9322b6c0dacead747986c7641e9ab200d852cbc3514abbea4f79cbe544d2"
                        and names.getDebugName(5) == "Version 4.505" and
                        embedded == "Copyright 2019 The Manrope Project Authors (https://github.com/googlefonts/manrope)",
                        "Manrope metadata or notice differs from reviewed package")
                upstream_pairs.append(stem)
    return {"files": len(rows), "different_years": discrepancies,
            "upstream_date_pairs_matched": upstream_pairs}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dependencies", type=Path)
    parser.add_argument("--fonts", action="store_true")
    args = parser.parse_args()
    if not (args.dependencies or args.fonts):
        parser.error("select --dependencies PATH or --fonts")
    report = {"release_approved": False}
    try:
        if args.dependencies:
            report["windows_sources"] = windows(args.dependencies)
        if args.fonts:
            report["fonts"] = fonts()
    except ImportError:
        parser.exit(2, "Font inspection requires fontTools with Brotli support.\n")
    except (OSError, ValueError, KeyError) as exc:
        parser.exit(1, "Review input missing or changed. " +
                    (str(exc) if type(exc) is ValueError else type(exc).__name__) + "\n")
    print(json.dumps(report, sort_keys=True))
