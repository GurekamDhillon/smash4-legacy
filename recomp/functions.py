"""Finds every function: from sized symbols where the file has them, and from calls and stored code
addresses everywhere else. SPDX-License-Identifier: GPL-3.0-or-later

A function split in the wrong place is still correct: a branch that leaves a function becomes a call
followed by a return. It only costs speed. The approach follows Smash4PC's (MIT), see CREDITS.md.
"""
from bisect import bisect_right
from gekko import decode


def s26(w):
    v = w & 0x03FFFFFC
    return v - 0x04000000 if v & 0x02000000 else v


def s16(w):
    v = w & 0xFFFC
    return v - 0x10000 if v & 0x8000 else v


class Program:
    """Function list plus everything the C++ writer needs to know across functions."""

    def __init__(self, rpx):
        self.rpx = rpx
        self.overlaps = []
        starts = self._starts()
        self._split(starts)
        # Code addresses built inside code (a callback, say) start functions too, unless they are the
        # function's own switch table: a run of `b` it jumps into.
        extra = set()
        for site, target in rpx.code_refs:
            i = self.index_of(target)
            if i is None or not self.guessed[i] or self.start[i] == target:
                continue
            w = self.word(target)
            if not (self.index_of(site) == i and w >> 26 == 18 and not w & 1):
                extra.add(target)
        if extra:
            self._split(starts | extra)
        self._link()

    # ---- lookups ----
    def word(self, a):
        s = self.rpx.code_section(a)
        return self.rpx.words[s.addr][(a - s.addr) >> 2]

    def index_of(self, a):
        i = bisect_right(self.start, a) - 1
        return i if i >= 0 and a < self.end[i] else None

    def branch_target(self, a, w):
        t = self.rpx.rel24.get(a)
        if t is not None:
            return t
        d = s26(w) if w >> 26 == 18 else s16(w)
        return (d if w & 2 else a + d) & 0xFFFFFFFF

    # ---- boundaries ----
    def _starts(self):
        r = self.rpx
        starts = {r.entry} | {a for a in r.exports.values() if r.code_section(a)}
        for s in r.code:
            a = s.addr
            for w in r.words[s.addr]:
                if w & 0xFC000001 == 0x48000001:
                    t = self.branch_target(a, w)
                    if t != a + 4:
                        starts.add(t)
                a += 4
        code = {s.addr: s for s in r.code}
        for site, target in r.code_refs:
            if not any(s.contains(site) for s in code.values()):
                starts.add(target)
        return {a for a in starts if not a & 3 and r.code_section(a)}

    def _split(self, starts):
        r = self.rpx
        self.start, self.end, self.guessed = [], [], []
        ordered = sorted(starts)
        known = sorted(r.functions.items())
        self.overlaps = []

        def fill(lo, hi):
            """Code no symbol covers: cut at every known entry, padding trimmed."""
            i = bisect_right(ordered, lo)
            while lo < hi:
                nxt = ordered[i] if i < len(ordered) and ordered[i] < hi else hi
                i += 1
                a, b = lo, nxt
                while a < b and decode(a, self.word(a)) is None:
                    a += 4
                while b > a and decode(b - 4, self.word(b - 4)) is None:
                    b -= 4
                if a < b:
                    self.start.append(a); self.end.append(b); self.guessed.append(True)
                lo = nxt

        k = 0
        for s in r.code:
            at, stop = s.addr, s.addr + (s.size & ~3)
            while k < len(known) and known[k][0] < stop:
                a, size = known[k]
                k += 1
                if self.end and self.start[-1] <= a < a + size <= self.end[-1] and not a & 3:
                    continue             # a second way into the function before it, such as register savers
                if a < at or a & 3 or size & 3 or a + size > stop:
                    self.overlaps.append((a, size))
                    continue
                fill(at, a)
                self.start.append(a); self.end.append(a + size); self.guessed.append(False)
                at = a + size
            fill(at, stop)

    # ---- links between functions ----
    def _link(self):
        r = self.rpx
        self.is_start = set(self.start)
        self.entries = {}        # function index -> addresses inside it that something else enters
        self.switch = {}         # function index -> targets of its computed jumps
        self.stray = set()       # branch targets that are not code we know
        self.absent = 0          # branches to 0: optional functions the game was built without
        self.no_table = []       # computed jumps with no table found

        def enter(t):
            if t == 0:
                self.absent += 1
                return
            if t in self.is_start or t in r.import_at:
                return
            i = self.index_of(t)
            if i is None or t & 3:
                self.stray.add(t)
            else:
                self.entries.setdefault(i, set()).add(t)

        # setjmp keeps the stack pointer (r1) somewhere that is not the stack, longjmp puts it back.
        self.setjmp, self.longjmp = set(), set()
        jumps = []
        for i, (lo, hi) in enumerate(zip(self.start, self.end)):
            s = r.code_section(lo)
            ws = r.words[s.addr]
            for n in range((lo - s.addr) >> 2, (hi - s.addr) >> 2):
                w = ws[n]
                op = w >> 26
                if op == 18 or op == 16:
                    a = s.addr + n * 4
                    t = self.branch_target(a, w)
                    if w & 1:
                        if t != a + 4:
                            enter(t)
                    elif not lo <= t < hi:
                        enter(t)
                elif w >> 21 == 0x481 and w >> 16 & 31 != 1:       # stw r1, x(not r1)
                    self.setjmp.add(s.addr + n * 4)
                elif w >> 21 == 0x401 and w >> 16 & 31 != 1:       # lwz r1, x(not r1)
                    self.longjmp.add(s.addr + n * 4)
                elif w & 0xFC0007FF == 0x4C000420:
                    jumps.append((i, s.addr + n * 4))
        has_jump = {i for i, _ in jumps}
        for site, t in r.code_refs:
            i = self.index_of(t)
            if i is None:
                self.stray.add(t)
                continue
            if t == self.start[i]:
                continue
            if i in has_jump:
                # The table of `b` the Wii U compiler jumps into, or one label of an address table.
                a = t
                while a < self.end[i]:
                    self.switch.setdefault(i, set()).add(a)
                    w = self.word(a)
                    if w >> 26 != 18 or w & 1:
                        break
                    a += 4
            if self.index_of(site) != i:
                enter(t)
        self.no_table = [a for i, a in jumps if i not in self.switch]
        # From the instruction found to the address the function is called at
        # Both also handle the return address (LR); a lone load or store of r1 is something else.
        self.setjmp = {self._entry_before(a) for a in self.setjmp if self._contains(a, 0x7C0802A6)}
        self.longjmp = {self.index_of(a) for a in self.longjmp if self._contains(a, 0x7C0803A6)}

    def _contains(self, a, instruction):
        i = self.index_of(a)
        return any(self.word(b) & 0xFC1FFFFF == instruction for b in range(self.start[i], self.end[i], 4))

    def _entry_before(self, a):
        i = self.index_of(a)
        return max([self.start[i]] + [e for e in self.entries.get(i, ()) if e <= a])
