// SPDX-License-Identifier: GPL-3.0-or-later
// Compare divergent input histories after one verified checkpoint.
// A draw difference is not proof of a hit. No timing or release approval.
#include "../../runtime/driver/script.h"
#include <array>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <vector>

namespace {
using driver::Pads;
static_assert(driver::PLAYERS == 2);
struct Row {
    driver::Hashes h;
    uint32_t swaps;
    bool operator==(const Row&) const = default;
};
Row sample() { return {driver::hashes(), driver::pictures()}; }
struct Route {
    std::vector<Pads> pads;
    std::vector<Row> rows;
};

bool numeric(std::string_view text, unsigned& n) {
    const auto end = text.data() + text.size();
    auto r = std::from_chars(text.data(),end,n);
    return r.ec == std::errc{} && r.ptr == end;
}
bool same(const Pads& x, const Pads& y) {
    for (int i=0;i<driver::PLAYERS;++i) {
        const auto &a=x.player[i], &b=y.player[i];
        if (a.kind!=b.kind || a.buttons!=b.buttons || a.left_x!=b.left_x ||
            a.left_y!=b.left_y || a.right_x!=b.right_x || a.right_y!=b.right_y ||
            a.left_trigger!=b.left_trigger || a.right_trigger!=b.right_trigger) return false;
    }
    return true;
}

int fail(const char* reason, unsigned variant=0, unsigned tick=0) {
    std::fprintf(stderr,"branch diagnostic failed: %s route=%u frame=%u\n",reason,variant,tick);
    return 1;
}
bool read(const char* name, unsigned end, Route& route) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(name,ec) || ec ||
        std::filesystem::file_size(name,ec)>4*1024*1024 || ec) return false;
    driver::Script script;
    std::string error;
    if (!script.read(name,error)) return false;
    // Compare resolved histories, not file bytes or script IDs. Last write
    // wins within a tick. Trailing changes beyond the cutoff do not count.
    Pads current{};
    size_t pos=0;
    route.pads.reserve(end);
    for (unsigned tick=0;tick<end;++tick) {
        while (pos<script.changes.size() && script.changes[pos].frame==tick) {
            const auto& k=script.changes[pos++];
            current.player[k.player]=k.pad;
        }
        for (const auto& pad:current.player) if (pad.kind==os::PadKind::None) return false;
        route.pads.push_back(current);
    }
    return true;
}

struct Delta {
    int first=-1;
    unsigned count=0;
    void record(unsigned tick,bool difference) {
        if (difference && !count++) first=int(tick);
    }
};
void compare(const Route& a, const Route& b, unsigned start, unsigned end, unsigned i, unsigned j) {
    constexpr std::array names={"pads","state","output","memory","threads","drawn","heard","swaps"};
    std::array<Delta,names.size()> d{};
    for (unsigned n=start;n<end;++n) {
        const auto &x=a.rows[n-start], &y=b.rows[n-start];
        bool mem=x.h.memory!=y.h.memory, threads=x.h.threads!=y.h.threads;
        bool drawn=x.h.drawn!=y.h.drawn, heard=x.h.heard!=y.h.heard, swaps=x.swaps!=y.swaps;
        const std::array fields={!same(a.pads[n],b.pads[n]),mem||threads,drawn||heard||swaps,
                                 mem,threads,drawn,heard,swaps};
        for (size_t k=0;k<fields.size();++k) d[k].record(n,fields[k]);
    }
    std::printf("{\"routes\":[%u,%u]",i,j);
    for (size_t k=0;k<names.size();++k)
        std::printf(",\"%s\":{\"first\":%d,\"count\":%u}",names[k],d[k].first,d[k].count);
    std::putchar('}');
}

bool advance(const Pads& pads, unsigned n) {
    return driver::step(pads)==driver::Step::Done && driver::frame()==n+1;
}
} // namespace

int main(int argc,char** argv) {
    unsigned start=0,end=0;
    if (argc<7 || argc>21 || !*argv[1] || !*argv[2] ||
        !numeric(argv[3],start) || !numeric(argv[4],end) || !start ||
        start>=end || end>65535 || end-start>3600) {
        std::fputs("compare_routes IMAGE GAME START END_EXCLUSIVE SCRIPT0 SCRIPT1 [up to 16 scripts total]\n",stderr);
        return 2;
    }
    const unsigned count=unsigned(argc-5);
    std::vector<Route> routes(count);
    // Reject invalid workloads before starting the expensive title.
    for (unsigned i=0;i<count;++i) {
        auto& r=routes[i];
        if (!read(argv[5+i],end,r)) return fail("invalid-script",i);
        for (unsigned n=0;i && n<start;++n)
            if (!same(r.pads[n],routes[0].pads[n])) return fail("different-prefix",i,n);
        for (unsigned j=0;j<i;++j) {
            unsigned n=start;
            while (n<end && same(r.pads[n],routes[j].pads[n])) ++n;
            if (n==end) return fail("duplicate-history",i,start);
        }
        r.rows.reserve(end-start);
    }
    os::Options options{};
    options.game=argv[2];
    if (!driver::start(argv[1],options) || driver::frame()!=0) return fail("boot");
    for (unsigned n=0;n<start;++n)
        if (!advance(routes[0].pads[n],n)) return fail("prefix",0,n);
    const Row origin=sample();
    driver::capture_window_start();
    if (driver::frame()!=start || sample()!=origin) return fail("capture",0,start);
    // First reference is uninterrupted. The reverse pass changes predecessor
    // order and always uses the same verified start, including the final reset.
    for (unsigned pass=0;pass<2;++pass) {
        for (unsigned k=0;k<count;++k) {
            const unsigned i=pass ? count-1-k : k;
            auto& r=routes[i];
            bool identical=true;
            for (unsigned n=start;n<end;++n) {
                if (!advance(r.pads[n],n)) return fail("step",i,n);
                const Row row=sample();
                if (pass) {
                    if (row!=r.rows[n-start]) return fail("repeat",i,n);
                } else {
                    identical=identical && same(r.pads[n],routes[0].pads[n]);
                    if (i && identical && row!=routes[0].rows[n-start]) return fail("early-divergence",i,n);
                    r.rows.push_back(row);
                }
            }
            if (!driver::restore(start) || driver::frame()!=start || sample()!=origin)
                return fail("restore",i,start);
        }
    }
    std::printf("{\"diagnostic_only\":true,\"gameplay_accepted\":false,\"start\":%u,\"end\":%u,"
                "\"routes\":%u,\"boots\":1,\"restores\":%u,\"repeat_rows\":%u,\"differences\":0,"
                "\"comparisons\":[",start,end,count,2*count,count*(end-start));
    bool comma=false;
    for (unsigned i=0;i<count;++i) for (unsigned j=i+1;j<count;++j) {
        if (comma) std::putchar(',');
        compare(routes[i],routes[j],start,end,i,j);
        comma=true;
    }
    std::puts("]}");
    return 0;
}
