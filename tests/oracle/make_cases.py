"""Writes an RPX with one instruction per function: every instruction we translate, random registers. Then small functions
around every kind of branch, and random programs made of integer instructions, comparisons, branches and loops.

    python make_cases.py <out.rpx> <cases.inc> <programs.inc>     SPDX-License-Identifier: GPL-3.0-or-later
"""
import pathlib, random, struct, sys
HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE.parent.parent / "recomp")]
import gekko
from rpx_builder import Builder

BASE, SKIP = 0x02000000, {"b", "bc", "bclr", "bcctr", "sc", "rfi", "mfmsr", "mtmsr", "mfsr", "mfsrin", "mtsr", "mtsrin",
                          "dcbz_l", "mftb", "tlbie", "tlbsync", "dcbi", "mfspr", "mtspr", "icbi"}
rnd = random.Random(4)


def x(op, d, a, b, xo, rc=0): return op << 26 | d << 21 | a << 16 | b << 11 | xo << 1 | rc


def encodings():
    r = lambda: rnd.randrange(32)
    pairs = lambda n: rnd.sample(range(1, 32), n)
    floats = {59: gekko.OP59, 63: gekko.OP63_5, 4: gekko.OP4_5}
    for op, name in gekko.D_FORM.items():
        for _ in range(12):
            d, a = r(), r()
            low = rnd.randrange(65536)
            if name in gekko.LOAD_OPS or name in gekko.STORE_OPS:
                a = rnd.choice([n for n in range(1, 32) if n != d])     # update forms need ra != 0, ra != rd
                low = rnd.randrange(-600, 600) & 0xFFFF
                if name[1] == "f" or name[2] == "f": low &= 0xFFFC      # the processor stops on unaligned floats
                if name in ("lmw", "stmw"):
                    d = rnd.randrange(1, 32); a = rnd.randrange(1, d + 1) if name == "stmw" or d < 2 else rnd.randrange(1, d)
                    low &= 0xFFFC
                    if name == "lmw" and a >= d: continue
                elif not name.endswith("u") and rnd.random() < .2:
                    a, low = 0, rnd.randrange(64, 4000) & ~3
            if name in ("cmpi", "cmpli"): d &= 0x1C
            yield name, op << 26 | d << 21 | a << 16 | low
    for op, name in gekko.PSQ_D.items():
        for _ in range(40):
            yield name, op << 26 | r() << 21 | rnd.randrange(1, 32) << 16 | rnd.randrange(65536) & 0xF000 | rnd.randrange(-600, 600) & 0xFFF
    for name in ("rlwimi", "rlwinm", "rlwnm"):
        for _ in range(24):
            yield name, {"rlwimi": 20, "rlwinm": 21, "rlwnm": 23}[name] << 26 | rnd.randrange(1 << 26)
    for xo, name in gekko.OP31_ARITH.items():
        for _ in range(24):
            oe = 0 if name in ("mulhw", "mulhwu") else rnd.randrange(2)
            yield name, x(31, r(), r(), r(), xo | oe << 9, rnd.randrange(2))
    for xo, name in gekko.OP31.items():
        if name in SKIP: continue
        for _ in range(16):
            d, a, b = r(), r(), r()
            rc = 0
            if name in gekko.LOAD_OPS or name in gekko.STORE_OPS or name.startswith("dcb"):
                a, b = pairs(2)
                if name in gekko.LOAD_OPS and "u" in name[2:]:
                    d = rnd.choice([n for n in range(1, 32) if n != a])
                if not "u" in name[2:] and rnd.random() < .2 and name not in ("lswi", "stswi"): a = 0
                if name in ("lswi", "lswx"):        # the loaded registers must not include the address
                    d, a, b2 = 20, 3, 4
                    b = b2 if name == "lswx" else r()
                rc = int(name == "stwcx")
            elif name in ("cmp", "cmpl"): d &= 0x1C
            elif name == "mcrxr": d, a, b = d & 0x1C, 0, 0
            elif name == "mfcr": a = b = 0
            elif name == "mtcrf":
                yield name, 31 << 26 | r() << 21 | rnd.randrange(256) << 12 | xo << 1
                continue
            elif name not in ("tw", "sync", "eieio"): rc = rnd.randrange(2)
            yield name, x(31, d, a, b, xo, rc)
    for n in (1, 8, 9, 896, 903, 912, 919):         # XER, LR, CTR and the GQRs
        for _ in range(4):
            split = (n & 31) << 16 | (n >> 5) << 11
            yield "mfspr", 31 << 26 | r() << 21 | split | 339 << 1
            yield "mtspr", 31 << 26 | r() << 21 | split | 467 << 1
    for xo, name in gekko.OP19.items():
        if name in SKIP or name == "isync": continue
        for _ in range(16):
            yield name, x(19, r() & (0x1C if name == "mcrf" else 31), r() & (0x1C if name == "mcrf" else 31), 0 if name == "mcrf" else r(), xo)
    for op, table in floats.items():
        for xo, name in table.items():
            for _ in range(30):
                yield name, op << 26 | r() << 21 | r() << 16 | r() << 11 | r() << 6 | xo << 1
    for xo, name in gekko.OP63_10.items():
        for _ in range(24):
            d = r()
            if name in ("mcrfs",): continue         # reads status bits we do not track
            if name in ("mtfsb0", "mtfsb1"): d = rnd.choice((29, 30, 31))
            if name == "mtfsf": yield name, 63 << 26 | 1 << 17 | r() << 11 | xo << 1; continue
            if name == "mtfsfi": yield name, 63 << 26 | 7 << 23 | rnd.randrange(16) << 12 | xo << 1; continue
            if name.startswith("fcmp"): d &= 0x1C
            yield name, x(63, d, r(), r(), xo)
    for xo, name in gekko.OP4_10.items():
        if name in SKIP: continue
        for _ in range(24):
            yield name, x(4, r() & (0x1C if "cmp" in name else 31), r(), r(), xo)
    for xo, name in gekko.OP4_6.items():
        for _ in range(40):
            a, b = pairs(2)
            yield name, 4 << 26 | r() << 21 | a << 16 | b << 11 | rnd.randrange(16) << 7 | xo << 1


# ---- branches ----
BLR = 0x4E800020
STEP = lambda n: 14 << 26 | 31 << 21 | 31 << 16 | n                     # addi r31, r31, n: shows which way it went
def bc(bo, bi, to, lk=0): return 16 << 26 | bo << 21 | bi << 16 | to & 0xFFFC | lk
def to_reg(xo, bo, bi, lk=0): return 19 << 26 | bo << 21 | bi << 16 | xo << 1 | lk
def move(xo, r, n): return 31 << 26 | r << 21 | n << 16 | xo << 1      # mfspr 339, mtspr 467; LR is 8 and CTR 9
def address(r, at): return [15 << 26 | r << 21 | at >> 16, 24 << 26 | r << 21 | r << 16 | at & 0xFFFF]
KEEP, SHOW, BACK = move(339, 5, 8), move(339, 6, 8), move(467, 5, 8)    # LR to r5, then to r6 to be seen, and back


def branches(start):
    """name, words. The first one is what the others call. All 32 kinds of condition, also those with the hint for the processor."""
    helper, at = start, start
    def out(name, words):
        nonlocal at
        at += 4 * len(words)
        return name, words
    yield out("helper", [STEP(256), BLR])
    for _ in range(4):
        yield out("b", [18 << 26 | 12, STEP(1), BLR, STEP(16), BLR])
        yield out("bl", [KEEP, 18 << 26 | (helper - at - 4) & 0x3FFFFFC | 1, SHOW, BACK, BLR])
    for bo in range(32):
        for bi in rnd.sample(range(32), 8):
            yield out("bc", [bc(bo, bi, 12), STEP(1), BLR, STEP(16), BLR])
            yield out("bcl", [KEEP, bc(bo, bi, helper - at - 4, 1), SHOW, BACK, BLR])
            yield out("bclr", [to_reg(16, bo, bi), STEP(1), BLR])
            yield out("bclrl", [KEEP] + address(7, helper) + [move(467, 7, 8), to_reg(16, bo, bi, 1), SHOW, BACK, BLR])
            if bo & 4:                                                  # with CTR as the target it cannot count as well
                yield out("bcctr", address(7, helper) + [move(467, 7, 9), to_reg(528, bo, bi), STEP(1), BLR])
                yield out("bcctrl", [KEEP] + address(7, helper) + [move(467, 7, 9), to_reg(528, bo, bi, 1), SHOW, BACK, BLR])
            if not bo & 4 and bo & 2 == 0:                              # back, while CTR is not zero
                yield out("bc back", [14 << 26 | 7 << 21 | rnd.randrange(1, 40), move(467, 7, 9), STEP(1), bc(bo, bi, -4), BLR])


def program():
    """Random integer instructions and comparisons, branches forward over some of them, and loops that count down."""
    r = lambda: rnd.randrange(3, 30)
    three = [n for n in gekko.OP31_ARITH] + [n for n, name in gekko.OP31.items() if name in ("and", "or", "xor", "nand", "nor", "andc", "orc", "eqv", "slw", "srw", "sraw")]
    def plain():
        k = rnd.randrange(8)
        if k < 3: return x(31, r(), r(), r(), rnd.choice(three), rnd.randrange(2))
        if k < 5: return x(31, rnd.randrange(8) << 2, r(), r(), rnd.choice((0, 32)))
        if k == 5: return rnd.choice((10, 11)) << 26 | rnd.randrange(8) << 23 | r() << 16 | rnd.randrange(65536)
        if k == 6: return rnd.choice((12, 13, 14, 7, 8)) << 26 | r() << 21 | r() << 16 | rnd.randrange(65536)
        return x(19, rnd.randrange(32), rnd.randrange(32), rnd.randrange(32), rnd.choice((33, 129, 193, 225, 257, 289, 417, 449)))
    def block(n, loops):
        words = []
        while len(words) < n:
            k = rnd.randrange(6)
            if k == 0:                                                  # do not count CTR down inside a loop: it might never end
                inner = [plain() for _ in range(rnd.randrange(1, 6))]
                words += [bc(rnd.choice((4, 12) if loops else (0, 2, 4, 8, 10, 12, 16, 18)), rnd.randrange(32), 4 * len(inner) + 4)] + inner
            elif k == 1 and not loops:
                inner = block(rnd.randrange(2, 8), True)
                words += [14 << 26 | 30 << 21 | rnd.randrange(1, 12), move(467, 30, 9)] + inner + [bc(16, 0, -4 * len(inner))]
            else: words.append(plain())
        return words
    return block(rnd.randrange(8, 40), False) + [BLR]


cases = list(encodings())
for name, w in cases:
    i = gekko.decode(0, w)
    assert i is not None and i.op == name, (name, hex(w), i)
words = [v for _, w in cases for v in (w, BLR)]
programs, at = [], BASE + 4 * len(words)
for name, w in list(branches(at)) + [("program", program()) for _ in range(400)]:
    programs.append((name, at, w))
    at += 4 * len(w)
words += [v for _, _, w in programs for v in w]
b = Builder()
text = b.section(".text", 1, 6, BASE, struct.pack(">%dI" % len(words), *words))
for n in range(len(cases)):
    b.symbol("", BASE + n * 8, 8, 0x12, text)
for _, at, w in programs:
    b.symbol("", at, 4 * len(w), 0x12, text)
b.write(sys.argv[1], BASE)
pathlib.Path(sys.argv[2]).write_text("".join('{"%s", 0x%08Xu, 0x%08Xu},\n' % (n, w, BASE + k * 8) for k, (n, w) in enumerate(cases)))
pathlib.Path(sys.argv[3]).write_text("".join('{"%s", 0x%08Xu, {%s}},\n' % (n, at, ", ".join("0x%08Xu" % v for v in w)) for n, at, w in programs))
names = {n for n, _ in cases} | {"bclr", "bcctr"}
everything = set(gekko.D_FORM.values()) | set(gekko.PSQ_D.values()) | {"rlwimi", "rlwinm", "rlwnm"}
for t in (gekko.OP19, gekko.OP31, gekko.OP31_ARITH, gekko.OP59, gekko.OP63_5, gekko.OP63_10, gekko.OP4_5, gekko.OP4_6, gekko.OP4_10):
    everything |= set(t.values())
print("%d cases, %d different instructions; not compared: %s" % (len(cases), len(names), " ".join(sorted(everything - names))))
