// SPDX-License-Identifier: GPL-3.0-or-later
// One synthetic driver, two real sessions over a socket-free message queue.
#include "../../net/driver_match.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>

namespace {
using namespace mu_net;
using Match = s4net::DriverMatch;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %d %s\n",__LINE__,#x); std::exit(1); } } while (0)
struct Wire final : Link {
    struct Packet { uint8_t channel; std::vector<uint8_t> data; };
    std::deque<Packet> queue;
    Wire* other = nullptr;
    bool connected() const override { return true; }
    bool send(uint8_t channel, const uint8_t* data, size_t size, bool) override {
        other->queue.push_back({channel, {data,data+size}});
        return true;
    }
    void poll(uint64_t, const Receiver& receive) override {
        while (!queue.empty()) {
            auto msg = std::move(queue.front());
            queue.pop_front();
            receive(msg.channel,msg.data.data(),msg.data.size());
        }
    }
};

constexpr int end = 8;
static_assert(s4net::horizon == end-1);
constexpr uint64_t origin = 3000;
struct State {
    uint64_t tick = origin;
    unsigned score = 100;
    driver::Hashes hashes() const { return {score,tick,score+tick,score*3u}; }
};
State guest;
std::array<State,end> saved;
int restores, steps, captures;
bool paired;
struct Bridge {
    struct Scan {
        struct Range { uint32_t at, bytes; };
        uint64_t carried() const { return 0; }
    } screen;
    using Moment = State;
    bool fail = false, broken = false;
    int moments = 0, rollbacks = 0;
    const Scan& scan() const { return screen; }
    const char* stream_error() const { return broken ? "test" : nullptr; }
    const char* render_error() const { return nullptr; }
    Moment moment() { CHECK(moments == captures); ++moments; return guest; }
    void back_to(const Moment&) { CHECK(false); }
    void back_to(const Moment& m, const Scan::Range* ranges, size_t count) {
        CHECK(count == 1 && ranges[0].at == ppc::MEM1_BASE && ranges[0].bytes == 4096);
        CHECK(m.tick == origin && m.tick == guest.tick && m.score == guest.score);
        CHECK(steps == 7 && restores == 1);
        ++rollbacks;
        broken = fail;
    }
};
os::Pad sample(int slot,int n) {
    os::Pad p{slot ? os::PadKind::Pro : os::PadKind::GameCube};
    p.buttons = (n+slot)%2 ? os::PAD_A : os::PAD_B;
    return p;
}
unsigned value(const os::Pad& a,const os::Pad& b) {
    return unsigned(a.buttons==os::PAD_A) + 2u*unsigned(b.buttons==os::PAD_B);
}
}
namespace sound {
void (*sink)(Device,const int16_t*) = nullptr;
}
namespace driver {
uint64_t frame() { return guest.tick; }
Hashes hashes() { return guest.hashes(); }
uint32_t pictures() { return uint32_t(frame()/2); }
void capture() {
    // Seven original checkpoints plus the forward step. No intermediate
    // recaptures when all seven inputs have just become authoritative.
    CHECK(frame() == origin + unsigned(captures - (paired && restores ? 6 : 0)));
    saved.at(size_t(frame()-origin)) = guest;
    ++captures;
}
bool restore(uint64_t n) {
    CHECK(n == origin && frame() == origin+7 && saved[0].tick == n);
    guest = saved[0];
    ++restores;
    return true;
}
bool restore(uint64_t n, RestoredRange emit, void* user) {
    CHECK(paired && emit);
    emit(user, ppc::MEM1_BASE, 4096);
    return restore(n);
}
Step step(const Pads& pads) {
    ++steps;
    ++guest.tick;
    guest.score += value(pads.player[0],pads.player[1]);
    int16_t block[sound::PAIRS*2]{int16_t(guest.score)};
    sound::sink(sound::TV,block);
    return Step::Done;
}
}

namespace {
void run(int seat,GameplayProfile profile,bool mismatch=false,bool graphics=false,bool fail=false) {
    paired = graphics;
    Wire wires[2];
    RollbackSession sessions[2];
    SessionDescriptor desc;
    desc.build_id = std::string(kPadSchema)+"checkpoint";
    desc.players[0].present = desc.players[1].present = true;
    desc.content_hash[0] = desc.match_id[0] = 1;
    desc.profile = profile;
    SessionOptions opts;
    opts.pump_thread = opts.time_sync = false;
    opts.max_games = 2;
    SessionCallbacks cb;
    cb.now_us = [] { return uint64_t(1000); };
    for (int i : {0,1}) {
        wires[i].other = &wires[1-i];
        Bytes32 seed{};
        CHECK(random_bytes(seed.data(),seed.size()));
        auto id = identity_from_seed(seed);
        sessions[i].set_identity(id);
        id.wipe();
        sessions[i].configure(cb,opts);
        CHECK(sessions[i].start(desc,i,wires[i]));
    }
    auto pump = [&] { for(int i=0;i<12;++i) for(auto& s : sessions) s.tick(); };
    pump();
    for (uint32_t game : {1u,2u}) {
        auto& local = sessions[seat];
        auto& remote = sessions[1-seat];
        guest = {};
        saved = {};
        steps = captures = restores = 0;
        const Match::TrialCheckpoint pin{digest(remote.descriptor()),game,origin,
                                          uint32_t(origin/2),State{}.hashes()};
        Bridge bridge;
        bridge.fail = fail;
        host::GraphicsRestore pair(bridge);
        auto m = std::make_unique<Match>(local,seat);
        CHECK(!m->bind_graphics(pair));
        CHECK(!m->start());
        auto reject = [&](auto bad) {
            CHECK(!m->start_trial(bad) && !sound::sink && !m->can_sample());
            CHECK(!steps && !captures && !restores && !m->local() && !m->confirmed());
        };
        auto bad = pin;
        bad.descriptor[0] ^= 1; reject(bad);
        bad = pin; ++bad.game; reject(bad);
        bad = pin; ++bad.frame; reject(bad);
        bad = pin; ++bad.pictures; reject(bad);
        for (auto member : {&driver::Hashes::memory,&driver::Hashes::threads,
                           &driver::Hashes::drawn,&driver::Hashes::heard}) {
            bad = pin; ++(bad.hashes.*member); reject(bad);
        }
        for (uint64_t n : {uint64_t(0),uint64_t(UINT64_MAX)}) {
            guest.tick = n;
            bad = pin; bad.frame = n; bad.pictures = driver::pictures();
            bad.hashes = driver::hashes(); reject(bad);
        }
        guest = {};
        CHECK(m->start_trial(pin) && !m->start_trial(pin));
        if (paired) CHECK(m->bind_graphics(pair) && !m->bind_graphics(pair));
        int shown=0, audio=0, callbacks=0;
        const bool legacy = profile==GameplayProfile::Legacy;
        // Direct input oracle: both slots score on odd ticks, neither on even.
        auto oracle = [](int n) { return State{origin+unsigned(n),100u+3u*((unsigned(n)+1)/2)}; };
        auto observe = [&](const s4net::Completed& f) {
            CHECK(f.number == ++shown && f.hashes == oracle(shown).hashes());
            for (int slot : {0,1}) {
                host::pad_wire::Bytes got{}, want{};
                CHECK(host::pad_wire::pack(sample(slot,shown),want));
                CHECK(host::pad_wire::pack(f.pads.player[slot],got) && got==want);
            }
            CHECK(f.pictures == oracle(shown).tick/2);
            CHECK(f.actions == (legacy && shown%2 ? 3u : 0u));
        };
        auto play = [&](sound::Device d,const int16_t* samples) {
            CHECK(d==sound::TV && unsigned(samples[0])==oracle(++audio).score);
        };
        auto actions = [&](int,gameplay::Controls& c) {
            ++callbacks;
            return value(c.buttons[0].live(),c.buttons[1].live());
        };
        for (int n=1;n<end;++n) {
            const auto pad=sample(seat,n);
            CHECK(m->advance(&pad,observe,play,actions));
            CHECK(!shown && !audio && !m->confirmed());
        }
        CHECK(guest.score != oracle(7).score);
        CHECK(!m->bind_graphics(pair));
        InputTransport transport;
        for (int n=1;n<=end;++n) {
            host::pad_wire::Bytes bytes{};
            CHECK(host::pad_wire::pack(sample(1-seat,n),bytes));
            CHECK(remote.driver_exchange(n,bytes.data(),0,0,transport));
        }
        // A transient error at frame four must survive a matching endpoint,
        // even when both checks arrive before the local confirmation drain.
        const auto middle = oracle(4);
        const s4net::Completed mid{4,uint32_t(middle.tick/2),middle.hashes(),0};
        const auto good = mid.check();
        const auto sent = mismatch ? (good == 1 ? 2u : 1u) : good;
        // Reject incomplete batches, absent checks and a conflicting endpoint
        // without advancing the floor or poisoning the next valid submission.
        for (const auto& invalid : {std::vector<uint32_t>{sent},
                                    std::vector<uint32_t>{1,0,3,sent},
                                    std::vector<uint32_t>{1,2,3,sent ^ 2u}}) {
            CHECK(!remote.driver_exchange(end,nullptr,4,sent,transport,invalid));
        }
        CHECK(remote.driver_exchange(end,nullptr,4,sent,transport));
        CHECK(remote.driver_exchange(end,nullptr,4,sent,transport));
        const auto before = local.counters().checksums_compared;
        const auto pad=sample(seat,end);
        if (fail) {
            CHECK(!m->advance(&pad,observe,play,actions));
            CHECK(!m->can_sample() && !shown && !audio && !m->confirmed());
            CHECK(pair.needs_redraw() && bridge.rollbacks == 1 && captures == 7 && steps == 7);
            return;
        }
        CHECK(m->advance(&pad,observe,play,actions));
        CHECK(m->confirmed()==end && shown==end && audio==end && callbacks==(legacy?15:0));
        CHECK(steps==15 && captures==(paired?14:8) && restores==1 && driver::frame()==origin+end);
        CHECK(bridge.moments==(paired?14:0) && bridge.rollbacks==int(paired) && !pair.needs_redraw());
        if (paired) {
            for (int n=0;n<end;++n) CHECK(saved[n].hashes()==oracle(n).hashes());
        }
        CHECK(m->counts().captures == captures);
        CHECK(m->counts().largest==7 && m->counts().replayed==7);
        const auto final = oracle(end);
        const s4net::Completed expected{end,uint32_t(final.tick/2),final.hashes(),0};
        CHECK(remote.driver_exchange(end,nullptr,end,expected.check(),transport));
        if (mismatch) {
            CHECK(!m->advance(nullptr,observe,play,actions));
            CHECK(local.counters().desync && local.counters().checksum_mismatches==1);
            CHECK(steps==15 && shown==end && audio==end);
            return;
        }
        CHECK(m->advance(nullptr,observe,play,actions) && m->synced());
        CHECK(local.counters().checksums_compared == before + 2);
        CHECK(remote.driver_exchange(end,nullptr,end,expected.check(),transport));
        CHECK(transport.remote_checksum_frame()==end && transport.remote_checksum()==expected.check());
        CHECK(steps==15 && shown==end && audio==end && !remote.counters().desync);
        m.reset();
        CHECK(!sound::sink);
        if (game==2) break;
        pump();
        std::array<uint8_t,kGameEndPayloadSize> payload{};
        payload[4]=end; payload[8]=1; payload[13]=0xff; payload[14]=1;
        for (auto& s : sessions) s.on_game_end(payload.data(),payload.size());
        pump();
        for (auto& s : sessions) CHECK(s.next_game()==NextGame::Agreed && s.begin_next_game());
    }
}
}
int main() {
    for (int seat : {0,1}) for (auto p : {GameplayProfile::Legacy,GameplayProfile::Vanilla}) {
        run(seat,p,true);
        run(seat,p);
        run(seat,p,false,true);
        run(seat,p,false,true,true);
    }
    std::puts("PASS synthetic checkpoint 3000, both seats and profiles, 8 headless and 8 graphics corrections including rematches, 4 intermediate desyncs and 4 broken bridge restores detected");
}
