"""Validate and atomically package a private Legacy outfit overlay.

Loose staging contains only patch/. The runtime mounts its entries below /vol/content
over either extracted files or a WUA. It never mounts the staging directory.
For each of data, data(us_en), data(us_fr) and data(us_sp) supply that locale's
resource index and param/ui/ui_character_db.bin. An index lists logical names
relative to data, including entries that still come from the unmodified game.
Loose files start at byte zero, even if the index reports a package offset.

Packed staging from tools/presentation/overlay.py contains overlay.json and
content/patch/. Check the receipt against the extracted US v304 update and
emit just the patch entries. Receipts detect drift, not who made a layer.
Neither format proves table semantics, in-game selection or complete coverage.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import hashlib
import json
import os
import re
import stat
import struct
import tempfile
import zlib

from tools.presentation import dump


MAGIC = b"S4OUTF1\n"
PACKED_MAGIC = b"S4OUTF2\n"
LIMIT = 2 * 1024**3
MAX_FILES = 65535
MAX_PATH = 512
LOCALES = ("", "(us_en)", "(us_fr)", "(us_sp)")
TABLE = "param/ui/ui_character_db.bin"
ROOT = Path(__file__).resolve().parents[1]
BODY = re.compile(r"fighter/([a-z0-9_]+)/model/body/([cl]0[89])/(.+)")
PICTURE = re.compile(r"ui/replace/(?:append/)?chr/((?:chrn?|stock)_\d\d)/\1_([a-z0-9_]+)_(09|10)\.nut")
RESERVED = re.compile(r"(?:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\..*)?", re.I)
MODEL_PACKAGE = re.compile(r"data/fighter/([a-z0-9_]+)/model/([A-Za-z0-9_]+)(?:/([cl]0[89]))?/packed")
PICTURE_PACKAGE = re.compile(r"data(?:\(us_(?:en|fr|sp)\))?/ui/replace/(?:append/)?chr/(?:chrn?|stock)_\d\d/packed")
METADATA = {"patchlist", *("resource" + lang for lang in LOCALES)}
# In the US update these parts have their own localized packages. The
# additional portraits share one parent instead of a folder per kind.
REGIONAL_PART = re.compile(r"data\(us_(?:en|fr|sp)\)/fighter/robot/model/(?:gyro|gyroholder)/packed")
APPEND_PICTURES = re.compile(r"data(?:\(us_(?:fr|sp)\))?/ui/replace/append/chr/packed")


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def plain(path, *, folder, optional=False):
    try:
        info = path.lstat()
    except FileNotFoundError:
        if optional:
            return
        raise
    kind = stat.S_ISDIR(info.st_mode) if folder else stat.S_ISREG(info.st_mode) and info.st_nlink == 1
    require(kind and not getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT,
            "Expected an ordinary directory or unlinked regular file")
    return info


def inventory(root):
    files = {}
    size = len(MAGIC) + 4
    folders = [root]
    while folders:
        folder = folders.pop()
        seen = set()
        for path in folder.iterdir():
            name = path.relative_to(root).as_posix()
            require(len(name) <= MAX_PATH and name.count("/") < 32 and re.fullmatch(r"[A-Za-z0-9_.()/-]+", name)
                    and not path.name.startswith(".") and not path.name.endswith(".") and not RESERVED.fullmatch(path.name),
                    "Invalid guest path")
            key = name.lower()
            require(key not in seen, "Ambiguous guest path")
            seen.add(key)
            require(key == "patch" or key.startswith("patch/"), "Only patch/ can be staged")
            if stat.S_ISDIR(path.lstat().st_mode):
                plain(path, folder=True)
                folders.append(path)
                continue
            info = plain(path, folder=False)
            size += 6 + len(name) + info.st_size
            require(info.st_size > 0 and size <= LIMIT and len(files) < MAX_FILES, "Invalid pack size or file count")
            files[key] = (path, name, info)
        require(seen, "Empty staging directory")
    return files, size


def validate_layout(files):
    fighters = json.loads((ROOT / "tools/presentation/recolors.json").read_text(encoding="utf-8"))
    metadata = {"patch/resource" + lang for lang in LOCALES}
    require(metadata <= files.keys(), "Missing a regional resource index")
    data = {"data" + lang: {} for lang in LOCALES}
    staged, pictures = set(), set()
    for key, item in files.items():
        if key in metadata or key == "patch/patchlist":
            continue
        group, _, name = key[6:].partition("/")
        require(group in data, "Unexpected patch entry")
        if body := BODY.fullmatch(name):
            fighter, slot, leaf = body.groups()
            require(fighter in fighters and leaf.split("/")[-1] != "packed", "Unsupported fighter or packed body")
            staged.add((fighter, slot[0]))
        elif picture := PICTURE.fullmatch(name):
            fighter = picture[2]
            pictures.add("mariod" if fighter == "drmario" else fighter)
        else:
            require(name == TABLE, "Unrelated file in outfit staging")
        data[group][name] = item
    require(staged, "No staged fighters")
    roster = {f for f, kind in staged if kind == "c"}
    require(pictures <= roster and all(f in roster for f, _ in staged), "Missing matching fighter")
    for fighter, kind in staged:
        for slot in ("08", "09"):
            prefix = f"fighter/{fighter}/model/body/{kind}{slot}/"
            require(all(prefix + leaf in data["data"] for leaf in ("model.nud", "model.nut")),
                    f"Missing paired {kind}08/{kind}09 model for {fighter}")
    for entries in data.values():
        require(TABLE in entries, "Missing a regional character table")
    return data, staged, len(roster)


def read_index(item):
    path, _, info = item
    # Bound the fully materialized metadata before invoking the shared reader.
    require(128 < info.st_size <= 32 * 1024**2, "Invalid resource size")
    raw = path.read_bytes()
    start, _, _, _, _, _, size, _, _, count = struct.unpack_from("<10I", raw, 4)
    require(44 <= start < len(raw) and 0 < size <= 32 * 1024**2 and 0 < count <= size // 24,
            "Invalid resource header")
    return dump.index(raw)


def validate_indexes(files, data, staged):
    sizes = {}
    for lang in LOCALES:
        # Each localized guest sees its own overrides and the shared loose files.
        visible = data["data"] | data["data" + lang]
        named = set()
        for path, (_, stored, full, flags) in read_index(files["patch/resource" + lang]).items():
            if path.endswith("/"):
                continue
            key = path.lower()
            if key not in visible:
                body = BODY.fullmatch(key)
                require(not body or (body[1], body[2][0]) not in staged, "Missing indexed loose body file")
                continue
            require(key not in named, "Ambiguous resource names")
            named.add(key)
            _, name, info = visible[key]
            require(not flags & (dump.PACKED | 0x200) and stored == info.st_size and 0 < full <= LIMIT,
                    f"Resource does not match loose file {name}")
            require(sizes.setdefault(name, full) == full, "Regional resource sizes disagree")
        require(named == visible.keys(), "A staged file is absent from a resource index")
    return sizes


def source_patch(game, destination):
    """Match the native loader's one-level lookup. Never infer the title from a directory name."""
    from tools.base_readiness import _plain, _title, TITLE_IDS

    require(game is not None and ".." not in game.parts, "Packed outfits need an extracted US title")
    game = game.absolute()
    require(not destination.is_relative_to(game), "Pack destination is inside the title")
    for directory in (*reversed(game.parents), game):
        plain(directory, folder=True)
    require(not _title(game), "Select the parent of both extracted titles")
    titles = {}
    for child in game.iterdir():
        if _plain(child, True) and (identity := _title(child)):
            key = identity[0][:8]
            if key in ("00050000", "0005000E"):
                require(key not in titles, "Ambiguous base game or update")
                titles[key] = child, identity
    base, update = titles.get("00050000"), titles.get("0005000E")
    require(base and base[1][0] == TITLE_IDS["base"] and update and update[1] == (TITLE_IDS["update"], 304),
            "Packed outfits require the extracted US base and update v304")
    plain(update[0] / "content", folder=True)
    patch = update[0] / "content/patch"
    plain(patch, folder=True)
    return patch


def originals(patch, names):
    # Only inventory names are used to build paths. Manifest keys never reach the filesystem.
    found = {}
    for name in names:
        path = patch
        for part in name.split("/")[:-1]:
            path = path / part
            if plain(path, folder=True, optional=True) is None:
                break
        else:
            if info := plain(patch / name, folder=False, optional=True):
                require(0 < info.st_size <= LIMIT, "Invalid original file size")
                found[name] = info
    return found


def receipt(root, files, patch):
    def unique(pairs):
        result = dict(pairs)
        require(len(result) == len(pairs), "Duplicate overlay receipt field")
        return result

    require({p.name for p in root.iterdir()} == {"overlay.json", "content"}, "Incomplete or mixed overlay")
    manifest = root / "overlay.json"
    info = plain(manifest, folder=False)
    require(0 < info.st_size <= 16 * 1024**2, "Invalid overlay receipt size")
    doc = json.loads(manifest.read_text(encoding="utf-8"), object_pairs_hook=unique)
    require(isinstance(doc, dict) and doc.keys() == {"schema", "profile", "files", "over"}
            and doc["schema"] == "s4-overlay-1" and doc["profile"] == "legacy"
            and isinstance(doc["files"], dict) and isinstance(doc["over"], dict), "Invalid overlay receipt")
    names = {item[1].removeprefix("patch/"): item for item in files.values()}
    require(doc["files"].keys() == names.keys() and METADATA <= names.keys(), "Incomplete packed layer")
    expected = {}
    for name, (_, guest, stat_info) in names.items():
        entry = doc["files"][name]
        require(isinstance(entry, dict) and entry.keys() == {"size", "sha256"}
                and type(entry["size"]) is int and entry["size"] == stat_info.st_size
                and isinstance(entry["sha256"], str) and re.fullmatch("[a-f0-9]{64}", entry["sha256"]),
                "Invalid overlay file receipt")
        expected[guest] = entry["sha256"]
    before = originals(patch, names)
    require(METADATA <= before.keys() and doc["over"].keys() == before.keys(),
            "Overlay does not match the installed update")
    for name, original in before.items():
        with (patch / name).open("rb") as stream:
            require(os.path.samestat(original, os.fstat(stream.fileno()))
                    and hashlib.file_digest(stream, "sha256").hexdigest() == doc["over"][name],
                    "Overlay was made for different update files")
    return names, expected, before, info


def patchlist(path):
    require(path.stat().st_size <= 32 * 1024**2, "Oversized patchlist")
    data = path.read_bytes()
    count, = struct.unpack_from("<I", data, 4)
    require(data[2:4] == b"PL" and len(data) == (count + 1) * 128, "Malformed patchlist")
    names = set()
    for i in range(128, len(data), 128):
        name, end, _ = data[i:i+128].partition(b"\0")
        require(name and end, "Invalid patchlist name")
        name = name.decode("ascii")
        require(name not in names and ":" not in name and "\\" not in name
                and all(part not in ("", ".", "..") for part in name.split("/")), "Unsafe or duplicate patchlist name")
        names.add(name)
    return names


def validate_packages(names, patch):
    packages = names.keys() - METADATA
    parameters = {"data" + lang + "/param/packed" for lang in LOCALES}
    require(parameters <= packages, "Missing regional parameter package")
    require(any(PICTURE_PACKAGE.fullmatch(n) or APPEND_PICTURES.fullmatch(n) for n in packages), "No packed portraits")
    models, roster = set(), set()
    fighters = json.loads((ROOT / "tools/presentation/recolors.json").read_text(encoding="utf-8"))
    for name in packages - parameters:
        if REGIONAL_PART.fullmatch(name) or APPEND_PICTURES.fullmatch(name):
            require("data/" + name.split("/", 1)[1] in packages, "Regional package lacks shared data")
            # The common model goes through the normal roster and pair checks.
            # All localized paths still need matching patchlist and index rows.
            continue
        if PICTURE_PACKAGE.fullmatch(name):
            continue
        match = MODEL_PACKAGE.fullmatch(name)
        require(match and match[1] in fighters, "Unsupported outfit package")
        fighter, part, slot = match.groups()
        require((part == "body" and slot is not None) or
                (part != "body" and (not slot or slot.startswith("c"))), "Unsupported model slot")
        models.add((fighter, part, slot))
        if part == "body" and slot.startswith("c"):
            roster.add(fighter)
    require(roster, "No packed fighters")
    for fighter, part, slot in models:
        # Cloud's low-detail model exists on odd slots only. Recipes c02
        # and c07 therefore produce c08, c09 and l09, with no l08.
        odd_only = (fighter, part, slot) == ("cloud", "body", "l09")
        require(fighter in roster and (not slot or odd_only or all((fighter, part, slot[0]+n) in models for n in ("08", "09"))),
                "Missing paired outfit package")
    require(patchlist(names["patchlist"][0]) == patchlist(patch / "patchlist") | packages,
            "Patchlist does not cover exactly the original and staged packages")

    first = None
    for lang in LOCALES:
        rows = read_index(names["resource" + lang])
        for name in packages:
            group, folder = name.removesuffix("packed").split("/", 1)
            if group not in ("data", "data" + lang):
                continue
            row = rows.get(folder)
            require(row and row[3] & dump.PACKED, "Package absent from the resource index")
            if group != "data":
                require(row[3] & dump.OWN, "Package is not a regional override")
            if group == "data" and lang and f"data{lang}/{folder}packed" in packages:
                # This index gives the regional package size, not the shared package size.
                continue
            limit = names[name][2].st_size
            require(row[0] == 0 and row[1] == limit, "Packed folder size disagrees with resource")
            if "/model/body/" in folder:
                for leaf in ("model.nud", "model.nut"):
                    item = rows.get(folder + leaf)
                    require(item and item[1] > 0 and item[2] > 0 and item[0] + item[1] <= limit,
                            "Missing or truncated packed model")
        require(TABLE in rows, "Missing indexed character table")
        offset, stored, full, _ = rows[TABLE]
        item = names["data" + lang + "/param/packed"]
        require(0 < stored <= 1024**2 and 0 < full <= 1024**2 and offset + stored <= item[2].st_size,
                "Invalid packed character table")
        with item[0].open("rb") as stream:
            stream.seek(offset)
            table = stream.read(stored)
        require(len(table) == stored, "Truncated packed character table")
        if stored != full:
            table = dump.inflate(table, full, TABLE)
        require(first is None or first == table, "Regional character tables differ")
        first = table
    return len(roster)


def copy_checked(item, output, full, digest=None):
    path, name, info = item
    stored = info.st_size
    table = name.lower().endswith("/" + TABLE)
    if table:
        require(full <= 1024**2, "Character table is too large")
    decoded = bytearray() if table else None
    stream = zlib.decompressobj() if stored != full else None
    hasher = hashlib.sha256() if digest else None
    output.write(struct.pack(">HI", len(name), stored))
    output.write(name.encode("ascii"))
    with path.open("rb") as source:
        require(os.path.samestat(info, os.fstat(source.fileno())), "File replaced during packing")
        left = stored
        while left:
            chunk = source.read(min(left, 1024**2))
            require(chunk, "Short read from staging")
            left -= len(chunk)
            output.write(chunk)
            if hasher:
                hasher.update(chunk)
            while chunk:
                part = stream.decompress(chunk, min(full + 1, 1024**2)) if stream else chunk
                full -= len(part)
                require(full >= 0, "Decoded size exceeds the resource entry")
                if table:
                    decoded.extend(part)
                chunk = stream.unconsumed_tail if stream else b""
        require(not source.read(1) and full == 0 and (not stream or stream.eof and not stream.unused_data),
                "Wrong stored or decoded size")
        require(not hasher or hasher.hexdigest() == digest, "Overlay file failed its SHA-256 check")
    return decoded


def unchanged(before, after):
    return os.path.samestat(before, after) and before.st_size == after.st_size and (
        before.st_mtime_ns == after.st_mtime_ns and before.st_ctime_ns == after.st_ctime_ns)


def build(root: Path, destination: Path, *, game: Path | None = None) -> dict:
    """Write one deterministic pack or raise ValueError, preserving an existing pack."""
    try:
        require(".." not in root.parts and ".." not in destination.parts, "Parent traversal is forbidden")
        root, destination = root.absolute(), destination.absolute()
        for parent in reversed(root.parents):
            plain(parent, folder=True)
        plain(root, folder=True)
        for parent in reversed(destination.parents):
            plain(parent, folder=True, optional=True)
        plain(destination, folder=False, optional=True)
        require(not destination.is_relative_to(root), "Pack destination is inside staging")
        require(not destination.is_relative_to(ROOT) or destination.is_relative_to(ROOT / "private"),
                "Repository outputs must stay in private/")
        packed = any(p.name in ("content", "overlay.json") for p in root.iterdir())
        staging = root / "content" if packed else root
        plain(staging, folder=True)
        files, size = inventory(staging)
        if packed:
            patch = source_patch(game, destination)
            names, expected, sources, manifest = receipt(root, files, patch)
            fighters = validate_packages(names, patch)
        else:
            data, staged, fighters = validate_layout(files)
            sizes = validate_indexes(files, data, staged)
        destination.parent.mkdir(parents=True, exist_ok=True)
        temp = tempfile.NamedTemporaryFile(dir=destination.parent, delete=False)
        try:
            with temp:
                temp.write((PACKED_MAGIC if packed else MAGIC) + struct.pack(">I", len(files)))
                first = None
                for key in sorted(files):
                    item = files[key]
                    if packed:
                        copy_checked(item, temp, item[2].st_size, expected[item[1]])
                        continue
                    table = copy_checked(item, temp, sizes.get(item[1], item[2].st_size))
                    if table is not None:
                        require(first is None or first == table, "Regional character tables differ")
                        first = table
                require(temp.tell() == size, "Pack size changed")
            # Reject modifications made while reading the indexes or streaming large models.
            if packed:
                plain(staging, folder=True)
                require(unchanged(manifest, plain(root / "overlay.json", folder=False))
                        and {p.name for p in root.iterdir()} == {"overlay.json", "content"}
                        and source_patch(game, destination) == patch, "Overlay receipt or title changed")
                after = originals(patch, names)
                require(sources.keys() == after.keys() and all(unchanged(s, after[n]) for n, s in sources.items()),
                        "Update changed during packing")
            current, _ = inventory(staging)
            require(current.keys() == files.keys(), "Staging changed during packing")
            for key, (_, name, before) in files.items():
                _, now, after = current[key]
                require(now == name and unchanged(before, after), "Staging changed during packing")
            os.replace(temp.name, destination)
        finally:
            Path(temp.name).unlink(missing_ok=True)
        return {"fighters": fighters, "tables": len(LOCALES), "files": len(files), "bytes": size}
    except (OSError, IndexError, OverflowError, RecursionError, struct.error, zlib.error) as exc:
        raise ValueError("Invalid outfit staging or output") from exc
