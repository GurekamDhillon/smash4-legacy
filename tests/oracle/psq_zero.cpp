// SPDX-License-Identifier: GPL-2.0-or-later
// Standalone, synthetic transfer diagnostics. No title files needed.
#include "local_psq_zero.h"
#if defined(S4_TEST_GENERIC_LANES)
namespace ppc {
decltype(psq_load) reference_load;
decltype(psq_store) reference_store;
}
#elif !defined(psq_load)
#error Test must use the generated-unit dispatch
#endif
#include <array>
#include <cstdio>
#include <cstdlib>

namespace ppc {
struct Access {
    uint32_t at, bytes;
    bool write;
    bool operator==(const Access&) const = default;
};
using Events = std::array<Access,2>;
using Bank = std::array<uint8_t,16>;
static Bank bank;
static Events events;
static unsigned size, count;
static constexpr unsigned aux = RAM_SIZE >> PAGE_SHIFT;
uint8_t* region(uint32_t addr, uint32_t bytes, bool write) {
    if (count == events.size()) std::abort();
    const uint32_t off = addr - MEM1_BASE;
    events[count++] = {off, bytes, write};
    if (off >= size || bytes > size - off) return nullptr;
    if (write) g_dirty[aux] = 1;
    return bank.data() + off;
}
[[noreturn]] void fatal(Context&, const char*, uint32_t value) { throw value; }
}

namespace {
using namespace ppc;
constexpr unsigned page = 1u << PAGE_SHIFT;
struct Outcome {
    std::array<uint8_t,page*2> memory{};
    Bank mapped{};
    Events accesses{};
    std::array<uint8_t,4> dirty{};
    std::array<uint64_t,64> registers{};
    unsigned used{};
    bool failed{};
    uint32_t code{};
    bool operator==(const Outcome&) const = default;
};

template<unsigned W, unsigned I>
Outcome run(bool candidate, bool write, uint32_t ea, uint32_t q, uint32_t x, uint32_t y,
            unsigned capacity, unsigned reg) {
    Outcome out;
    auto *m = out.memory.data();
    out.memory.fill(0xa5);
    bank.fill(0x55);
    ppc::size = capacity;
    count = 0;
    events = {};
    uint8_t* bytes = ea < page*2 ? m + ea : bank.data() + 1;
    const uint32_t values[] = {swapped(x), swapped(y)};
    if (!write) std::memcpy(bytes, values, sizeof values);
    g_dirty[0] = g_dirty[1] = g_dirty[aux] = 0;
    g_dirty[2] = 2;
    Context c{};
    c.gqr[I] = q;
    c.f[reg].ps0 = from_single(x);
    c.f[reg].ps1 = from_single(y);
    if (!write) {
        c.f[reg].ps0 = -33.5;
        c.f[reg].ps1 = 16.125;
    }
    try {
        if (write) {
            if (candidate) ppc::psq_store(c,m,ea,reg,W,I);
#ifdef S4_TEST_GENERIC_LANES
            else ppc::reference_store(c,m,ea,reg,W,I);
#else
            else (ppc::psq_store)(c,m,ea,reg,W,I);
#endif
        } else {
            if (candidate) ppc::psq_load(c,m,ea,reg,W,I);
#ifdef S4_TEST_GENERIC_LANES
            else ppc::reference_load(c,m,ea,reg,W,I);
#else
            else (ppc::psq_load)(c,m,ea,reg,W,I);
#endif
        }
    } catch (uint32_t v) { out.failed = true; out.code = v; }
    out.mapped = bank;
    out.used = count;
    out.accesses = events;
    out.dirty = {g_dirty[0],g_dirty[1],g_dirty[2],g_dirty[aux]};
    static_assert(sizeof out.registers == sizeof c.f);
    std::memcpy(out.registers.data(),c.f,sizeof c.f);
    return out;
}

unsigned n;
template<unsigned W=0, unsigned I=0>
void compare(bool write, uint32_t ea, uint32_t q, uint32_t x, uint32_t y, unsigned limit = 16) {
    unsigned reg = n % 32;
    auto a = run<W,I>(false,write,ea,q,x,y,limit,reg);
    auto b = run<W,I>(true,write,ea,q,x,y,limit,reg);
    if (!(a == b) || b.dirty[2] != 2) {
        std::fprintf(stderr,"mismatch in case %u, store=%d, register=%u\n",n,write,reg);
        std::exit(1);
    }
    ++n;
}
}

int main() {
    constexpr uint32_t w[] = {0,0x80000000,1,0x807fffff,0x00800000,0x3f800000,
        0xc0f00000,0x7f7fffff,0x7f800000,0xff800000,0x7f800001,0xffc12345};
    for (bool write : {false,true}) {
        for (unsigned ea = page-8; ea < page+8; ++ea)
            for (auto x : w) for (auto y : w)
                compare(write,ea,0,x,y);
        for (unsigned kind=0; kind<8; ++kind)
            for (unsigned scale : {0u,31u,32u,63u})
                for (unsigned shift : {0u,16u})
                    compare(write,page-1,(kind | (scale << 8)) << shift,0x3f800000,0xc0400000);
        compare<1,0>(write,page-1,0,0x3f800000,0x80000000);
        compare<0,4>(write,page-1,0x00070007,0x3f800000,0xc0400000);
        compare<1,7>(write,page-1,0x00060006,0x3f800000,0xc0400000);
        for (unsigned available : {0u,5u,9u})
            compare(write,ppc::MEM1_BASE+1,0,0x7f800001,0x80000000,available);
        for (auto ea : {ppc::RAM_SIZE,0xfffffffdu})
            compare(write,ea,0,0,0);
    }
    std::printf("PASS %u differential cases\n",n);
}
