// SPDX-License-Identifier: GPL-3.0-or-later
// Single static line, point feet and supplied action windows. This is a
// collision fixture for the host. It must never override the stage resolver.
#include "../../game/ledge.h"
#include "../../game/runtime_adapter.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace gameplay;

namespace {
unsigned checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (0)

struct Point { double x, y; };
struct Surface {
    double left, right, slope;
    bool platform;
    double height(double x) const { return slope*x; }
    bool supports(double x) const { return x >= left && x <= right; }
    // Both endpoints may be beyond the floor. Test where the swept
    // trajectory intersects its plane, including exact lip contact.
    std::optional<Point> cross(Point from, Point to, bool pass = false) const {
        if (platform && pass) return {};
        const double a = from.y-height(from.x), b = to.y-height(to.x);
        if (!(a >= 0 && b <= 0 && a > b)) return {};
        const double x = from.x + (to.x-from.x)*(a/(a-b));
        if (!supports(x)) return {};
        return Point{x,height(x)};
    }
};

MatchSetup setup() {
    MatchSetup cfg{};
    cfg.rules = {.03f, .4f, .051f, 60, 3, .9f, 10};
    for (auto& player : cfg.players) {
        player.flick = .7f;
        player.neutral = .2f;
        player.jump_buttons = os::PAD_X;
        player.stats.max_jumps = 2;
        player.stats.air_jump_h_multiplier = 1.5f;
        player.stats.jump_v_initial_velocity = 4;
        player.stats.air_jump_v_multiplier = .75f;
    }
    return cfg;
}

struct Seat {
    int port;
    RuntimeAdapter host;
    driver::Pads pads{{{os::PadKind::GameCube},{os::PadKind::Pro}}};
    explicit Seat(int index, const MatchSetup& cfg) : port(index) {
        mu_net::SessionDescriptor session{};
        session.profile = Profile::Legacy;
        CHECK(host.start(session,cfg));
    }
    FighterEffects tick(FighterEvents e, uint32_t buttons = 0, float x = 0, float y = 0) {
        auto& p = pads.player[port];
        p.buttons = buttons;
        p.left_x = x;
        p.left_y = y;
        Events events{};
        e.present = true;
        events[port] = e;
        events[1-port].present = true;
        Effects fx{};
        CHECK(host.tick(host.frame(),pads,events,fx));
        const auto& other = fx[1-port];
        CHECK(!other.air_jump && !other.dodge_velocity && !other.hitstun_ticks);
        CHECK(other.contact.kind == DodgeLanding::None);
        return fx[port];
    }
};

void floor_contact(const Surface& line, int port, int side) {
    for (double fall : {.125, 2., 512.}) {
        for (double offset : {-.125, 0., .125}) {
            const double x = side*(line.right+offset);
            const double y = line.height(x);
            const Point from{x-side, y-float(side)*line.slope+fall};
            const Point to{x+side, y+float(side)*line.slope-fall};
            const auto hit = line.cross(from,to);
            CHECK(hit.has_value() == (offset <= 0));
            if (hit) CHECK(hit->x == x && hit->y == y);
            CHECK(!line.cross(to,from));
            CHECK(!line.cross(to,to));
            CHECK(!line.cross(from,from));
            CHECK(line.cross(from,to,true).has_value() == (hit && !line.platform));
            Seat s(port,setup());
            FighterEvents e{};
            e.dodge = DodgeTick::Begin;
            e.origin = DodgeOrigin::Airborne;
            e.can_dodge = true;
            const auto before = s.tick(e,os::PAD_R,side*.6f,-.8f);
            CHECK(before.dodge_velocity);
            e.dodge = DodgeTick::Hold;
            if (hit) e.contact = line.platform ? DodgeContact::LandPlatform : DodgeContact::LandFloor;
            const auto result = s.tick(e);
            if (hit) {
                CHECK(result.contact.kind == DodgeLanding::Waveland);
                CHECK(!result.dodge_velocity && result.contact.ground_speed == before.dodge_velocity->x);
            } else {
                CHECK(result.contact.kind == DodgeLanding::None);
                CHECK(result.dodge_velocity == before.dodge_velocity);
            }
        }
    }
}

// t=0 input release from a previously armed ledge, t=1 jump, t=2 dodge.
// Protection and lag clocks below are synthetic host inputs. The fixture
// checks their composition, not a particular fighter's live animation.
void ledgedash(int port, int facing, float angle_x, unsigned wait_ticks) {
    const auto cfg = setup();
    Seat s(port,cfg);
    auto wait = ledge::enter(0);
    ledge::Input input{};
    input.facing = facing;
    const auto armed = ledge::choose(wait,input);
    CHECK(armed && armed->action == ledge::Action::Wait);
    const auto initial = ledge::protect(0);
    for (unsigned n=0;n<wait_ticks;++n) wait.animate();
    input.main = {0,-1,-1.5707963f};
    auto leave = ledge::choose(wait,input);
    CHECK(leave && leave->action == ledge::Action::Drop && leave->releases_with_cooldown());
    ledge::Cooldown cooldown;
    cooldown.release();
    s.tick({},0,0,-1);
    const auto saved = s.host.frame();
    const Surface stage{-10,10,0,false};
    auto run = [&](bool correct) {
        FighterEvents e{};
        e.basic_air_jump = {1,FighterEvents::JumpSource::Buttons};
        e.facing = facing;
        const auto jump = s.tick(e,os::PAD_X,float(facing));
        CHECK(jump.air_jump && jump.air_jump->used == 2);
        const Point start{-11.*facing+jump.air_jump->velocity.vx,-1.+jump.air_jump->velocity.vy};
        CHECK(stage.supports(start.x) && start.y == 2);
        e.basic_air_jump.reset();
        e.dodge = DodgeTick::Begin;
        e.can_dodge = true;
        e.origin = DodgeOrigin::Airborne;
        const auto motion = s.tick(e,os::PAD_L,angle_x*facing,correct ? -.8f : .8f).dodge_velocity;
        CHECK(motion && motion->x*facing > 0);
        const auto hit = stage.cross(start,{start.x+motion->x,start.y+motion->y});
        CHECK(bool(hit) == correct);
        e.dodge = DodgeTick::Hold;
        if (hit) e.contact = DodgeContact::LandFloor;
        auto result = s.tick(e);
        if (correct) {
            CHECK(hit->y == 0 && std::abs(hit->x-facing*(-9.5+2.*angle_x/.8)) < .00001);
            CHECK(result.contact.kind == DodgeLanding::Waveland);
            CHECK(result.contact.ground_speed == motion->x && result.contact.lag == 10);
            const auto ready = 3u + unsigned(result.contact.lag);
            auto left = initial;
            for (unsigned tick=0;tick<ready+wait_ticks && left;++tick) --left;
            CHECK(left == (wait_ticks < 17 ? 17-wait_ticks : 0u));
            auto timer = cooldown;
            for (unsigned tick=0;tick<ready;++tick) timer.advance();
            CHECK(timer.remaining == 17);
        } else {
            CHECK(result.contact.kind == DodgeLanding::None && result.dodge_velocity == motion);
        }
        for (int n=0; n<4; ++n) {
            auto after = s.tick({});
            CHECK(!after.dodge_velocity && after.contact.kind == DodgeLanding::None);
        }
        CHECK(s.host.frame() == saved+7);
        return result.contact;
    };
    const auto straight = run(true);
    CHECK(s.host.restore(saved));
    run(false);
    CHECK(s.host.restore(saved));
    const auto corrected = run(true);
    CHECK(corrected.kind == straight.kind && corrected.lag == straight.lag &&
          corrected.ground_speed == straight.ground_speed);
}

void slideoff(const Surface& line, int port, int side) {
    for (float kb : {10.f,20.f,50.f}) {
        Seat s(port,setup());
        FighterEvents e{};
        e.damage = DamageTick::Impact;
        e.resolved_knockback = kb;
        const int stun = int(.4f*kb);
        CHECK(s.tick(e).hitstun_ticks == stun);
        e = {};
        e.damage = DamageTick::Release;
        e.velocity = {.03f*kb*side,0};
        const auto release = s.tick(e);
        CHECK(release.launch == e.velocity && release.hitstun_ticks == stun);
        const auto saved = s.host.frame();
        auto cross_edge = [&](double x) {
            int exit = 0;
            for (int t=1;t<=4;++t) {
                x += release.launch->x;
                if (!line.supports(x) && !exit) exit = t;
                // Leaving support is not itself a tumble contact or a tech.
                const auto f = s.tick({});
                CHECK(f.hitstun_ticks == stun-t && !f.defense.contact);
                CHECK(f.contact.kind == DodgeLanding::None);
            }
            return exit;
        };
        CHECK(cross_edge(0) == 0);
        CHECK(s.host.restore(saved));
        const int exit = cross_edge((line.right-.75)*side);
        CHECK(exit == (kb == 10 ? 3 : kb == 20 ? 2 : 1));
        for (int t=5;t<=stun+1;++t) CHECK(s.tick({}).hitstun_ticks == std::max(0,stun-t));
    }
}
} // namespace

int main() {
    for (int port : {0,1}) for (int side : {-1,1}) {
        for (bool platform : {false,true}) {
            for (double slope : {-.5,0.,.5}) floor_contact({-10,10,slope,platform},port,side);
            slideoff({-10,10,0,platform},port,side);
        }
        for (float x : {.3f,.5f,.6f})
            for (unsigned delay : {0u,16u,17u,18u}) ledgedash(port,side,x,delay);
    }
    std::printf("Synthetic support and ledge checks: %u\n",checks);
}
