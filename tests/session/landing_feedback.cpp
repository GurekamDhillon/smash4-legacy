// SPDX-License-Identifier: GPL-3.0-or-later
// Production pad transport, prediction, fighter adapter and confirmed feedback.
// Only the simulation clock and fighter events are synthetic. No devices or GPU.
#include "../../host/landing_feedback.h"
#include "../../game/presentation/options.h"
#include "../../net/driver_peer.h"
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using Bytes = host::pad_wire::Bytes;
using Packet = std::vector<uint8_t>;
uint64_t clock_frame;
unsigned checks;
void check(bool ok, int line) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr,"landing feedback failed at %d\n",line);
        std::exit(1);
    }
}
#define CHECK(...) check((__VA_ARGS__),__LINE__)
}

namespace driver {
uint64_t frame() { return clock_frame; }
void capture() {}
bool restore(uint64_t n) {
    if (n > clock_frame) return false;
    clock_frame = n;
    return true;
}
Step step(const Pads&) { ++clock_frame; return Step::Done; }
}

namespace {
struct Store : presentation::OptionStore {
    std::string load(const std::string&) override { return {}; }
    bool save(const std::string&, const std::string&) override { return true; }
};
mu_net::SessionDescriptor options(int first, unsigned mask) {
    using namespace presentation;
    Store store;
    OptionsMenu menu;
    mu_net::SessionDescriptor desc{};
    CHECK(menu.open(store,{},desc.profile));
    // Neither controller has supplied a setting yet. Even a reused descriptor
    // must return to automatic for both players.
    desc.manual_l_cancel = 3;
    CHECK(menu.apply(desc) && desc.manual_l_cancel == 0);
    for (int slot : {first,1-first}) {
        MenuInput input{};
        input.plugged[slot] = true;
        input.pressed[slot] = MENU_JUMP;
        menu.tick(input);
        if (mask & (1u << slot)) {
            input.pressed[slot] = MENU_RIGHT;
            menu.tick(input);
        }
    }
    CHECK(menu.apply(desc) && desc.manual_l_cancel == mask);
    return desc;
}

MatchSetup setup() {
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    for (int i : {0,1}) {
        cfg.players[i].flick = .7f;
        cfg.players[i].stats.landingairn_lag = i ? 23.f : 19.f;
    }
    return cfg;
}

Events events(int n, int remote) {
    Events pair{};
    for (auto& e : pair) {
        e.present = true;
        e.can_turn = e.can_pivot = n == 4 || n == 5;
        if (n == 8 || n == 19) e.landing = Aerial::Neutral;
    }
    auto& victim = pair[remote];
    victim.hitlag = n == 1 || n == 2;
    if (n == 1) victim.damage = DamageTick::Impact;
    if (n == 2) {
        victim.damage = DamageTick::Frozen;
        victim.can_sdi = true;
    }
    if (n == 3) {
        victim.damage = DamageTick::Release;
        victim.can_steer = true;
        victim.velocity = {2,0};
    }
    if (n == 20) pair[0].new_stock = true;
    if (n == 21) pair[1].present = false;
    return pair;
}

Bytes sample(int slot, int n, bool success, bool wrong = false) {
    os::Pad pad{slot ? os::PadKind::Pro : os::PadKind::GameCube};
    if (n == 2) pad.left_x = wrong ? -1 : 1;
    if (n == 3) pad.left_y = wrong ? -1 : 1;
    if (n == 4) pad.left_x = -1;
    if ((n == 2 && success) || (n == 19 && !success)) {
        if (slot) pad.buttons = os::PAD_ZL;
        else pad.left_trigger = .31f;
    }
    Bytes bytes{};
    CHECK(host::pad_wire::pack(pad,bytes));
    return bytes;
}

LCancelFlash expected(int n, int player, unsigned mask, bool success) {
    if (!(mask & (1u << player))) return {};
    if (n == 19 || (n == 20 && player == 1)) {
        success = !success;
        n = 8;
    }
    if (n < 8 || n >= 18) return {};
    const float amount = .85f * (n <= 14 ? 1.f : n == 15 ? .75f : n == 16 ? .5f : .25f);
    return success ? LCancelFlash{.12f,1,.12f,amount} : LCancelFlash{1,.06f,.05f,amount};
}

void trial(int local, unsigned mask, bool early, bool remote_success) {
    const int remote = 1-local;
    const auto success = [&](int slot) { return slot == remote ? remote_success : !remote_success; };
    clock_frame = 0;
    s4net::DriverPeer peer(local);
    RuntimeAdapter actor;
    const auto desc = options(local,mask);
    CHECK(actor.start(desc,setup()));
    host::LandingFeedback feedback(actor,peer);
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(early);
    constexpr int last = 21;
    std::array<Controls,last+1> states{};
    std::array<Effects,last+1> results{};
    for (int i : {0,1}) states[0].l_cancel[i].configure(desc.manual_l_cancel & (1u << i));
    int published = 0;
    auto begin = [&](int n, const driver::Pads& pads) {
        const auto e = events(n,remote);
        auto& state = states[n];
        state = states[n-1];
        state.push(pads,{e[0].hitlag,e[1].hitlag});
        CHECK(feedback.corrected(n,state,e,results[n]));
        CHECK(!feedback.take(n));
    };
    auto confirm = [&](int n) {
        CHECK(++published == n && !feedback.take(n+1));
        const auto frame = feedback.take(n);
        CHECK(frame && frame->picture.frame == uint64_t(n) && !feedback.take(n));
        RuntimeAdapter::Tints second_draw{};
        CHECK(actor.tints(frame->picture,second_draw) && second_draw == frame->players);
        for (int i : {0,1}) {
            const auto& e = results[n][i];
            CHECK(frame->players[i] == expected(n,i,mask,success(i)));
            CHECK(frame->players[i] == e.flash);
            if (n == 2 && i == remote) CHECK(e.shift.x == 6);
            if (n == 3 && i == remote) CHECK(e.launch && e.launch->y > 0);
            if (n == 4) CHECK(e.turn == Turn::ReverseDash);
            if (n == 5) CHECK(e.turn == Turn::PivotSlide);
            if (n == 8 || n == 19) {
                const bool miss = (mask & (1u << i)) && (success(i) != (n == 8));
                CHECK(e.landing_lag == (miss ? (i ? 23 : 19) : (i ? 11 : 9)));
            }
        }
    };
    auto tick = [&] { CHECK(peer.tick(rx,begin,[](int){},confirm)); };
    Packet reply;
    auto send = [&](const Packet& p) { CHECK(rx.on_message(p.data(),p.size(),100,reply)); };
    auto push = [&](int n) {
        const auto own = sample(local,n,success(local));
        const auto other = sample(remote,n,remote_success);
        CHECK(rx.commit(n,own.data()) && tx.commit(n,other.data()));
    };
    auto transmit = [&] {
        Packet packet;
        tx.build_commit(200,packet);
        send(packet);
        tick();
    };
    push(1);
    transmit();
    for (int n=2; n<=8; ++n) {
        push(n);
        if (n == 2) {
            Packet stale, revision;
            tx.build_sample(n,sample(remote,n,remote_success).data(),stale);
            tx.build_sample(n,sample(remote,n,!remote_success,true).data(),revision);
            send(revision);
            send(stale);
        }
        tick();
        CHECK(published == 1 && !feedback.take(2));
    }
    CHECK(results[2][remote].shift.x == (early ? -6.f : 0.f));
    if (early && (mask & (1u << remote)))
        CHECK(results[8][remote].flash == expected(8,remote,mask,!remote_success));
    const auto discarded = actor.picture();
    transmit();
    CHECK(published == 8 && peer.counts().rewinds == 1 && peer.counts().replayed == 7);
    RuntimeAdapter::Tints ignored{};
    CHECK(!actor.tints(discarded,ignored));
    transmit(); // duplicate confirmations cannot present a second flash
    CHECK(published == 8 && !feedback.take(8));
    for (int n=9; n<=last; ++n) {
        push(n);
        transmit();
    }
    CHECK(published == last && !feedback.take(last+1));
}

void corrected_modifier(int target) {
    struct Clock { int n = 0; int confirmed() const { return n; } } peer;
    RuntimeAdapter actor;
    auto cfg = setup();
    cfg.rules.hitstun_per_knockback = .4f;
    mu_net::SessionDescriptor desc{};
    desc.profile = Profile::Legacy;
    CHECK(actor.start(desc,cfg));
    host::LandingFeedback feedback(actor,peer);
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    Controls state{};
    int reads = 0, writes = 0;
    bool replay = false;
    auto read = [&](int n,const driver::Pads&) -> std::optional<Events> {
        ++reads;
        Events e{};
        auto& hit = e[target];
        hit.present = true;
        if (n == 2) {
            CHECK(actor.frame() == (replay ? 8 : 1));
            using M = attack::Modifier;
            auto damage = actor.hit_modifier(replay ? M::Staling : M::FreshBonus,12,replay ? 9 : 15);
            CHECK(damage == (replay ? 9 : 12));
            const float base = *damage * 4;
            const auto kb = actor.hit_modifier(M::GlobalRage,base,base+20);
            CHECK(kb == base);
            hit.damage = DamageTick::Impact;
            hit.damage_points = int(*damage);
            hit.base_knockback = *kb;
            hit.resolved_knockback = kb;
        }
        return e;
    };
    auto apply = [&](int n,const Controls&,const Effects& fx,uint32_t&) {
        ++writes;
        if (n == 2) {
            const auto& f = fx[target];
            CHECK(f.impact && f.impact->knockback == (replay ? 36 : 48));
            CHECK(f.hitstun_ticks == (replay ? 14 : 19));
        }
        return true;
    };
    uint32_t digest = 0;
    CHECK(feedback.prepare(1,pads,state,read,apply,digest));
    const auto first = state;
    peer.n = 1;
    CHECK(feedback.take(1).has_value());
    for (int n = 2; n <= 8; ++n) CHECK(feedback.prepare(n,pads,state,read,apply,digest));
    state = first;
    replay = true;
    CHECK(!feedback.prepare(1,pads,state,read,apply,digest));
    CHECK(!feedback.prepare(10,pads,state,read,apply,digest));
    for (int n = 2; n <= 8; ++n) CHECK(feedback.prepare(n,pads,state,read,apply,digest));
    CHECK(reads == 15 && writes == 15 && actor.frame() == 8);
    peer.n = 8;
    for (int n = 2; n <= 8; ++n) CHECK(feedback.take(n).has_value());
}

void failed_binding(int mode) {
    clock_frame = 0;
    s4net::DriverPeer peer(0);
    RuntimeAdapter actor;
    mu_net::SessionDescriptor desc{};
    desc.profile = Profile::Legacy;
    CHECK(actor.start(desc,setup()));
    host::LandingFeedback feedback(actor,peer);
    Controls c{};
    mu_net::InputTransport rx;
    CHECK(rx.commit(1,sample(0,1,false).data()));
    int reads = 0, writes = 0;
    auto read = [&](int, const driver::Pads&) -> std::optional<Events> {
        ++reads;
        if (!mode) return {}; // no snapshot
        Events e{};
        e[0].present = true;
        if (mode == 1) e[0].facing = 0; // invalid snapshot
        return e;
    };
    auto apply = [&](int, const Controls&, const Effects&, uint32_t&) {
        ++writes;
        return false; // rejected guest write
    };
    auto begin = [&](int n, const driver::Pads& pads) {
        uint32_t digest = 0;
        return feedback.prepare(n,pads,c,read,apply,digest);
    };
    CHECK(!peer.tick(rx,begin,[](int){CHECK(false);},[](int){CHECK(false);}));
    CHECK(clock_frame == 0 && peer.confirmed() == 0 && !feedback.take(1));
    CHECK(reads == 1 && writes == (mode == 2));
}

void refusal() {
    struct Clock { int n = 0; int confirmed() const { return n; } } peer;
    RuntimeAdapter actor;
    host::LandingFeedback feedback(actor,peer);
    Controls c{};
    Effects out{};
    mu_net::SessionDescriptor d{};
    d.profile = Profile::Vanilla;
    CHECK(actor.start(d) && !feedback.corrected(1,c,{},out));
    d.profile = Profile::Legacy;
    CHECK(actor.start(d,setup()));
    CHECK(!feedback.corrected(0,c,{},out) && !feedback.corrected(2,c,{},out));
    CHECK(feedback.corrected(1,c,{},out) && feedback.corrected(2,c,{},out));
    peer.n = 2;
    CHECK(!feedback.take(0) && !feedback.take(2) && feedback.take(1));
    CHECK(!feedback.corrected(1,c,{},out) && !feedback.corrected(2,c,{},out));
    CHECK(actor.start(d,setup()) && !feedback.take(2)); // stale picture from the prior game
    peer.n = 0;
    host::LandingFeedback next(actor,peer);
    for (int n=1; n<=driver::MOST_CAPTURES; ++n) CHECK(next.corrected(n,c,{},out));
    CHECK(!next.corrected(driver::MOST_CAPTURES+1,c,{},out));
    peer.n = driver::MOST_CAPTURES;
    for (int n=1; n<=driver::MOST_CAPTURES; ++n) CHECK(next.take(n).has_value());
}
}

int main() {
    refusal();
    for (int port : {0,1}) corrected_modifier(port);
    for (int mode : {0,1,2}) failed_binding(mode);
    for (int local : {0,1}) for (unsigned mask=0; mask<4; ++mask)
        for (bool early : {false,true}) for (bool success : {false,true})
            trial(local,mask,early,success);
    std::printf("PASS %u checks, 32 landing corrections, both ports, all masks, early on/off\n",checks);
}
