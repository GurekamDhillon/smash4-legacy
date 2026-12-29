// SPDX-License-Identifier: GPL-3.0-or-later
// In-memory peer and production input/adapter rollback. The fixture supplies
// hit, throw velocity and floor events. It does not detect hits or collisions.
#include "../../game/runtime_adapter.h"
#include "../../net/driver_peer.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
constexpr int origin = 43, impact = 45, release = 49, contact = 50;
constexpr int last = contact - origin + 1;
static_assert(last - 1 == s4net::horizon);
RuntimeAdapter corrected;
int trials, predictions_changed, confirmed;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "impact rewind trial %d line %d: %s\n", trials, __LINE__, #__VA_ARGS__); std::exit(1); } } while (0)
}

// This guest clock follows the adapter's own pre-step snapshots.
namespace driver {
uint64_t frame() { return corrected.frame(); }
void capture() {}
bool restore(uint64_t n) { return corrected.restore(n); }
Step step(const Pads&) { return Step::Done; }
}

namespace {
enum class Kind { Floor, Air, Throw, Straight, Interrupted };
struct Route {
    Kind kind;
    int edge = -1, prior = -1;
    bool succeeds = false, secondary = true;
    float speed = 3.f;
    bool thrown() const {
        return kind == Kind::Throw || kind == Kind::Straight || kind == Kind::Interrupted;
    }
};

struct Sample {
    crouch::Stick shift;
    std::optional<influence::Velocity> launch;
    std::optional<tech::Decision> floor;
    int stun;
    float knockback, hitlag;
    bool operator==(const Sample&) const = default;
    explicit Sample(const FighterEffects& f)
        : shift(f.shift), launch(f.launch), floor(f.defense.contact), stun(f.hitstun_ticks),
          knockback(f.impact ? f.impact->knockback : 0), hitlag(f.impact ? f.impact->hitlag : 0) {}
};

void trial(Route r, int slot, int face, bool hints, bool vanilla) {
    ++trials;
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    cfg.rules.hitstun_per_knockback = .4f;
    for (auto& p : cfg.players) {
        p.flick = .7f;
        p.neutral = .2f;
        p.jump_buttons = os::PAD_X;
    }
    mu_net::SessionDescriptor session{};
    if (vanilla) session.profile = Profile::Vanilla;
    RuntimeAdapter linear;
    CHECK(linear.start(session,cfg) && corrected.start(session,cfg));

    auto inputs = [&](int t) {
        driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
        auto& p = pads.player[slot];
        if (t == r.edge || t == r.prior) p.buttons = slot ? os::PAD_L : os::PAD_R;
        // The secondary stick was held before impact, starting with the
        // first missing commit. It must not be mistaken for a crouch.
        if (t >= impact-1 && t <= release) {
            if (r.thrown()) p.right_x = float(face);
            else p.right_y = -1;
        }
        if (t == release) p.left_y = r.thrown() ? -1.f : 1.f;
        return pads;
    };
    auto events = [&](int t, const driver::Pads& pads) {
        Events e{};
        e[0].present = e[1].present = true;
        auto& f = e[slot];
        f.facing = face;
        f.defense.pressure = pads.player[slot].buttons ? 1.f : 0.f;
        if (t == impact) {
            f.damage = DamageTick::Impact;
            f.hitlag = true;
            f.damage_points = 3;
            f.base_knockback = 100;
            f.resolved_knockback = 100;
        } else if (t > impact && t < release) {
            if (r.kind == Kind::Interrupted) f.damage = DamageTick::Interrupt;
            else {
                f.damage = DamageTick::Frozen;
                f.can_sdi = f.hitlag = true;
            }
        } else if (t == release || (t == contact && r.thrown())) {
            f.damage = DamageTick::Release; // repeated throw release must be ignored
            f.velocity = {face * r.speed, 0};
            f.can_steer = r.kind != Kind::Straight;
            f.secondary_available = r.secondary;
        } else if (t == contact && r.kind == Kind::Floor) {
            f.defense.contact = tech::Contact{tech::Surface::Floor};
        }
        return e;
    };
    // Establish the exact edge/lockout ages before entering the wire window.
    for (int t=0; t<origin; ++t) {
        const auto p = inputs(t);
        Effects out{};
        CHECK(linear.tick(t,p,events(t,p),out) && corrected.tick(t,p,events(t,p),out));
    }
    std::array<Effects,last+1> expected{}, actual{};
    s4net::DriverPeer peer(1-slot,origin);
    mu_net::InputTransport tx, rx;
    rx.set_accept_samples(hints);
    std::vector<uint8_t> packet, reply;
    auto deliver = [&] { CHECK(rx.on_message(packet.data(),packet.size(),100,reply)); };
    int published = 0;
    auto tick = [&] {
        CHECK(peer.tick(rx,[&](int n, const driver::Pads& p) {
            const int t = origin+n-1;
            return corrected.tick(t,p,events(t,p),actual[n]);
        }, [](int){}, [&](int n) {
            CHECK(n == ++published);
            for (int i : {0,1}) CHECK(Sample(actual[n][i]) == Sample(expected[n][i]));
            ++confirmed;
        }));
    };
    for (int n=1; n<=last; ++n) {
        const int t = origin+n-1;
        auto pads = inputs(t);
        for (int i : {0,1}) {
            host::pad_wire::Bytes bytes;
            CHECK(host::pad_wire::pack(pads.player[i],bytes));
            CHECK(host::pad_wire::unpack(bytes,pads.player[i]));
            CHECK((i == slot ? tx : rx).commit(n,bytes.data()));
        }
        CHECK(linear.tick(t,pads,events(t,pads),expected[n]));
        if (n == 1) { tx.build_commit(1,packet); deliver(); }
        if (n == 2) {
            auto wrong = inputs(release).player[slot];
            wrong.buttons = 0;
            wrong.left_y *= -1;
            wrong.right_x *= -1;
            wrong.right_y *= -1;
            host::pad_wire::Bytes hint;
            CHECK(host::pad_wire::pack(wrong,hint));
            tx.build_sample(release-origin+1,hint.data(),packet);
            deliver();
        }
        tick();
        CHECK(published == 1);
    }
    CHECK((peer.counts().early > 0) == hints);
    const auto& hit = expected[impact-origin+1][slot];
    const auto& exit = expected[last-1][slot];
    const auto& end = expected[last][slot];
    if (vanilla) {
        const FighterEffects none{};
        for (int n=1; n<=last; ++n) CHECK(Sample(expected[n][slot]) == Sample(none));
    } else {
        CHECK(hit.impact && hit.impact->knockback == 100 && hit.impact->hitlag == 4);
        CHECK(!end.launch && end.shift == crouch::Stick{});
        if (r.kind == Kind::Interrupted) {
            CHECK(!exit.launch && !exit.hitstun_ticks && !end.hitstun_ticks);
        } else {
            CHECK(exit.launch && exit.hitstun_ticks == 40);
            CHECK(Sample(actual[last-1][slot]) != Sample(exit));
            ++predictions_changed;
            if (r.thrown()) CHECK(exit.shift == crouch::Stick{3.f*face,0});
            else CHECK(exit.shift == crouch::Stick{0,r.secondary ? -3.f : 3.f});
            if (r.kind == Kind::Straight) CHECK(*exit.launch == influence::Velocity{face*r.speed,0});
            else {
                CHECK(std::abs(exit.launch->x - .95105652f*face*r.speed) < .00001f);
                CHECK(std::abs(exit.launch->y - .30901699f*(r.thrown() ? -r.speed : r.speed)) < .00001f);
            }
        }
        CHECK(bool(end.defense.contact) == (r.kind == Kind::Floor));
        if (!r.thrown()) CHECK(end.hitstun_ticks == (r.succeeds ? 0 : 39));
        if (end.defense.contact) CHECK(*end.defense.contact ==
            tech::Decision{r.succeeds ? tech::Action::InPlace : tech::Action::MissFloor,face});
    }
    tx.build_commit(200,packet);
    deliver();
    tick();
    CHECK(published == last && peer.counts().rewinds == 1);
    CHECK(peer.counts().largest == s4net::horizon && peer.counts().replayed == s4net::horizon);
    deliver();
    tick();
    CHECK(published == last && peer.counts().rewinds == 1);
}
}

int main() {
    for (int slot : {0,1}) for (int face : {-1,1}) for (bool hints : {false,true})
        for (bool vanilla : {false,true}) {
            for (Route r : {Route{Kind::Floor,contact-19,-1,true}, Route{Kind::Floor,contact-20},
                            Route{Kind::Floor,release,release-41,true}, Route{Kind::Floor,release,release-40},
                            Route{Kind::Floor,release,-1,true}, Route{Kind::Floor},
                            Route{Kind::Air,release}, Route{Kind::Air,release,-1,false,false}})
                trial(r,slot,face,hints,vanilla);
            for (float speed : {.75f,4.f}) for (Kind kind : {Kind::Throw,Kind::Straight,Kind::Interrupted})
                trial({kind,-1,-1,false,true,speed},slot,face,hints,vanilla);
        }
    std::printf("PASS %d depth-seven corrections, %d changed release predictions, %d confirmed frames. "
                "In-memory transport, synthetic impacts and contact, gameplay_accepted=0\n",
                trials,predictions_changed,confirmed);
}
