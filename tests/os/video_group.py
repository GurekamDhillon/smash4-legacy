"""Check reordered video against an independent decoder with no playback or audio.

Run video_group.py <video_group_check.exe> [--movie <local opening.mp4> --full].
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
from contextlib import closing
from fractions import Fraction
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


def reference_crcs(checksums, stamps, width, height, time_base):
    # A repeated picture can have the correct checksum at the wrong instant.
    # Compare presentation times in the original stream's units, including
    # nonzero starts, before trusting the checksums in display order.
    lines = checksums.splitlines()
    clocks = [row.split(b":", 1)[1].strip().decode("ascii")
              for row in lines if row.startswith(b"#tb 0:")]
    require(clocks == [time_base], "reference time base")
    rows = [row.split(b",") for row in lines if not row.startswith(b"#")]
    require(len(rows) == len(stamps), "reference picture count")
    crcs = []
    for row, stamp in zip(rows, sorted(stamps)):
        require(len(row) >= 6 and int(row[0]) == 0 and int(row[2]) == stamp,
                "reference presentation time")
        require(int(row[4]) == width * height * 3 // 2, "reference layout")
        require(re.fullmatch(rb"0x[0-9a-fA-F]{8}", row[5].strip()), "reference checksum")
        crcs.append(int(row[5], 16))
    return crcs


def compare_packets(packets, keys, stamps, time_base, rate, pts, sizes, sync):
    # Different packet layouts can have identical sorted times and maxima.
    # Check decode order before applying the permutation to reference CRCs.
    scale = Fraction(time_base) * rate
    require(tuple(keys) == sync, "opening sync boundaries")
    require(tuple(int(p["size"]) for p in packets) == sizes, "opening sample sizes")
    require(tuple(stamp * scale for stamp in stamps) == pts, "opening packet order")


def opening_skip(movie, packets, keys, stamps, reordered, time_base):
    # Cross-check the independently parsed MP4 tables before decoding a
    # complete movie. A correct frame count alone does not establish cadence.
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "driver"))
    from opening_timeline import exercise, inspect
    def compare(rate, pts, sizes, sync):
        compare_packets(packets, keys, stamps, time_base, rate, pts, sizes, sync)

    inspected = inspect(movie, check_video=compare)
    count, delta, rate = inspected[0]
    timing = exercise(inspected, 370)
    skip = timing["skip"]["video_samples"]
    require(timing["play"]["video_samples"] == count == len(stamps) and 0 < skip < count and
            timing["reordered_indices"] == reordered, "opening timing disagreement")
    duration = Fraction(delta, rate) / Fraction(time_base)
    require(sorted(stamps) == [i * duration for i in range(count)], "opening sample cadence")
    require(timing["max_sync_samples"] == max(b - a for a, b in zip(keys, keys[1:])) and
            timing["max_sync_bytes"] == max(sum(int(p["size"]) for p in packets[a:b])
                                            for a, b in zip(keys, keys[1:])) and
            timing["decode_order_reversals"] == sum(a > b for a, b in zip(stamps, stamps[1:])),
            "opening sync or decode order disagreement")
    return skip


def check(program, movie=None, full=False):
    require(not full or movie, "--full requires --movie")
    data = b"" if movie else generated()
    source = ["-i", str(movie) if movie else "pipe:0"]
    info = json.loads(run(["ffprobe", "-v", "error", "-select_streams", "v:0",
                           "-show_entries", "packet=pts,flags,size:stream=width,height,codec_name,time_base",
                           "-of", "json", *source], data))
    video, = info["streams"]
    width, height = video["width"], video["height"]
    time_base = video["time_base"]
    require(video["codec_name"] == "h264" and 0 < width <= 2800 and 0 < height <= 1408
            and not (width % 2 or height % 2) and Fraction(time_base) > 0, "video format")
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
    reordered = sum(i != n for i, n in enumerate(order))
    if not movie:
        require(reordered, "synthetic stream lacks reordered pictures")
    skip = opening_skip(movie, packets, keys, stamps, reordered, time_base) if full else None
    # Decode straight from the original container, independently from the
    # remux used by the host. Keep only per-picture checksums in memory.
    checksums = ffmpeg(data, ["-copyts", *source], ["-frames:v", str(count), "-pix_fmt", "nv12",
                       "-fps_mode", "passthrough", "-enc_time_base:v", time_base, "-f", "framecrc"])
    crcs = reference_crcs(checksums, stamps, width, height, time_base)
    print(width, height, count, "frames,", reordered,
          "reordered indices,", len(set(crcs)), "distinct reference checksums", flush=True)
    if skip is not None:
        print("Simulated skip at tick 370 after", skip, "pictures", flush=True)
    with closing(access_units(data, source, count)) as units:
        for start, end in zip(keys, keys[1:]):
            require(1 <= end-start <= 256 and order[start] == start and
                    sorted(order[start:end]) == list(range(start, end)), "dependent sync group")
            stop = skip - start if skip and start < skip <= end else min(2, end-start)
            wire = bytearray(struct.pack("<IIII", width, height, end-start, stop))
            for i in range(start, end):
                packet = next(units, None)
                require(packet, "missing access unit")
                wire.extend(struct.pack("<III", order[i]-start, crcs[i], len(packet)))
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
    if args.full and not args.movie:
        parser.error("--full requires --movie")
    check(args.program.resolve(strict=True))
    if args.movie:
        check(args.program.resolve(strict=True), args.movie.resolve(strict=True), args.full)
