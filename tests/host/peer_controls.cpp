// SPDX-License-Identifier: GPL-3.0-or-later
// Scripted fighter callbacks, a simulated driver clock and in-memory packets.
// The host pad codec, transport history, prediction and adapter are production.
#include "../../game/runtime_adapter.h"
#include "../../net/driver_peer.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace gameplay;
using namespace os;
using Packet = std::vector<uint8_t>;
constexpr int frames = 1 + s4net::horizon;
using Timeline = std::array<Effects,frames+1>;
RuntimeAdapter predicted;
int runs, differences, confirmations;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"case %d, line %d: %s\n",runs,__LINE__,#x); std::exit(1); } } while(0)
}

// Only the adapter has simulated state in this fixture. It takes its own
// pre-step snapshots inside tick. The peer requests the real restore depth.
namespace driver {
uint64_t frame() { return predicted.frame(); }
void capture() {}
bool restore(uint64_t n) { return predicted.restore(n); }
Step step(const Pads&) { return Step::Done; }
}

namespace {
bool equal(const FighterEffects& a, const FighterEffects& b) {
    return a.turn == b.turn && a.facing == b.facing && a.speed == b.speed &&
        a.dacus == b.dacus && a.reversed == b.reversed &&
        a.press.buttons == b.press.buttons && a.press.age == b.press.age &&
        a.press.at_press.left_x == b.press.at_press.left_x &&
        a.dodge_velocity == b.dodge_velocity && a.contact.kind == b.contact.kind &&
        a.contact.ground_speed == b.contact.ground_speed && a.contact.lag == b.contact.lag &&
        a.landing_lag == b.landing_lag && a.flash == b.flash && a.guard == b.guard &&
        a.launch == b.launch && a.shift == b.shift && bool(a.impact) == bool(b.impact) &&
        (!a.impact || (a.impact->knockback == b.impact->knockback &&
                       a.impact->hitlag == b.impact->hitlag));
}

// The fixture supplies the fighter state, never the decision about which
// speculative input should win. Derive each input-dependent event again.
template<class Input, class Action>
Timeline run(int slot, int face, Input input, Action action,
             bool effects_change, mu_net::SessionDescriptor desc = {}) {
    ++runs;
    MatchSetup cfg{};
    cfg.rules.air_dodge_speed = 3;
    cfg.rules.air_dodge_decay = .9f;
    cfg.rules.air_dodge_landing_lag = 10;
    for (auto& p : cfg.players) {
        p.flick = .7f;
        p.neutral = .2f;
        p.jump_buttons = PAD_X;
        p.grab_buttons = PAD_ZR;
        p.stats.landingairn_lag = 17;
        p.stats.landingairf_lag = 18;
        p.stats.landingairb_lag = 19;
        p.stats.landingairhi_lag = 20;
        p.stats.landingairlw_lag = 21;
    }
    RuntimeAdapter linear;
    CHECK(linear.start(desc,cfg) && predicted.start(desc,cfg));
    auto events = [&](int n, const driver::Pads& pads) {
        Events e{};
        e[0].present = e[1].present = true;
        e[slot].facing = face;
        e[slot].speed = face*2.5f;
        action(n,pads.player[slot],e[slot]);
        return e;
    };
    Timeline expected{}, actual{};
    mu_net::InputTransport tx, rx;
    s4net::DriverPeer peer(1-slot);
    int published = 0;
    auto begin = [&](int n, const driver::Pads& pads) {
        CHECK(predicted.tick(n-1,pads,events(n,pads),actual[n]));
    };
    auto confirm = [&](int n) {
        CHECK(++published == n);
        for (int i : {0,1}) CHECK(equal(actual[n][i],expected[n][i]));
        ++confirmations;
    };
    auto tick = [&] { CHECK(peer.tick(rx,begin,[](int){},confirm)); };
    Packet packet, reply;
    auto deliver = [&] { CHECK(rx.on_message(packet.data(),packet.size(),100,reply)); };
    for (int n=1; n<=frames; ++n) {
        driver::Pads pads{{{PadKind::GameCube},{PadKind::Pro}}};
        input(n,pads.player[slot]);
        for (int i : {0,1}) {
            host::pad_wire::Bytes wire;
            CHECK(host::pad_wire::pack(pads.player[i],wire));
            CHECK(host::pad_wire::unpack(wire,pads.player[i]));
            CHECK((i == slot ? tx : rx).commit(n,wire.data()));
        }
        CHECK(linear.tick(n-1,pads,events(n,pads),expected[n]));
        if (n == 1) { tx.build_commit(1,packet); deliver(); }
        tick();
        CHECK(published == 1);
    }
    bool changed = false;
    for (int n=2; n<=frames; ++n)
        changed |= !equal(actual[n][slot],expected[n][slot]);
    CHECK(changed == effects_change);
    if (changed) ++differences;
    auto discarded = predicted.picture();
    tx.build_commit(200,packet);
    deliver();
    tick();
    CHECK(published == frames && peer.counts().rewinds == 1);
    CHECK(peer.counts().replayed == s4net::horizon);
    RuntimeAdapter::Tints tints;
    CHECK(!predicted.tints(discarded,tints));
    CHECK(predicted.tints(predicted.picture(),tints) && tints[slot] == actual[frames][slot].flash);
    deliver(); // duplicate commits must not reissue a corrected action
    tick();
    CHECK(published == frames && peer.counts().rewinds == 1);
    return actual;
}

void movement(int slot, int face) {
    for (int follow : {-1,0,1,2}) {
        const auto result = run(slot,face,[&](int n, Pad& p) {
            if (n == 2) p.left_x = -face;
            if (n == 3 && follow != 2) p.left_x = float(face*follow);
            if (n == 3 && follow == 2) p.buttons = PAD_X;
        },[](int n,const Pad&,FighterEvents& e) {
            if (n >= 3) e.facing *= -1;
            e.can_turn = e.can_pivot = e.can_jump = true;
        },true);
        CHECK(result[2][slot].turn == Turn::ReverseDash);
        CHECK(result[3][slot].turn == (follow == -1 ? Turn::None : follow == 0 ?
              Turn::PivotSlide : follow == 1 ? Turn::ReverseDash : Turn::ReverseJump));
    }
    for (bool bounce : {false,true}) {
        const auto result = run(slot,face,[&](int n, Pad& p) {
            if (n == 2) p.left_x = bounce ? -face : face;
            if (n == 3) p.buttons = PAD_B;
            if (n == 4 || n == 5) p.left_x = bounce ? face : -face;
        },[](int n,const Pad&,FighterEvents& e) {
            e.special = n == 2 ? SpecialPhase::Before : n == 3 ? SpecialPhase::Start :
                        n >= 4 ? SpecialPhase::After : SpecialPhase::Outside;
            e.reversible = true;
        },true);
        const auto& f = result[4][slot];
        CHECK(f.reversed && f.facing == (bounce ? face : -face) && f.speed == -face*2.5f);
        CHECK(!result[5][slot].reversed);
    }
    for (unsigned age : {0u,1u,2u}) for (bool dodge : {false,true}) {
        auto result = run(slot,face,[&](int n, Pad& p) {
            if (n != 2) return;
            p.buttons = PAD_A | (dodge ? uint32_t(PAD_R) : 0u);
            p.left_x = face*.8f;
            p.left_y = -.6f;
        },[age](int n, const Pad& p, FighterEvents& e) {
            if (n == 2) {
                e.dash = {age,true,true,true,bool(p.buttons & PAD_A),false};
                e.dodge = DodgeTick::Begin;
                e.origin = DodgeOrigin::JumpTakeoff;
                e.can_dodge = true;
            } else if (n == 3) {
                e.dodge = DodgeTick::Decay;
                e.contact = DodgeContact::LandFloor;
            }
        },dodge || age < 2);
        CHECK(result[2][slot].dacus == (!dodge && age < 2));
        if (result[2][slot].dacus) CHECK(result[2][slot].speed == face*2.5f);
        const auto& land = result[3][slot].contact;
        CHECK(land.kind == (dodge ? DodgeLanding::Wavedash : DodgeLanding::None));
        if (dodge) CHECK(std::abs(land.ground_speed - face*2.16f) < .0001f && land.lag == 10);
    }
}

// A special must win the dash-cancel race even when excluded from reversal.
// The callback supplies the window. No roster-specific eligibility is implied.
void special_matrix(int slot, int face) {
    enum Case { Fresh, Held, WrongSide, Excluded, Expired, Interrupted, Respawn };
    for (bool bounce : {false,true}) for (bool grounded : {false,true})
    for (auto variation : {Fresh,Held,WrongSide,Excluded,Expired,Interrupted,Respawn}) {
        const int second = bounce ? face : -face;
        const auto result = run(slot,face,[=](int n, Pad& p) {
            if (n == 2) p.left_x = bounce ? -face : face;
            if (n == 3) {
                p.buttons = PAD_B;
                if (variation == Held) p.left_x = second;
            }
            if (n == 4 || n == 5 || (variation == Fresh && n == 7)) {
                p.left_x = variation == WrongSide ? -second : second;
                p.buttons = PAD_A;
            }
        },[=](int n, const Pad& p, FighterEvents& e) {
            if (n < 2) return;
            e.special = n == 2 ? SpecialPhase::Before : n == 3 ? SpecialPhase::Start :
                        variation == Expired ? SpecialPhase::Outside : SpecialPhase::After;
            e.reversible = variation != Excluded || n != 3;
            e.hitlag = n == 4 && variation == Interrupted;
            e.new_stock = n == 4 && variation == Respawn;
            if (n == 4 && variation != Expired)
                e.dash = {0,grounded,grounded,true,bool(p.buttons & PAD_A),false};
        },variation == Fresh);
        for (int n=2; n<=frames; ++n) {
            const auto& f = result[n][slot];
            CHECK(!f.dacus && f.turn == Turn::None);
            CHECK(f.reversed == (n == 4 && variation == Fresh));
            if (f.reversed) CHECK(f.facing == second && f.speed == -2.5f*face);
        }
    }
}

// Enter a dodge from a resolved guard release. Keeping L held is a negative
// control. The input code cannot itself decide which surface was contacted.
void dodge_matrix(int slot, int face) {
    enum Case { Clean, Held, Hit, Interrupted, Frozen };
    for (auto origin : {DodgeOrigin::JumpTakeoff,DodgeOrigin::Airborne})
    for (auto surface : {DodgeContact::LandFloor,DodgeContact::LandPlatform})
    for (auto variation : {Clean,Held,Hit,Interrupted,Frozen}) {
        const auto result = run(slot,face,[=](int n, Pad& p) {
            if (n == 2 || (n == 3 && variation == Held) || n == 4) p.buttons = PAD_L;
            if (n == 4) { p.left_x = .8f*face; p.left_y = -.6f; }
        },[=](int n, const Pad&, FighterEvents& e) {
            if (n == 2) e.guard = {shield::Tick::Impact,{},6,0};
            if (n == 3) e.guard.tick = shield::Tick::Release;
            if (n == 4) {
                e.origin = origin;
                e.can_dodge = true;
                e.dodge = DodgeTick::Begin;
                e.contact = DodgeContact::PassedPlatform;
            }
            if (n == 5) {
                e.dodge = variation == Interrupted ? DodgeTick::Interrupt : DodgeTick::Decay;
                e.hitlag = variation == Frozen || variation == Hit;
                if (variation == Hit) e.damage = DamageTick::Impact;
                e.contact = DodgeContact::Wall;
            }
            if (n >= 6) {
                e.dodge = DodgeTick::Hold;
                e.contact = surface;
            }
        },variation != Held);
        CHECK(result[3][slot].guard.released);
        CHECK(bool(result[4][slot].dodge_velocity) == (variation != Held));
        CHECK(bool(result[5][slot].impact) == (variation == Hit));
        const auto slide = origin == DodgeOrigin::JumpTakeoff ? DodgeLanding::Wavedash :
                                                               DodgeLanding::Waveland;
        for (int n=2; n<=frames; ++n) {
            const auto& f = result[n][slot];
            const bool lands = n == 6 && (variation == Clean || variation == Frozen);
            CHECK(f.contact.kind == (lands ? slide : DodgeLanding::None));
            if (lands) {
                const float expected = face * (variation == Frozen ? 2.4f : 2.16f);
                CHECK(std::abs(f.contact.ground_speed - expected) < .0001f);
                CHECK(f.contact.lag == 10 && !f.dodge_velocity && !f.landing_lag);
            }
        }
    }
}

void dash_windows(int slot, int face) {
    for (bool held : {false,true}) for (bool allowed : {false,true}) {
        auto result = run(slot,face,[=](int n,Pad& p) {
            if (n < 2) return;
            if (held || n == 2 || n == 5 || n == 7) p.left_x = face;
            else if (n == 4) p.left_x = .4f*face;
        },[=](int n,const Pad&,FighterEvents& e) {
            e.can_redash = allowed && n >= 2;
        },allowed && !held);
        for (int n=1; n<=frames; ++n)
            CHECK(result[n][slot].turn == (allowed && !held && (n == 5 || n == 7)
                  ? Turn::Foxtrot : Turn::None));
    }
    for (bool extend : {false,true}) for (bool stock : {false,true}) {
        mu_net::SessionDescriptor d;
        if (stock) d.profile = Profile::Vanilla;
        // Two reversals at the boundary, then one tick too late.
        auto result = run(slot,face,[=](int n,Pad& p) {
            if (n >= 2 && n <= 4) p.left_x = n == 3 ? face : -face;
        },[=](int n,const Pad&,FighterEvents& e) {
            if (n == 3) e.facing = -face;
            e.can_extend_dash = extend && n <= 3;
        },extend && !stock,d);
        for (int n : {2,3,4})
            CHECK(result[n][slot].turn == (n < 4 && extend && !stock ? Turn::ReverseDash : Turn::None));
    }
    for (int grab : {2,3,4}) for (bool interrupted : {false,true}) {
        mu_net::SessionDescriptor d;
        d.action_buffer[slot] = 3;
        auto result = run(slot,face,[=](int n,Pad& p) {
            if (n == 2) p.left_x = -face;
            if (n == grab || n == grab+1) p.buttons = PAD_ZR;
        },[=](int n,const Pad&,FighterEvents& e) {
            if (n > 2) e.facing = -face;
            e.can_turn = n == 2;
            e.can_pivot_grab = n == 2 || n == 3;
            e.hitlag = interrupted && n == 3;
            if (n > grab) e.eligible_press = PAD_ZR;
        },true,d);
        const auto& f = result[grab][slot];
        const bool accepted = grab == 2 || (grab == 3 && !interrupted);
        CHECK((f.turn == Turn::PivotGrab) == accepted);
        if (accepted) CHECK(f.facing == -face && f.speed == face*2.5f);
        for (int n=grab+1; n<=frames; ++n) {
            CHECK(result[n][slot].turn != Turn::PivotGrab);
            if (accepted) CHECK(!result[n][slot].press.buttons);
        }
    }
}

void options(int slot, int face) {
    for (unsigned i=0; i<5; ++i) {
        for (bool enabled : {false,true}) {
            mu_net::SessionDescriptor d;
            d.cancel_switches = enabled ? (1u<<i) : (31u ^ (1u<<i));
            d.action_buffer[slot] = 2;
            auto result = run(slot,face,[&](int n,Pad& p) {
                if (n == 2) { p.buttons = PAD_B; p.left_x = face; }
            },[i](int n,const Pad&,FighterEvents& e) {
                if (n >= 4) { e.cancel = Cancel(i); e.eligible_press = PAD_B; }
            },enabled,d);
            const auto& press = result[4][slot].press;
            CHECK(bool(press.buttons) == enabled);
            if (enabled) CHECK(press.age == 2 && press.at_press.left_x == face);
            CHECK(!result[5][slot].press.buttons);
        }
        for (int mode : {0,1,2}) {
            mu_net::SessionDescriptor d;
            if (mode) d.manual_l_cancel = 1u<<slot;
            auto result = run(slot,face,[mode](int n,Pad& p) {
                if (n == 2) p.buttons = mode == 1 ? PAD_A : PAD_L;
            },[i](int n,const Pad&,FighterEvents& e) {
                if (n == 8) e.landing = Aerial(i);
            },mode == 2,d);
            const auto& f = result[8][slot];
            CHECK(f.landing_lag && *f.landing_lag == (mode == 1 ? 17+i : (17+i)/2));
            CHECK(bool(f.flash.amount) == bool(mode));
            if (mode) CHECK((f.flash.g > f.flash.r) == (mode == 2));
        }
    }
}

void defense(int slot, int face) {
    // Down is a direction. Crouch reduction depends on the pose already
    // resolved at impact. A second hit must reset the first hit's SDI state.
    for (bool crouched : {false,true}) for (bool secondary : {false,true})
    for (bool before : {false,true}) for (bool stock : {false,true}) {
        mu_net::SessionDescriptor d;
        if (stock) d.profile = Profile::Vanilla;
        auto result = run(slot,face,[&](int n,Pad& p) {
            if (n == 2) {
                p.left_y = before ? -1 : 0;
                p.buttons = PAD_A;
            }
            if (n >= 3) p.left_y = -1;
            if (n == 4) p.right_x = face;
            if (n == 7) p.left_x = face;
        },[&](int n,const Pad&,FighterEvents& e) {
            e.hitlag = n >= 2 && n <= 7;
            e.can_sdi = e.can_steer = true;
            e.secondary_available = secondary;
            if (n == 2 || n == 5) {
                e.damage = DamageTick::Impact;
                e.base_knockback = 120;
                e.pre_hit = crouched && n == 2 ? crouch::Pose::SquatWait : crouch::Pose::Other;
                e.damage_points = n == 2 ? 6 : 15;
                e.hitlag_multiplier = n == 2 ? 1.f : 1.5f;
            } else if (n == 4 || n == 8) {
                e.damage = DamageTick::Release;
                e.velocity = {float(2*face),0};
            } else if (n > 2) e.damage = DamageTick::Frozen;
        },!stock,d);
        if (stock) {
            for (const auto& row : result) CHECK(equal(row[slot],{}));
            continue;
        }
        CHECK(result[2][slot].impact && result[5][slot].impact);
        CHECK(result[2][slot].impact->knockback == (crouched ? 80 : 120));
        CHECK(result[2][slot].impact->hitlag == (crouched ? 3 : 5));
        CHECK(result[3][slot].shift.y == (before ? 0 : -6));
        CHECK(result[4][slot].shift.x == (secondary ? 3*face : 0));
        CHECK(result[4][slot].shift.y == (secondary ? 0 : -3));
        CHECK(result[4][slot].launch && result[4][slot].launch->y < 0);
        CHECK(result[5][slot].impact->knockback == 120 && result[5][slot].impact->hitlag == 12);
        CHECK(result[6][slot].shift == crouch::Stick{});
        // The new horizontal edge arrives while down is still held. The
        // circular damage gate limits the whole diagonal to six units.
        const double diagonal = 6.0 / std::sqrt(2.0);
        CHECK(std::abs(result[7][slot].shift.x - face*diagonal) < 2.e-6);
        CHECK(std::abs(result[7][slot].shift.y + diagonal) < 2.e-6);
        CHECK(result[8][slot].launch && result[8][slot].shift.y == -3);
        for (const auto& row : result) CHECK(!row[slot].landing_lag && row[slot].contact.kind == DodgeLanding::None);
    }
    for (int damage : {2,20}) for (float light : {0.f,1.f}) {
        auto result = run(slot,face,[face](int n,Pad& p) {
            if (n == 2) p.buttons = PAD_L;
            if (n >= 3) p.left_x = face;
        },[&](int n,const Pad&,FighterEvents& e) {
            if (n == 2) e.guard = {shield::Tick::Impact,{},damage,light};
            if (n >= 3 && n <= 5) {
                e.guard.tick = n == 5 ? shield::Tick::Release : shield::Tick::Frozen;
                e.guard.normal = crouch::Stick{0,1};
                e.can_sdi = true;
            }
        },true);
        const auto stun = result[2][slot].guard.stun;
        CHECK(stun && std::abs(*stun - (2.f + damage*(light ? .45f : 1.425f))) < .0001f);
        CHECK(result[3][slot].guard.shift.x == .66f*6*face);
        CHECK(result[4][slot].guard.shift.x == 0);
        CHECK(result[5][slot].guard.released && result[5][slot].guard.shift.x == .66f*3*face);
    }
}
} // namespace

int main() {
    for (int slot : {0,1}) for (int face : {-1,1}) {
        movement(slot,face);
        special_matrix(slot,face);
        dodge_matrix(slot,face);
        dash_windows(slot,face);
        options(slot,face);
        defense(slot,face);
    }
    CHECK(differences > 0 && differences < runs && confirmations == frames*runs);
    std::printf("PASS %d synthetic depth-seven corrections, %d changed effects, %d confirmed ticks\n",
                runs,differences,confirmations);
}
