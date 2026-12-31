// SPDX-License-Identifier: GPL-3.0-or-later
// One synthetic driver, two real sessions over a socket-free message queue.
#include "../../net/driver_match.h"
#include "../../host/fighter_kinetics.h"
#include "../../host/fighter_landing.h"
#include <limits>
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
std::array<State,2*end> saved;
int restores, steps, captures;
bool paired;
enum class Fault { None, Restore, Hidden, Submit, Carry, Persistent, Divergence, Late, Detached,
                   ChangedDuringRead, MissingCallbacks, StaleLanding, UnannouncedReplacement, MigratedHandles };
struct Bridge;
Bridge* renderer;
struct Bridge {
    struct Scan {
        struct Range { uint32_t at, bytes; };
        uint64_t stale = 0;
        uint64_t carried() const { return stale; }
    } screen;
    using Moment = State;
    Fault fault{};
    bool hidden = false, broken = false, attached_now = true;
    bool attached() const { return attached_now; }
    bool hidden_replay(bool on) { hidden = on; return attached(); }
    int followed = 0, drawn = 0;
    void render() {
        if (hidden) ++followed;
        else ++drawn;
        if ((fault == Fault::Hidden && steps == 9) || (fault == Fault::Submit && steps == 15))
            broken = true;
        if (guest.tick == origin + 16 && (rollbacks == 2 || fault == Fault::Persistent))
            ++screen.stale;
        if (guest.tick == origin + 9 && rollbacks == 1 && fault == Fault::Late) ++screen.stale;
        if (fault == Fault::Divergence && rollbacks == 3 && guest.tick == origin + 8)
            ++guest.score;
    }
    int moments = 0, rollbacks = 0;
    const Scan& scan() const { return screen; }
    const char* stream_error() const { return broken ? "test" : nullptr; }
    const char* render_error() const { return nullptr; }
    Moment moment() { CHECK(moments == captures); ++moments; return guest; }
    void back_to(const Moment&) { CHECK(false); }
    void back_to(const Moment& m, const Scan::Range* ranges, size_t count) {
        CHECK(count == 1 && ranges[0].at == ppc::MEM1_BASE && ranges[0].bytes == 4096);
        CHECK(m.tick == guest.tick && m.score == guest.score);
        CHECK(restores == rollbacks+1);
        ++rollbacks;
        broken = fault == Fault::Restore;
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
    CHECK(frame() < origin + saved.size());
    saved.at(size_t(frame()-origin)) = guest;
    ++captures;
}
bool restore(uint64_t n) {
    CHECK((restores==0 && n==origin && frame()==origin+7) ||
          (restores==1 && n==origin+7 && frame()==origin+9) ||
          (restores==1 && n==origin+8 && frame()==origin+15) ||
          (restores==2 && n==origin+7 && frame()==origin+16));
    guest = saved.at(n-origin);
    CHECK(guest.tick == n);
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
    if (paired) renderer->render();
    int16_t block[sound::PAIRS*2]{int16_t(guest.score)};
    sound::sink(sound::TV,block);
    return Step::Done;
}
}

namespace {
void check_aerial_decisions() {
    using namespace gameplay;
    const host::FighterKey key{{0,11},0};
    for (unsigned side=0; side<5; ++side) {
        host::FighterCallback cb{key,{}};
        cb.event.present=true;
        const host::AerialDecision landing{key,7,
            {AirRoute::Common,0x34,0x18,0x68+side,0x6d+side,true,true}};
        const host::AerialCommit commit{key,7,0x34,0x18,0x18,0x18,0x18};
        for (auto field : {&host::AerialCommit::before, &host::AerialCommit::source,
                           &host::AerialCommit::returned, &host::AerialCommit::stored,
                           &host::AerialCommit::readback}) {
            auto bad=commit;
            (bad.*field).reset();
            CHECK(!bind_aerial_entry(cb,7,landing,bad) && !cb.event.landing);
            bad.*field=*(commit.*field)+0x10000u;
            CHECK(!bind_aerial_entry(cb,7,landing,bad) && !cb.event.landing);
        }
        // A later write in the same tick belongs to a different edge.
        const host::AerialCommit later{key,7,0x18,0x16,0x16,0x16,0x16,0x16};
        CHECK(!bind_aerial_entry(cb,7,landing,later) && !cb.event.landing);
        auto bad=commit;
        bad.sender=0;
        CHECK(!bind_aerial_entry(cb,7,landing,bad) && !cb.event.landing);
        auto wide=landing;
        wide.edge.to=0x10018;
        const host::AerialCommit truncated{key,7,0x34,0x10018,0x10018,0x10018,0x10018};
        CHECK(!bind_aerial_entry(cb,7,wide,truncated) && !cb.event.landing);
        for (int fault=0; fault<8; ++fault) {
            auto observed=landing;
            auto& e=observed.edge;
            switch (fault) {
            case 0: e.to=0x16; e.flag_at_decision=false; break;
            case 1: e.flag_at_decision=false; break;
            case 2: e.grounded=false; break;
            case 3: e.from=e.to; break;
            case 4: ++e.landing_motion; break;
            case 5: e.route=AirRoute::Unknown; break;
            case 6: e.to=0xe; break;
            case 7: e.route=AirRoute::PelletSequence; break;
            }
            const host::AerialCommit ordinary{key,7,e.from,e.to,e.to,e.to,e.to,e.to};
            CHECK(bind_aerial_entry(cb,7,observed,ordinary) && !cb.event.landing);
        }
        for (int fault=0; fault<4; ++fault) {
            auto stale=landing;
            switch (fault) {
            case 0: ++stale.frame; break;
            case 1: ++stale.owner.handle; break;
            case 2: ++stale.owner.fighter.kind; break;
            case 3: ++stale.owner.fighter.entry; break;
            }
            auto stale_write=commit;
            stale_write.owner=stale.owner;
            stale_write.frame=stale.frame;
            CHECK(!bind_aerial_entry(cb,7,stale,commit) && !cb.event.landing);
            CHECK(!bind_aerial_entry(cb,7,landing,stale_write) && !cb.event.landing);
        }
        cb.event.present=false;
        CHECK(!bind_aerial_entry(cb,7,landing) && !cb.event.landing);
        cb.event.present=true;
        cb.event.new_stock=true;
        CHECK(!bind_aerial_entry(cb,7,landing) && !cb.event.landing);
        cb.event.new_stock=false;
        CHECK(bind_aerial_entry(cb,7,landing,commit) && cb.event.landing==static_cast<Aerial>(side));
        auto conflicting=landing;
        conflicting.edge.flag_at_decision=false;
        CHECK(!bind_aerial_entry(cb,7,conflicting) && cb.event.landing==static_cast<Aerial>(side));
    }
}

void check_aerial_contact() {
    const host::FighterKey key{{0,11},0};
    // Ground contact and aerial lag are separate observations. Unknown
    // routes on either landing must leave the actual lag to the guest.
    for (const unsigned to : {0x16u,0x18u,0xeu}) for (bool grounded : {false,true}) {
        host::FighterCallback cb{key,{}};
        cb.event.present=true;
        cb.event.fall={{-1.f,2,true}};
        cb.event.drift_limit=1.f;
        const host::AerialDecision observed{key,7,
            {gameplay::AirRoute::Unknown,0x34,to,0x68,0x6d,grounded,false}};
        const host::AerialCommit commit{key,7,0x34,to,to,to,to};
        auto stale=commit;
        stale.readback.reset();
        CHECK(!bind_aerial_entry(cb,7,observed,stale));
        CHECK(cb.event.fall && cb.event.fall->fast && cb.event.drift_limit==1.f);
        CHECK(bind_aerial_entry(cb,7,observed,commit) && !cb.event.landing);
        const bool contact=grounded && to!=0xe;
        CHECK(cb.event.fall.has_value()==!contact && cb.event.drift_limit.has_value()==!contact);
    }
}

void check_kinetics() {
    host::FighterCallback cb{{{0,11},0},{}};
    cb.event.present=true;
    cb.event.fall={{-1,2,true}};
    cb.event.velocity={7,-9};
    host::KineticSample s{cb.key,5,false,0x87};
    s.component[7]={16777216.f,-16777216.f};
    s.component[2]={-16777216.f,16777216.f};
    s.component[1]={.375f,-.25f};
    s.component[0]={10,1}; // external movement
    s.component[3]={std::numeric_limits<float>::infinity(),0}; // disabled
    CHECK(s.sum(s.enabled) && s.sum(s.enabled)->x==10.375f);
    CHECK(bind_self_motion(cb,5,s,0x86));
    auto intact=[&]{
        return cb.event.speed==.375f && cb.event.fall->vertical==-.25f &&
            cb.event.fall->tilt_age==2 && cb.event.fall->fast &&
            cb.event.velocity.x==7 && cb.event.velocity.y==-9;
    };
    CHECK(intact());
    CHECK(!bind_self_motion(cb,5,s,std::nullopt) && intact());
    CHECK(!bind_self_motion(cb,0,{},0));
    auto other=s;
    other.owner.fighter.entry=1;
    CHECK(!bind_self_motion(cb,5,other,1) && intact());
    for (unsigned mask=0; mask<256; ++mask) {
        host::KineticSample all{cb.key,5,false,255};
        for (unsigned i=0; i<8; ++i) all.component[i]={float(1u<<i),-float(1u<<i)};
        const auto v=all.sum(uint8_t(mask));
        CHECK(v && v->x==float(mask) && v->y==-float(mask));
    }
    CHECK(!bind_self_motion(cb,4,s,1) && !bind_self_motion(cb,5,s,8));
    s.owner.handle=1;
    CHECK(!bind_self_motion(cb,5,s,1));
    s.owner=cb.key;
    s.enabled|=8;
    CHECK(!bind_self_motion(cb,5,s,8));
    s.component[3].y=s.component[2].y=std::numeric_limits<float>::max();
    s.component[3].x=1;
    CHECK(!bind_self_motion(cb,5,s,12) && intact());
    s.suppressed=true;
    CHECK(!bind_self_motion(cb,5,s,0) && intact());
    s.enabled=0;
    CHECK(bind_self_motion(cb,5,s,0) && cb.event.speed==0 && cb.event.fall->vertical==0);
    cb.event.fall.reset();
    CHECK(bind_self_motion(cb,5,s,0) && !cb.event.fall);
    cb.event.present=false;
    CHECK(!bind_self_motion(cb,5,s,0));
}

void check_owner_tables() {
    using namespace host;
    FighterSeats seats{{{7,0},{0,0}}};
    std::optional<FighterEntry> rows[2] = {FighterEntry{0,0}, FighterEntry{7,0x10001}};
    FighterOwners actors{};
    unsigned entries=0,lookups=0;
    auto resolve=[&] {
        entries=lookups=0;
        return resolve_fighter_owners(seats,[&](uint32_t entry) {
            ++entries;
            CHECK(entry==0 || entry==7);
            return rows[entry==7];
        },[&](uint32_t handle) {
            ++lookups;
            CHECK(handle==0 || handle==0x10001);
            return actors[handle!=0];
        });
    };
    // The registry is in the opposite order to player seats. Include all
    // mirrors and both zero and nonzero handles, even for fighter kind zero.
    for (unsigned a=0;a<58;++a) for (unsigned b=0;b<58;++b) {
        seats[0].kind=a;
        seats[1].kind=b;
        actors={FighterKey{seats[1],0},FighterKey{seats[0],0x10001}};
        const auto found=resolve();
        CHECK(found && entries==2 && lookups==2);
        CHECK((*found)[0]==actors[1] && (*found)[1]==actors[0]);
    }
    const auto saved=actors;
    // Two consecutive live owners in the same seat. A reset on the wrong
    // callback cannot authorize a replacement, even in a same-kind match.
    for (size_t i : {0,1}) {
        auto prior=resolve();
        CHECK(prior);
        auto next=*prior;
        ++next[i]->handle;
        FighterCallbacks rows{};
        for (size_t j : {0,1}) rows[1-j].emplace(*next[j],gameplay::FighterEvents{}).event.present=true;
        CHECK(!bind_fighters(seats,next,rows,*prior));
        rows[i]->event.new_stock=true;
        CHECK(!bind_fighters(seats,next,rows,*prior));
        rows[i]->event.new_stock=false;
        rows[1-i]->event.new_stock=true;
        CHECK(bind_fighters(seats,next,rows,*prior));
        // A simultaneous KO can remove the other actor, but its old handle
        // cannot name this player on the very next tick, even for a mirror.
        auto single=next;
        single[1-i].reset();
        auto only=rows;
        only[i].reset();
        CHECK(bind_fighters(seats,single,only,*prior));
        single[i]->handle=(*prior)[1-i]->handle;
        only[1-i]->key=*single[i];
        CHECK(!bind_fighters(seats,single,only,*prior));
        // Reusing a slot with a distinct generation does name a new actor.
        single[i]->handle+=0x20000u;
        only[1-i]->key=*single[i];
        CHECK(bind_fighters(seats,single,only,*prior));
        auto corrupt=*prior;
        corrupt[i]->fighter.entry=seats[1-i].entry;
        CHECK(!bind_fighters(seats,single,only,corrupt));
        corrupt=*prior;
        corrupt[i]->handle=corrupt[1-i]->handle;
        CHECK(!bind_fighters(seats,single,only,corrupt));
        rows[1-i]->event.new_stock=false;
        (*prior)[i].reset();
        CHECK(bind_fighters(seats,next,rows,*prior));
    }
    ++actors[1]->handle; // same table slot with a different generation
    CHECK(!resolve());
    actors=saved;
    actors[1]->fighter.entry=0;
    CHECK(!resolve());
    actors=saved;
    actors[0]->fighter.kind=0;
    CHECK(!resolve());
    actors=saved;
    actors[0].reset();
    CHECK(!resolve()); // entry still points at an unavailable actor
    rows[0].reset();
    CHECK(!resolve()); // no entry read
    rows[0]=FighterEntry{};
    CHECK(!resolve());
    rows[0]=FighterEntry{7,std::nullopt};
    CHECK(!resolve()); // another entry's stock gap
    rows[0]=FighterEntry{0,std::nullopt};
    const auto gap=resolve();
    CHECK(gap && lookups==1 && (*gap)[0]==actors[1] && !(*gap)[1]);
    rows[1]->handle.reset();
    CHECK(resolve()==FighterOwners{} && lookups==0);
    seats[1].entry=7;
    CHECK(!resolve() && entries==0);
    seats[1].entry=8;
    CHECK(!resolve() && entries==0);
    seats[1].entry=0;
    seats[1].kind=58;
    CHECK(!resolve() && entries==0);
    std::puts("PASS synthetic owner resolution for 3364 ordered fighter pairs, generation checks and stock gaps");
}

void run(int seat,GameplayProfile profile,bool mismatch=false,bool graphics=false,Fault fault=Fault::None,
         bool events=false, bool keyed=false, bool recycled=false) {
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
        bridge.fault = fault;
        renderer = &bridge;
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
        if (paired) {
            bridge.attached_now = false;
            CHECK(!m->bind_graphics(pair));
            bridge.attached_now = true;
            CHECK(m->bind_graphics(pair) && !m->bind_graphics(pair));
            s4net::DriverPeer other(seat, origin);
            CHECK(!other.bind_graphics(pair));
        }
        int shown=0, audio=0, callbacks=0, reads=0, resolutions=0;
        // Same-kind match. Handles change on respawn and revert on restore.
        const host::FighterSeats seats{{{6,0},{2,0}}};
        auto owners = [&](int n) {
            const bool changed = fault==Fault::UnannouncedReplacement && restores && n>=2;
            host::FighterOwners keys{host::FighterKey{seats[0], n<10 && !changed ? 0u : 8u},
                                     host::FighterKey{seats[1], 2u}};
            if (fault==Fault::MigratedHandles && restores && n==2)
                std::swap(keys[0]->handle,keys[1]->handle);
            return keys;
        };
        gameplay::RuntimeAdapter actor;
        host::LandingFeedback feedback(actor,*m);
        if (events) {
            gameplay::MatchSetup cfg{};
            cfg.rules.air_dodge_speed=3;
            for (int slot : {0,1}) {
                cfg.players[slot].flick=.7f;
                cfg.players[slot].stats.landingairn_lag=20.f;
                cfg.players[slot].stats.landingairf_lag=16.f;
                auto& stats=cfg.players[slot].stats;
                stats.gravity=.1f;
                stats.terminal_velocity=2.f;
                stats.fast_fall_velocity=3.f;
                stats.air_drift_max=1.f;
                stats.air_drift_stick_mul=stats.aerial_drift_base=stats.aerial_friction=.05f;
            }
            CHECK(actor.start(local.descriptor(),cfg));
        }
        const bool legacy = profile==GameplayProfile::Legacy;
        // Direct input oracle: both slots score on odd ticks, neither on even.
        auto oracle = [](int n) { return State{origin+unsigned(n),100u+3u*((unsigned(n)+1)/2)}; };
        auto observe = [&](const s4net::Completed& f) {
            if (events) CHECK(feedback.take(f.number) && !feedback.take(f.number));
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
        int marks = 0;
        auto advance = [&](const os::Pad* pad) {
            if (!events) return m->advance(pad,observe,play,actions);
            auto read = [&](int n, const driver::Pads&) {
                ++reads;
                gameplay::Events input{};
                for (auto& e : input) {
                    e.present=true;
                    if (!keyed && n==8) e.landing=gameplay::Aerial::Neutral;
                }
                return input;
            };
            auto apply = [&](int n, const gameplay::Controls& c, const gameplay::Effects& effects, uint32_t& digest) {
                ++callbacks;
                CHECK(effects[0].landing_lag.has_value()==(n==8));
                // Accumulate both seats' bits exactly as on a single forward
                // tick, even inside a full-depth replay and carried redraw.
                CHECK(digest==0);
                digest |= value(c.buttons[0].live(),c.buttons[1].live());
                return true;
            };
            const auto old_head = driver::frame();
            const auto replayed = m->counts().replayed;
            marks = 0;
            auto mark = [&](int phase) {
                CHECK(phase == marks && phase <= s4net::horizon + 1);
                // Before restore, immediately after restore, then the
                // seven corrected frames. The new step and any redraw
                // must not appear in this window.
                CHECK(driver::frame() == (phase == 0 ? old_head :
                      old_head - s4net::horizon + (phase - 1)));
                ++marks;
            };
            auto current = [&](int n) {
                CHECK(driver::frame()==origin+unsigned(n-1));
                auto keys=owners(n);
                if (recycled && steps==30) ++keys[0]->handle;
                if (fault==Fault::ChangedDuringRead && steps==7 && reads==8)
                    ++keys[0]->handle;
                return keys;
            };
            auto entry_at = [&](int n, uint32_t entry) {
                if (entry==6) ++resolutions;
                auto row=current(n)[entry==2];
                return host::FighterEntry{row->fighter.entry,row->handle};
            };
            auto actor_at = [&](int n, uint32_t handle) {
                auto keys=current(n);
                return keys[keys[0]->handle!=handle];
            };
            auto collect = [&](int n, const driver::Pads& input) -> std::optional<host::FighterCallbacks> {
                auto e=read(n,input);
                if (fault==Fault::MissingCallbacks && steps==7) return {};
                e[0].new_stock=n==10;
                if (fault==Fault::MigratedHandles && restores && n==2)
                    e[0].new_stock=e[1].new_stock=true;
                host::FighterCallbacks rows{};
                auto keys=owners(n);
                for (int i : {0,1}) {
                    auto& cb=rows[i^(reads&1)].emplace(*keys[i],e[i]);
                    // This fixture revises seat 1's ordinary landing on
                    // replay. Seat 0's landing is also carried on redraw.
                    const bool stale=fault==Fault::StaleLanding && steps==7 && i==0;
                    if (stale || (i==1 && n==7) || (i==0 && n==8)) {
                        // The scripted resolver uses rewound guest state,
                        // independent of the number of simulation passes.
                        const bool lagged=i==0 || guest.score==oracle(n-1).score;
                        host::AerialDecision observed{*keys[i],n,
                            {gameplay::AirRoute::Common,0x34,lagged ? 0x18u : 0x16u,
                             0x68u+unsigned(i),0x6du+unsigned(i),true,lagged}};
                        if (stale) ++observed.owner.handle;
                        const auto to=observed.edge.to;
                        const host::AerialCommit commit{*keys[i],n,0x34,to,to,to,to,to};
                        // An earlier airborne sample must not reapply gravity
                        // or drift on contact, even on an ordinary landing.
                        cb.event.fall={{-1.f,0,true}};
                        cb.event.drift_limit=1.f;
                        if (!bind_aerial_entry(cb,n,observed,commit)) return {};
                    }
                    host::KineticSample sample{*keys[i],n,false,3};
                    // Re-sample the current simulation pass, even when a
                    // correction has the same frame and fighter identity.
                    const float speed=(i ? -1.f : 1.f)*(n+(input.player[i].buttons ? .5f : .25f));
                    sample.component[0]={speed,0};
                    sample.component[1]={8,0};
                    CHECK(bind_self_motion(cb,n,sample,1) && cb.event.speed==speed);
                }
                return rows;
            };
            auto write = [&](int n, const gameplay::Controls& c, const host::FighterOwners& keys,
                             const gameplay::Effects& effects, uint32_t& digest) {
                CHECK(keys==owners(n));
                for (const auto& fx : effects) CHECK(!fx.fall && !fx.drift_acceleration);
                CHECK(effects[1].landing_lag.has_value()==(n==7 && restores>0));
                if (n==7 && restores>0) CHECK(*effects[1].landing_lag==8.f);
                if (n==8) CHECK(effects[0].landing_lag==10.f);
                return apply(n,c,effects,digest);
            };
            bool ok;
            if (keyed) {
                auto wrong=seats;
                if (callbacks) {
                    std::swap(wrong[0],wrong[1]);
                    CHECK(!m->advance_with_events(pad,observe,play,feedback,read,apply,mark));
                    CHECK(!m->advance(pad,observe,play,actions));
                } else wrong[0].kind=58;
                const host::FighterBinding invalid{wrong,entry_at,actor_at,collect,write};
                CHECK(!invalid.advance(*m,pad,observe,play,feedback,mark));
                const host::FighterBinding binding{seats,entry_at,actor_at,collect,write};
                ok=binding.advance(*m,pad,observe,play,feedback,mark);
                if (ok) CHECK(resolutions==callbacks+reads);
            } else ok=m->advance_with_events(pad,observe,play,feedback,read,apply,mark);
            if (ok) CHECK(marks == (m->counts().replayed - replayed == s4net::horizon
                                     ? s4net::horizon + 2 : 0));
            return ok;
        };
        for (int n=1;n<end;++n) {
            const auto pad=sample(seat,n);
            CHECK(advance(&pad));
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
        if (fault==Fault::UnannouncedReplacement || fault==Fault::MigratedHandles) {
            // Both tables and the callbacks agree on the new identities.
            // Only comparing against the corrected predecessor exposes
            // unannounced replacement or a swap masquerading as respawns.
            CHECK(!advance(&pad));
            CHECK(!m->can_sample() && !shown && !audio && !m->confirmed());
            CHECK(restores==1 && steps==8 && callbacks==8 && reads==9);
            CHECK(resolutions==18 && actor.frame()==1);
            return;
        }
        if (fault==Fault::ChangedDuringRead || fault==Fault::MissingCallbacks || fault==Fault::StaleLanding) {
            // On the first corrected frame the original keys still match
            // the returned callbacks. Only a fresh lookup detects recycling.
            const auto before_read=actor.picture();
            CHECK(!advance(&pad));
            CHECK(!m->can_sample() && !shown && !audio && !m->confirmed());
            CHECK(restores==1 && steps==7 && callbacks==7 && reads==8);
            CHECK(resolutions==(fault==Fault::ChangedDuringRead ? 16 : 15));
            CHECK(actor.frame()==7 && actor.picture().id==before_read.id);
            return;
        }
        if (fault==Fault::Restore || fault==Fault::Hidden || fault==Fault::Submit) {
            CHECK(!advance(&pad));
            if (events) CHECK(marks == (fault==Fault::Restore ? 1 : fault==Fault::Hidden ? 3 : 9));
            CHECK(!m->can_sample() && !shown && !audio && !m->confirmed());
            CHECK(pair.needs_redraw() && bridge.rollbacks == 1 && !bridge.hidden);
            CHECK(steps == (fault==Fault::Restore ? 7 : fault==Fault::Hidden ? 9 : 15));
            return;
        }
        CHECK(advance(&pad));
        if (events) CHECK(marks == 9);
        CHECK(m->confirmed()==end && shown==end && audio==end && callbacks==(legacy?15:0));
        CHECK(steps==15 && captures==8 && restores==1 && driver::frame()==origin+end);
        CHECK(bridge.moments==(paired?8:0) && bridge.rollbacks==int(paired) && !pair.needs_redraw());
        if (paired) {
            CHECK(saved[7].hashes()==oracle(7).hashes() && bridge.drawn==8);
            CHECK(bridge.followed==7 && !bridge.hidden && m->counts().followed==7);
        }
        CHECK(m->counts().captures == captures);
        CHECK(m->counts().largest==7 && m->counts().replayed==7);
        const auto final = oracle(end);
        const s4net::Completed expected{end,uint32_t(final.tick/2),final.hashes(),0};
        CHECK(remote.driver_exchange(end,nullptr,end,expected.check(),transport));
        if (mismatch) {
            CHECK(!advance(nullptr));
            CHECK(local.counters().desync && local.counters().checksum_mismatches==1);
            CHECK(steps==15 && shown==end && audio==end);
            return;
        }
        CHECK(advance(nullptr) && m->synced());
        CHECK(local.counters().checksums_compared == before + 2);
        CHECK(remote.driver_exchange(end,nullptr,end,expected.check(),transport));
        CHECK(transport.remote_checksum_frame()==end && transport.remote_checksum()==expected.check());
        CHECK(steps==15 && shown==end && audio==end && !remote.counters().desync);
        if (fault==Fault::Detached) {
            bridge.attached_now=false;
            CHECK(!advance(nullptr) && !m->can_sample() && steps==15 && shown==8 && audio==8);
            return;
        }
        if (fault==Fault::Late) {
            auto next=sample(seat,9);
            CHECK(advance(&next) && m->counts().redrawn==2 && steps==18);
            CHECK(!pair.needs_redraw() && shown==8 && audio==8 && m->confirmed()==8);
            return;
        }
        if (fault!=Fault::None) {
            // The next seven-frame correction needs frame eight, whose
            // audio and observer have already been released. Fill both rings.
            for (int n=9;n<16;++n) {
                auto next=sample(seat,n);
                CHECK(advance(&next));
                CHECK(shown==8 && audio==8);
            }
            for (int n=9;n<=16;++n) {
                host::pad_wire::Bytes bytes{};
                CHECK(host::pad_wire::pack(sample(1-seat,n),bytes));
                CHECK(remote.driver_exchange(n,bytes.data(),end,expected.check(),transport));
            }
            auto last=sample(seat,16);
            const bool ok=advance(&last);
            CHECK(restores==3 && !bridge.hidden && bridge.followed==14);
            if (recycled) {
                CHECK(!ok && !m->can_sample() && reads==30 && callbacks==30 && resolutions==61);
                CHECK(shown==8 && audio==8 && m->confirmed()==8 && steps==30);
                return;
            }
            if (fault==Fault::Carry) {
                CHECK(ok && shown==16 && audio==16 && m->confirmed()==16);
                if (events) CHECK(marks == 9);
                CHECK(steps==39 && m->counts().redrawn==9 && !pair.needs_redraw());
                if (events) CHECK(reads==30 && callbacks==39);
                CHECK(guest.hashes()==oracle(16).hashes() && saved[15].hashes()==oracle(15).hashes());
            } else {
                CHECK(!ok && !m->can_sample() && shown==8 && audio==8 && m->confirmed()==8);
                CHECK(steps==(fault==Fault::Persistent ? 39 : 31));
            }
            return;
        }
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
    check_aerial_decisions();
    check_aerial_contact();
    check_kinetics();
    check_owner_tables();
    for (int seat : {0,1}) for (auto p : {GameplayProfile::Legacy,GameplayProfile::Vanilla}) {
        run(seat,p,true);
        run(seat,p);
        run(seat,p,false,true);
        for (auto fault : {Fault::Restore,Fault::Hidden,Fault::Submit,Fault::Carry,
                           Fault::Persistent,Fault::Divergence,Fault::Late,Fault::Detached})
            run(seat,p,false,true,fault);
        if (p==GameplayProfile::Legacy)
            for (auto fault : {Fault::Restore,Fault::Hidden,Fault::Submit,Fault::Carry})
                run(seat,p,false,true,fault,true);
        if (p==GameplayProfile::Legacy) {
            run(seat,p,false,false,Fault::None,true,true);
            run(seat,p,false,false,Fault::ChangedDuringRead,true,true);
            run(seat,p,false,false,Fault::MissingCallbacks,true,true);
            run(seat,p,false,false,Fault::StaleLanding,true,true);
            run(seat,p,false,false,Fault::UnannouncedReplacement,true,true);
            run(seat,p,false,false,Fault::MigratedHandles,true,true);
            run(seat,p,false,true,Fault::Carry,true,true);
            run(seat,p,false,true,Fault::Carry,true,true,true);
        }
    }
    std::puts("PASS synthetic checkpoint 3000, both seats and profiles, rematches, hidden draws, carried predecessor, desync and failure quarantine");
}
