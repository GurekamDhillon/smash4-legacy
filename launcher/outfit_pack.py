"""Validate and atomically package a private loose Legacy outfit overlay.

The root contains only patch/. The runtime mounts its entries below /vol/content
over either extracted files or a WUA. It never mounts the staging directory.
For each of data, data(us_en), data(us_fr) and data(us_sp) supply that locale's
resource index and param/ui/ui_character_db.bin. An index lists logical names
relative to data, including entries that still come from the unmodified game.
Loose files start at byte zero, even if the index reports a package offset.

This checks staged files and their index sizes. It does not create indexes,
interpret the optional binary patchlist, prove the meaning of the table's
columns, or check that a game loaded the extra slots. A per-fighter staging
test is permitted. Complete roster and live gameplay checks remain separate.
"""
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import json
import os
import re
import stat
import struct
import tempfile
import zlib

from tools.presentation import dump


MAGIC = b"S4OUTF1\n"
LIMIT = 2 * 1024**3
MAX_FILES = 65535
MAX_PATH = 512
LOCALES = ("", "(us_en)", "(us_fr)", "(us_sp)")
TABLE = "param/ui/ui_character_db.bin"
ROOT = Path(__file__).resolve().parents[1]
BODY = re.compile(r"fighter/([a-z0-9_]+)/model/body/([cl]0[89])/(.+)")
PICTURE = re.compile(r"ui/replace/(?:append/)?chr/((?:chrn?|stock)_\d\d)/\1_([a-z0-9_]+)_(09|10)\.nut")
RESERVED = re.compile(r"(?:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\..*)?", re.I)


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


def copy_checked(item, output, full):
    path, name, info = item
    stored = info.st_size
    table = name.lower().endswith("/" + TABLE)
    if table:
        require(full <= 1024**2, "Character table is too large")
    decoded = bytearray() if table else None
    stream = zlib.decompressobj() if stored != full else None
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
            while chunk:
                part = stream.decompress(chunk, min(full + 1, 1024**2)) if stream else chunk
                full -= len(part)
                require(full >= 0, "Decoded size exceeds the resource entry")
                if table:
                    decoded.extend(part)
                chunk = stream.unconsumed_tail if stream else b""
        require(not source.read(1) and full == 0 and (not stream or stream.eof and not stream.unused_data),
                "Wrong stored or decoded size")
    return decoded


def build(root: Path, destination: Path) -> dict:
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
        files, size = inventory(root)
        data, staged, fighters = validate_layout(files)
        sizes = validate_indexes(files, data, staged)
        destination.parent.mkdir(parents=True, exist_ok=True)
        temp = tempfile.NamedTemporaryFile(dir=destination.parent, delete=False)
        try:
            with temp:
                temp.write(MAGIC + struct.pack(">I", len(files)))
                first = None
                for key in sorted(files):
                    item = files[key]
                    table = copy_checked(item, temp, sizes.get(item[1], item[2].st_size))
                    if table is not None:
                        require(first is None or first == table, "Regional character tables differ")
                        first = table
                require(temp.tell() == size, "Pack size changed")
            # Reject modifications made while reading the indexes or streaming large models.
            current, _ = inventory(root)
            require(current.keys() == files.keys(), "Staging changed during packing")
            for key, (_, name, before) in files.items():
                _, now, after = current[key]
                require(now == name and os.path.samestat(before, after) and before.st_size == after.st_size
                        and before.st_mtime_ns == after.st_mtime_ns and before.st_ctime_ns == after.st_ctime_ns,
                        "Staging changed during packing")
            os.replace(temp.name, destination)
        finally:
            Path(temp.name).unlink(missing_ok=True)
        return {"fighters": fighters, "tables": len(LOCALES), "files": len(files), "bytes": size}
    except (OSError, IndexError, OverflowError, struct.error, zlib.error) as exc:
        raise ValueError("Invalid outfit staging or output") from exc
