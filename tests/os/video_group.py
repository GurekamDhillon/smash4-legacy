"""Check reordered video against an independent decoder with no playback or audio.

Run video_group.py <video_group_check.exe> [--movie <local opening.mp4> --full].
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import json
import os
from pathlib import Path
import re
import struct
import subprocess as sp
import sys


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def run(command, data=b""):
    flags = sp.CREATE_NO_WINDOW | sp.BELOW_NORMAL_PRIORITY_CLASS if os.name == "nt" else 0
    return sp.run(command, input=data, stdout=sp.PIPE, check=True, timeout=240,
                  creationflags=flags).stdout


def ffmpeg(data, source, args):
    return run(["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1",
                "-filter_threads", "1", *source, "-map", "0:v:0", "-an", "-sn", "-dn",
                "-threads", "1", *args, "pipe:1"], data)


def generated():
    # Original changing luma pattern. Force two B pictures between references.
    data = bytearray()
    for n in range(13):
        data.extend(32 + ((x + 3 * n) // 4 + y // 8) % 16 * 10
                    for y in range(48) for x in range(64))
        data.extend(bytes([88 + n, 144 - n]) * (32 * 24))
    return ffmpeg(data, ["-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", "64x48",
                         "-r", "30", "-i", "pipe:0"],
                  ["-c:v", "libx264", "-profile:v", "main", "-x264-params",
                   "bframes=2:b-adapt=0:scenecut=0:keyint=30:threads=1",
                   "-movflags", "frag_keyframe+empty_moov+default_base_moof", "-f", "mp4"])


def access_units(data, source, count):
    # Normalize to one delimiter per access unit. The US opening already
    # has delimiters, while the generated stream may omit them.
    command = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1", *source,
               "-map", "0:v:0", "-an", "-sn", "-dn", "-frames:v", str(count), "-c:v", "copy",
               "-bsf:v", "h264_mp4toannexb,filter_units=remove_types=9,h264_metadata=aud=insert",
               "-f", "h264", "pipe:1"]
    flags = sp.CREATE_NO_WINDOW | sp.BELOW_NORMAL_PRIORITY_CLASS if os.name == "nt" else 0
    with sp.Popen(command, stdin=sp.PIPE if data else sp.DEVNULL, stdout=sp.PIPE, creationflags=flags) as p:
        try:
            if data:  # small generated test only
                p.stdin.write(data)
                p.stdin.close()
            tail = b""
            while block := p.stdout.read(256 * 1024):
                chunk = tail + block
                offsets = [m.start() for m in re.finditer(rb"\x00\x00\x00?\x01\x09", chunk)]
                require(offsets and offsets[0] == 0, "missing access unit delimiter")
                for a, b in zip(offsets, offsets[1:]):
                    yield chunk[a:b]
                tail = chunk[offsets[-1]:]
                require(len(tail) <= 32 << 20, "oversized packet")
            require(tail and p.wait(timeout=30) == 0, "remux failed")
            yield tail
        finally:
            if p.poll() is None:
                p.terminate()


def check(program, movie=None, full=False):
    data = b"" if movie else generated()
    source = ["-i", str(movie) if movie else "pipe:0"]
    info = json.loads(run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                           "-show_entries", "packet=pts,flags,size:stream=width,height,codec_name",
                           "-of", "json", *source], data))
    video, = info["streams"]
    width, height = video["width"], video["height"]
    require(video["codec_name"] == "h264" and 0 < width <= 2800 and 0 < height <= 1408, "video format")
    packets = info["packets"]
    keys = [i for i, packet in enumerate(packets) if "K" in packet["flags"]] + [len(packets)]
    require(0 < len(packets) <= 65536 and keys[0] == 0, "first sync sample")
    if not full:
        keys = keys[:2]
    count = keys[-1]
    stamps = [int(p["pts"]) for p in packets[:count]]
    require(len(set(stamps)) == count, "duplicate timestamp")
    rank = {stamp: i for i, stamp in enumerate(sorted(stamps))}
    order = [rank[stamp] for stamp in stamps]
    if not movie:
        require(order != sorted(order), "synthetic stream lacks reordered pictures")
    # Decode straight from the original container, independently from the
    # remux used by the host. Keep only per-picture checksums in memory.
    checksums = ffmpeg(data, source, ["-frames:v", str(count), "-pix_fmt", "nv12",
                                       "-fps_mode", "passthrough", "-f", "framecrc"])
    rows = [row.split(b",") for row in checksums.splitlines() if not row.startswith(b"#")]
    require(len(rows) == count, "reference picture count")
    print(width, height, count, "frames,", sum(i != n for i, n in enumerate(order)),
          "reordered indices,", len(set(row[5] for row in rows)), "distinct reference checksums", flush=True)
    skip = None
    if movie and full:
        sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "driver"))
        from opening_timeline import exercise, inspect
        timing = exercise(inspect(movie), 370)
        skip = timing["skip"]["video_samples"]
        require(timing["play"]["video_samples"] == count and 0 < skip < count and
                timing["reordered_indices"] == sum(i != n for i, n in enumerate(order)),
                "opening timing disagreement")
        print("Simulated skip at tick 370 after", skip, "pictures", flush=True)
    from contextlib import closing
    with closing(access_units(data, source, count)) as units:
        for start, end in zip(keys, keys[1:]):
            require(1 <= end-start <= 256 and order[start] == start and
                    sorted(order[start:end]) == list(range(start, end)), "dependent sync group")
            stop = skip - start if skip and start < skip <= end else min(2, end-start)
            wire = bytearray(struct.pack("<IIII", width, height, end-start, stop))
            for i in range(start, end):
                row = rows[i]
                require(int(row[4]) == width * height * 3 // 2, "reference layout")
                packet = next(units)
                wire.extend(struct.pack("<III", order[i]-start, int(row[5], 16), len(packet)))
                wire.extend(packet)
                require(len(wire) <= 33 << 20, "oversized group")
            receipt = run([program], wire).decode().strip()
            require(receipt == f"PASS {end-start} frames twice, cancel after {stop} and restart, invalid order rejected",
                    "missing decoder receipt")
            print("start", start, receipt, flush=True)
        require(next(units, None) is None, "extra packets")
    print("PASS",len(keys)-1,"groups,",count,"pictures per pass")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("--movie", type=Path)
    parser.add_argument("--full", action="store_true", help="check every independent group in the supplied movie")
    args = parser.parse_args()
    check(args.program.resolve(strict=True))
    if args.movie:
        check(args.program.resolve(strict=True), args.movie.resolve(strict=True), args.full)
