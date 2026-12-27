"""Check a Smash 4 (Wii U) update dump and print what the recompiler has to handle.

    python check_smash4_dump.py "<update folder>/code/cross_f.rpx"

Reads only. Needs Python 3.9+, no packages. Exit code: 0 only if this is the target file.
"""
import hashlib, struct, sys, zlib

KNOWN = "a4cc56d89726c480637c20bea992a9afe8ee9ad9"   # USA update v304, the file this project targets
RELOCS = {1: "ADDR32", 4: "ADDR16_LO", 5: "ADDR16_HI", 6: "ADDR16_HA", 10: "REL24", 11: "REL14"}


def main(path):
    with open(path, "rb") as program:
        d = program.read()
    if d[:4] != b"\x7fELF":
        sys.exit("not an RPX file")
    sha = hashlib.sha1(d).hexdigest()
    print("sha1  %s  %s" % (sha, "matches the target file" if sha == KNOWN else "DIFFERENT from the target file: stop and ask"))
    print("entry %08X" % struct.unpack(">I", d[0x18:0x1C]))
    table = struct.unpack(">I", d[0x20:0x24])[0]
    size, count, names = struct.unpack(">HHH", d[0x2E:0x34])
    secs = []
    for i in range(count):
        h = struct.unpack(">10I", d[table + i * size:table + i * size + 40])
        body = d[h[4]:h[4] + h[5]] if h[1] != 8 else b""
        if h[2] & 0x08000000 and body:               # RPX sections are zlib-compressed: 4-byte size, then the stream
            body = zlib.decompress(body[4:])
        secs.append((h, body))
    strings = secs[names][1]
    for h, body in secs:
        name = strings[h[0]:strings.index(b"\0", h[0])].decode()
        if name in (".text", ".rodata", ".data", ".bss"):
            print("%-8s at %08X, %d bytes" % (name, h[3], h[5] if h[1] == 8 else len(body)))
        if name == ".text":
            words = struct.unpack(">%dI" % (len(body) // 4), body)
            print("         %d instructions, %d calls, %d indirect calls, %d returns" % (
                len(words), sum(w >> 26 == 18 and w & 3 == 1 for w in words), words.count(0x4E800421), words.count(0x4E800020)))
        if name == ".rela.text":
            kinds = {}
            for w in struct.unpack(">%dI" % (len(body) // 4), body)[1::3]:
                kinds[w & 255] = kinds.get(w & 255, 0) + 1
            print("code relocations:", ", ".join("%s %d" % (RELOCS.get(k, k), n) for k, n in sorted(kinds.items())))
    return 0 if sha == KNOWN else 1


def checked(path):
    try:
        return main(path)
    except (struct.error, ValueError, LookupError, MemoryError, zlib.error) as e:
        return "this file is damaged or cut short: %s" % e
    except OSError as e:
        return str(e)


if __name__ == "__main__":
    sys.exit(checked(sys.argv[1]) if len(sys.argv) == 2 else __doc__)
