// SPDX-License-Identifier: GPL-3.0-or-later
// clang++ -std=c++20 -O2 -I runtime/ppc tests/netplay/link_matrix.cpp net/input_transport.cpp -o link_matrix
// Two production transports and DriverPeers. Virtual time, synthetic game and checkpoints.
#include "../../net/driver_peer.h"
#include "../../host/subframe.h"
#include <cstdio>
#include <cstdlib>
#include <map>

namespace {
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
using Packet = std::vector<uint8_t>;
using Bytes = host::pad_wire::Bytes;
constexpr int frames = 600, period = 16683;
static_assert(s4net::horizon == 7);

// Authoritative inputs are functions of slot and frame, independent of transport timing.
// Stress alternates every frame. The second workload holds directions through short button taps.
bool held_inputs = false;
int axis(int n, int slot) {
    if (held_inputs) return (((n-1) / (slot ? 9 : 13)) % 3 - 1) * 80;
    return (n * (slot ? 37 : 23) % 201) - 100;
}
bool press(int n, int slot) {
    if (held_inputs) return (n-1) % (slot ? 23 : 19) < 3;
    return n % (slot ? 9 : 7) == 1;
}
Bytes input(int n, int slot, bool wrong = false) {
    os::Pad p{os::PadKind::GameCube};
    p.left_x = float(axis(n, slot)) / 100;
    p.buttons = (press(n, slot) != wrong) ? os::PAD_A : 0;
    Bytes b;
    CHECK(host::pad_wire::pack(p, b));
    return b;
}
struct State {
    int position[2]{}, velocity[2]{}, hits[2]{};
    bool operator==(const State&) const = default;
};
// Direct weighted sum over known inputs. No snapshots, transport, pad codec or step function.
State expected(int n) {
    State s;
    for (int k = 1; k <= n; ++k) for (int i : {0, 1}) {
        s.position[i] += (n - k + 1) * axis(k, i);
        s.velocity[i] += axis(k, i);
        s.hits[i] += press(k, i);
    }
    return s;
}
struct Guest {
    int head = 0, published = 0;
    State state{}, saved[frames + 1]{}, output[frames + 1]{};
    bool valid[frames + 1]{};
};
Guest* active;
}

namespace driver {
uint64_t frame() { return active->head; }
void capture() {
    active->saved[frame()] = active->state;
    active->valid[frame()] = true;
}
bool restore(uint64_t n) {
    CHECK(n >= unsigned(active->published) && n < frame() && frame() - n <= 7 && active->valid[n]);
    while (frame() > n) active->valid[active->head--] = false;
    active->state = active->saved[n];
    return true;
}
Step step(const Pads& pads) {
    auto& s = active->state;
    for (int i : {0, 1}) {
        s.velocity[i] += int(std::lround(pads.player[i].left_x * 100));
        s.position[i] += s.velocity[i];
        s.hits[i] += bool(pads.player[i].buttons & os::PAD_A);
    }
    active->output[++active->head] = s;
    return Step::Done;
}
}

namespace {
struct Side {
    int slot;
    Guest guest;
    mu_net::InputTransport link;
    s4net::DriverPeer peer;
    explicit Side(int i) : slot(i), peer(i) {}
    void commit(int n) { CHECK(link.commit(n, input(n, slot).data())); }
    bool tick() {
        active = &guest;
        const int before = guest.head;
        auto begin = [&](int n, const driver::Pads& pads) {
            CHECK(n > guest.published && n == guest.head + 1);
            const auto& p = pads.player[slot];
            CHECK(p.kind == os::PadKind::GameCube && p.left_x == float(axis(n, slot)) / 100);
            CHECK(bool(p.buttons & os::PAD_A) == press(n, slot));
        };
        auto confirm = [&](int n) {
            CHECK(n == ++guest.published && n <= link.remote_latest());
            CHECK(guest.output[n] == expected(n));
        };
        if (!peer.tick(link, begin, [](int){}, confirm)) return false;
        // Every available local command advances on this tick unless the prediction window is full.
        CHECK(guest.head == std::min({before + 1, link.local_latest(), link.remote_latest() + 7}));
        CHECK(guest.published == std::min(guest.head, link.remote_latest()));
        CHECK(guest.published == peer.confirmed());
        return true;
    }
};
struct Event { int from, seq; Packet bytes; };
struct WireEvent {
    uint64_t time;
    int from, seq;
    bool arrival;
    Packet bytes;
    bool operator==(const WireEvent&) const = default;
};
using Schedule = std::vector<WireEvent>;
enum class Arm { Ignore, Every, Filter };
int run(int rtt_ms, bool faults, Arm arm, Schedule& schedule) {
    const bool early = arm != Arm::Ignore, filter = arm == Arm::Filter;
    host::subframe::Stream streams[2];
    uint64_t serial = 0;
    int sent = 0, quiet = 0, stale = 0;
    Side sides[] = {Side(0), Side(1)};
    for (auto& side : sides) side.link.set_accept_samples(early);
    std::multimap<uint64_t, Event> pending;
    int seq = 0, newest[2]{}, lost = 0, duplicated = 0, reordered = 0, delayed = 0;
    auto send = [&](int from, uint64_t now, const Packet& p) {
        CHECK(!p.empty());
        const int id = ++seq;
        if (p.front() != mu_net::kMsgSample) schedule.push_back({now,from,id,false,p});
        if (faults && id % 11 == 0) { ++lost; return; }
        const int jitter = faults ? (id * 7919 % 30001) - 15000 : 0;
        const uint64_t at = now + (rtt_ms * 500 + jitter);
        pending.emplace(at, Event{from,id,p});
        if (faults && id % 13 == 0) {
            pending.emplace(at + 5000, Event{from,id,p});
            ++duplicated;
        }
    };
    auto deliver = [&](uint64_t now) {
        while (!pending.empty() && pending.begin()->first <= now) {
            auto node = pending.extract(pending.begin());
            const auto& e = node.mapped();
            if (e.bytes.front() != mu_net::kMsgSample)
                schedule.push_back({node.key(),e.from,e.seq,true,e.bytes});
            if (e.seq < newest[e.from]) ++reordered;
            newest[e.from] = std::max(newest[e.from], e.seq);
            Packet reply;
            CHECK(sides[1-e.from].link.on_message(e.bytes.data(), e.bytes.size(), node.key(), reply));
            if (!reply.empty()) send(1-e.from, node.key(), reply);
        }
    };
    for (int t = 1; t < 4 * frames; ++t) {
        const uint64_t now = uint64_t(t) * period;
        // Two surveys of the same frame. The later survey can overtake the earlier one.
        for (int lead : {8000, 2000}) {
            deliver(now - lead);
            for (auto& side : sides) {
                int n = side.guest.head + 1;
                if (n > frames || n <= side.link.local_latest()) continue;
                const auto pad = input(n, side.slot, lead == 8000 && n % 97 == 0);
                auto transmit = [&](int target, const Bytes& bytes) {
                    CHECK(target == n && pad == bytes);
                    Packet packet;
                    side.link.build_sample(target, bytes.data(), packet);
                    send(side.slot, now - lead, packet);
                    ++sent;
                    return true;
                };
                if (!filter) {
                    CHECK(transmit(n, pad));
                    continue;
                }
                using host::subframe::Result;
                const auto result = streams[side.slot].observe({1,n,++serial,now-lead}, pad, transmit);
                if (result == Result::Sent) continue;
                // Before the first commit no game is bound. Every other suppressed
                // event must be a deliberate filter decision. Reserve the same fault
                // slot so filtering cannot improve or worsen later COMMIT/ACK timing.
                CHECK(result == (n == 1 ? Result::Stale : Result::Quiet));
                if (n == 1) ++stale; else ++quiet;
                ++seq;
            }
        }
        deliver(now);
        for (auto& side : sides) {
            int n = side.guest.head + 1;
            if (n <= frames && n > side.link.local_latest()) {
                side.commit(n);
                if (filter) CHECK(streams[side.slot].committed(1, n, input(n,side.slot)));
            }
            Packet p;
            side.link.build_commit(now, p);
            send(side.slot, now, p);
        }
        deliver(now);
        for (auto& side : sides) {
            CHECK(side.tick());
            delayed += side.guest.head > side.guest.published;
        }
        if (sides[0].guest.published == frames && sides[1].guest.published == frames) break;
    }
    deliver(UINT64_MAX);
    CHECK(sent + quiet + stale == 4 * frames);
    CHECK(!filter || (stale == 4 && quiet > 0 && sent > 0));
    CHECK(sides[0].link.stats().samples_sent + sides[1].link.stats().samples_sent == unsigned(sent));
    CHECK(!faults || (lost && duplicated && reordered));
    CHECK(faults || (!lost && !duplicated && !reordered));
    CHECK(bool(delayed) == bool(rtt_ms));
    for (auto& side : sides) {
        CHECK(side.tick() && side.guest.published == frames && side.guest.state == expected(frames));
        const auto& c = side.peer.counts();
        CHECK(c.first_predictions <= frames && c.first_early <= c.first_predictions);
        CHECK(c.prediction_matches + c.introduced + c.both_missed == c.first_predictions);
        CHECK(c.repeat_matches + c.rescued + c.both_missed == c.first_predictions);
        CHECK(early || (!c.first_early && !c.rescued && !c.introduced));
        if (!faults) CHECK(c.first_predictions == (rtt_ms ? frames : 0));
        CHECK(!side.link.stats().gaps && !side.link.stats().conflicts && side.link.has_ping());
        CHECK(early || (!c.early && !side.link.stats().samples_received));
        if (early) {
            CHECK(side.link.stats().samples_received > 0);
            // A sample only predicts when it crosses a tick boundary before the COMMIT.
            if (faults || (rtt_ms > 0 && rtt_ms * 500 % period < 8000)) CHECK(c.early > 0);
            else CHECK(!c.early);
        }
        if (rtt_ms && !early) CHECK(c.rewinds > 0);
        if (held_inputs && rtt_ms) CHECK(c.repeat_matches > 0 && c.repeat_matches < frames);
        if (rtt_ms >= 300) CHECK(c.stalls > 0);
        if (!faults) CHECK(side.link.ping_us() == unsigned(rtt_ms * 1000));
    }
    auto a = sides[0].peer.counts(), b = sides[1].peer.counts();
    std::printf("pattern=%s RTT=%dms faults=%d early=%d arm=%s sent=%d quiet=%d stale=%d confirmed=%d lost=%d duplicated=%d reordered=%d rewinds=%d stalls=%d max=%d "
                "replayed=%d predicted=%d first_early=%d matches=%d repeat_matches=%d rescued=%d introduced=%d both_missed=%d\n",
                held_inputs ? "holds" : "stress", rtt_ms, faults, early,
                filter ? "filter" : early ? "every" : "ignore", sent, quiet, stale, 2*frames, lost, duplicated, reordered,
                a.rewinds+b.rewinds, a.stalls+b.stalls, std::max(a.largest,b.largest),
                a.replayed+b.replayed, a.first_predictions+b.first_predictions, a.first_early+b.first_early,
                a.prediction_matches+b.prediction_matches, a.repeat_matches+b.repeat_matches,
                a.rescued+b.rescued, a.introduced+b.introduced, a.both_missed+b.both_missed);
    return a.stalls + b.stalls;
}

void compare(int rtt, bool faults) {
    Schedule off, on, filtered;
    const int stalls = run(rtt,faults,Arm::Ignore,off);
    CHECK(run(rtt,faults,Arm::Every,on) == stalls);
    CHECK(run(rtt,faults,Arm::Filter,filtered) == stalls);
    CHECK(!off.empty() && off == on && off == filtered); // every COMMIT and ACK, including duplicates
}

// Virtual microseconds order the events. Each host sees only its own clock:
// independent epochs and oscillator rates, including a 32-bit wire stamp wrap.
// No pacing controller here. A stable asymmetric route biases RTT/2 as an
// estimate of the inbound delay even when both hosts run at the correct rate.
Schedule asymmetric(int outbound, int inbound, int skew, int mask) {
    const int delay[] = {outbound, inbound};
    const int cadence[] = {period - skew, period + skew};
    const uint64_t epoch[] = {(1ULL << 32) - 2000000, 73000000};
    auto local = [&](int slot, uint64_t us) { return epoch[slot] + us * period / cadence[slot]; };
    auto on = [&](int slot) { return (mask & (1 << slot)) != 0; };
    Side sides[] = {Side(0), Side(1)};
    host::subframe::Stream streams[2];
    for (auto& side : sides) side.link.set_accept_samples(on(side.slot));
    Schedule control;
    std::multimap<uint64_t,Event> wire;
    auto send = [&](int from, uint64_t t, const Packet& packet) {
        CHECK(!packet.empty());
        if (packet.front() != mu_net::kMsgSample)
            control.push_back({t, from, 0, false, packet});
        wire.emplace(t + delay[from], Event{from, 0, packet});
    };
    auto deliver = [&](uint64_t t) {
        while (!wire.empty() && wire.begin()->first <= t) {
            auto event = wire.extract(wire.begin());
            const int to = 1 - event.mapped().from;
            const auto& bytes = event.mapped().bytes;
            Packet reply;
            CHECK(sides[to].link.on_message(bytes.data(), bytes.size(), local(to, event.key()), reply));
            if (!reply.empty()) send(to, event.key(), reply);
        }
    };

    // One sensor event 14 ms before each tick. When a side stalls, it must
    // neither overwrite the pending commitment nor sample a future frame.
    uint64_t due[] = {uint64_t(cadence[0]), uint64_t(cadence[1])};
    bool survey[] = {true, true};
    int stalls[2]{}, quiet[2]{};
    for (int events = 0; events < 12 * frames; ++events) {
        auto next = [&](int i) { return due[i] - (survey[i] ? 14000 : 0); };
        const int i = next(0) <= next(1) ? 0 : 1;
        const uint64_t t = next(i), now = local(i, t);
        deliver(t);
        auto& side = sides[i];
        const int n = side.guest.head + 1;
        const bool fresh = n <= frames && n > side.link.local_latest();
        if (survey[i]) {
            survey[i] = false;
            if (!on(i) || !fresh || n == 1) continue;
            auto transmit = [&](int target, const Bytes& pad) {
                CHECK(target == n);
                Packet message;
                side.link.build_sample(target, pad.data(), message);
                send(i, t, message);
                return true;
            };
            const auto result = streams[i].observe({1, n, uint64_t(n), now}, input(n,i), transmit);
            CHECK(result == host::subframe::Result::Sent || result == host::subframe::Result::Quiet);
            quiet[i] += result == host::subframe::Result::Quiet;
            continue;
        }
        survey[i] = true;
        due[i] += cadence[i];
        if (fresh) {
            side.commit(n);
            CHECK(streams[i].committed(1, n, input(n,i)));
        }
        Packet commit;
        side.link.build_commit(now, commit);
        send(i, t, commit);
        const int head = side.guest.head;
        CHECK(side.tick());
        stalls[i] += head < frames && head == side.guest.head;
        if (sides[0].guest.published == frames && sides[1].guest.published == frames) break;
    }
    deliver(UINT64_MAX);
    CHECK(due[0] > 2000000);
    int early = 0;
    for (auto& side : sides) {
        const int i = side.slot;
        CHECK(side.tick() && side.guest.published == frames && side.guest.state == expected(frames));
        const auto& stats = side.link.stats();
        const auto& counts = side.peer.counts();
        CHECK(!stats.gaps && !stats.conflicts && !stats.malformed && !stats.too_far_ahead);
        CHECK(side.link.peer_ack() == frames && counts.stalls == stalls[i]);
        CHECK(side.link.time_samples() == mu_net::kTimeSyncSamples && side.link.has_ping());
        const int rtt = int(int64_t(inbound + outbound) * period / cadence[i]);
        CHECK(std::abs(int(side.link.ping_us()) - rtt) <= 1);
        CHECK(stats.samples_sent + quiet[i] == (on(i) ? unsigned(frames-1) : 0u));
        CHECK((stats.samples_sent > 0) == on(i));
        const uint64_t incoming = sides[1-i].link.stats().samples_sent;
        CHECK(stats.samples_received == (on(i) ? incoming : 0));
        CHECK(stats.samples_ignored == (on(i) ? 0 : incoming));
        if (mask != 3) CHECK(!counts.early && !counts.first_early && !counts.rescued && !counts.introduced);
        early += counts.early;
        if (!skew && !stalls[0] && !stalls[1])
            CHECK(side.link.time_offset_us() == delay[1-i] - rtt/2);
        if (skew && inbound == outbound) {
            // With no path bias or stalls the frame offset must follow the
            // cadence difference over the last 30 arrivals, not the epoch.
            CHECK(!stalls[i]);
            const auto offset = side.link.time_offset_us();
            const int drift = cadence[1-i] - cadence[i];
            CHECK(std::abs(offset - drift * frames) <= std::abs(drift) * (mu_net::kTimeSyncSamples + 1));
        }
    }
    CHECK((early != 0) == (mask == 3));
    if (std::max(inbound,outbound) >= 120000) CHECK(stalls[0] + stalls[1] > 0);
    std::printf("asymmetric_us=%d/%d cadence_us=%d/%d mask=%d offset_us=%d/%d stalls=%d/%d early=%d confirmed=%d\n",
                outbound, inbound, cadence[0], cadence[1], mask, sides[0].link.time_offset_us(),
                sides[1].link.time_offset_us(), stalls[0], stalls[1], early, 2 * frames);
    return control;
}

void compare_asymmetric(int a, int b, int skew) {
    const auto baseline = asymmetric(a,b,skew,0);
    CHECK(!baseline.empty());
    for (int mask : {1,2,3}) CHECK(asymmetric(a,b,skew,mask) == baseline);
}

void blackout(int slot, bool early) {
    Side side(slot);
    side.link.set_accept_samples(early);
    mu_net::InputTransport tx;
    Packet first, revised, final, reply;
    uint64_t stamp = 0;
    auto receive = [&](const Packet& p) {
        CHECK(side.link.on_message(p.data(), p.size(), ++stamp, reply));
    };
    const int remote = 1-slot;
    tx.build_sample(1, input(1,remote).data(), first);
    tx.build_sample(1, input(1,remote,true).data(), revised);
    // Initial simulation has already consumed frame one. A late revision can change
    // the prediction, but an even later stale sample must not reverse the revision.
    side.commit(1);
    CHECK(side.tick());
    receive(first);
    CHECK(side.tick());
    CHECK(side.guest.state.hits[remote] == int(early));
    receive(revised);
    receive(first);
    receive(revised);
    CHECK(side.tick());
    CHECK(!side.guest.state.hits[remote] && side.guest.state.velocity[remote] == (early ? axis(1,remote) : 0));
    CHECK(side.peer.counts().rewinds == (early ? 2 : 0));
    for (int n = 2; n <= 8; ++n) { side.commit(n); CHECK(side.tick()); }
    for (int i = 0; i < 30; ++i) CHECK(side.tick());
    CHECK(side.guest.head == 7 && !side.guest.published && side.peer.counts().stalls == 31);
    CHECK(!side.peer.counts().first_predictions);
    for (int n = 1; n <= 8; ++n) CHECK(tx.commit(n, input(n,remote).data()));
    tx.build_commit(1, final);
    receive(final);
    CHECK(side.tick() && side.guest.published == 8 && side.peer.counts().largest == 7);
    CHECK(side.peer.counts().rewinds == (early ? 3 : 1));
    receive(final);
    receive(revised);
    CHECK(side.tick() && side.peer.counts().rewinds == (early ? 3 : 1));
    const auto& c = side.peer.counts();
    CHECK(c.first_predictions == 7 && c.first_early == (early ? 6 : 0) && c.both_missed == 7);
    CHECK(c.replayed == (early ? 9 : 7));
}

// Every cell in the prediction vs repeat-last table, with a late sample that
// flips the guess before authority arrives. The late revision must never score.
void outcomes(bool match, bool repeat) {
    Side side(0);
    mu_net::InputTransport tx;
    side.link.set_accept_samples(true);
    active = &side.guest;
    int published = 0;
    auto tick = [&] {
        CHECK(side.peer.tick(side.link, [](int,const driver::Pads&){}, [](int){},
                             [&](int n){ CHECK(n == ++published); }));
    };
    Packet p, reply;
    uint64_t stamp = 0;
    auto send = [&]{ CHECK(side.link.on_message(p.data(),p.size(),++stamp,reply)); };
    auto sample = [&](bool correct) {
        tx.build_sample(2,input(2,1,!correct).data(),p);
        send();
    };
    side.commit(1);
    CHECK(tx.commit(1,input(2,1,!repeat).data()));
    tx.build_commit(1,p);
    send();
    tick();
    CHECK(published == 1);
    side.commit(2);
    sample(match);
    tick();
    sample(!match);
    tick();
    const auto& c = side.peer.counts();
    CHECK(published == 1 && !c.first_predictions && c.replayed == 1);
    CHECK(tx.commit(2,input(2,1).data()));
    tx.build_commit(2,p);
    send();
    tick();
    send();
    tick();
    CHECK(published == 2 && c.first_predictions == 1 && c.first_early == 1);
    CHECK(c.prediction_matches == match && c.repeat_matches == repeat);
    CHECK(c.rescued == (match && !repeat) && c.introduced == (!match && repeat));
    CHECK(c.both_missed == (!match && !repeat));
    CHECK(c.replayed == 1 + int(match));
}

void toggle_samples(int slot, bool reordered, bool already_committed) {
    Side side(slot);
    auto& rx = side.link;
    mu_net::InputTransport tx;
    const int remote = 1-slot;
    Packet reply;
    uint64_t now = 0;
    auto receive = [&](const Packet& packet) {
        CHECK(rx.on_message(packet.data(), packet.size(), ++now, reply));
    };
    auto sample = [&](int n, bool wrong = false) {
        Packet packet;
        tx.build_sample(n, input(n,remote,wrong).data(), packet);
        return packet;
    };
    auto commit = [&](int n) {
        Packet packet;
        CHECK(tx.commit(n, input(n,remote).data()));
        tx.build_commit(++now, packet);
        receive(packet);
    };
    rx.set_accept_samples(true);
    side.commit(1);
    commit(1);
    CHECK(side.tick() && side.guest.published == 1);
    side.commit(2);
    const auto prior = sample(2);
    receive(prior);
    CHECK(side.tick() && side.guest.state == expected(2) && side.guest.published == 1);
    const auto later = sample(3);
    receive(later);
    rx.set_accept_samples(false);
    CHECK(!rx.accept_samples() && rx.samples().entries().empty());
    CHECK(side.tick() && side.peer.counts().rewinds == 1 && side.guest.state != expected(2));
    Bytes pad;
    CHECK(rx.remote_latest() == 1 && rx.remote_pad(1,pad.data()) && pad == input(1,remote));
    CHECK(rx.local_latest() == 2 && rx.local_pad(2,pad.data()) && pad == input(2,slot));
    const auto disabled = sample(2,true);
    receive(disabled);
    rx.set_accept_samples(true);
    receive(later);
    receive(prior);
    receive(disabled);
    CHECK(rx.samples().entries().empty() && rx.stats().samples_ignored == 4);
    // A genuinely new revision for an ambiguous target is also suppressed.
    const auto down = sample(2,true), up = sample(2);
    receive(up);
    rx.set_accept_samples(true); // idempotent
    receive(down);
    CHECK(rx.samples().entries().empty() && side.tick() && side.guest.published == 1);
    commit(2);
    CHECK(side.tick() && side.guest.published == 2 && rx.samples().judged() == 0);
    CHECK(rx.remote_pad(2,pad.data()) && pad == input(2,remote));
    constexpr int resume = 2 + mu_net::kRollbackHorizon + mu_net::kMaxInputDelay + 2;
    for (int n = 3; n < resume - 1; ++n) {
        commit(n);
        side.commit(n);
        CHECK(side.tick() && side.guest.published == n);
    }
    Packet history;
    rx.build_commit(++now,history);
    CHECK(tx.on_message(history.data(), history.size(), ++now, reply));
    // The first eligible target can retreat by one while both datagrams
    // are in flight. Never use the excluded pad, but honor its revision.
    const auto superseded = sample(resume,true);
    const auto retreat = sample(resume - 1);
    if (already_committed) commit(resume - 1);
    if (!reordered) {
        receive(superseded);
        CHECK(rx.samples().best(resume,resume-1));
    }
    receive(retreat);
    receive(superseded); // delayed first delivery or duplicate
    CHECK(rx.samples().entries().empty() && rx.samples().judged() == 0);
    if (!already_committed) commit(resume - 1);
    side.commit(resume - 1);
    CHECK(side.tick() && side.guest.published == resume - 1);
    receive(sample(resume));
    receive(retreat); // old retreat must not clear this fresh revision
    CHECK(rx.samples().best(resume,resume-1));
    auto legacy = sample(resume);
    CHECK(!legacy.empty());
    std::fill(legacy.begin()+15,legacy.end(),0);
    receive(legacy);
    CHECK(rx.samples().best(resume,resume-1));
    commit(resume);
    side.commit(resume);
    CHECK(side.tick() && side.guest.published == resume && rx.samples().judged() == 1);
    rx.set_accept_samples(false);
    rx.set_accept_samples(true);
    receive(sample(resume+1));
    CHECK(rx.samples().entries().empty() && rx.samples().judged() == 1);
}

void unseen_samples(int delay, bool legacy) {
    using namespace mu_net;
    constexpr int lead = kRollbackHorizon + kMaxInputDelay + 1;
    InputTransport tx, rx;
    Packet reply, history;
    auto sample = [&](int n) {
        Packet p;
        tx.build_sample(n,input(n,1).data(),p);
        CHECK(p.size() == kSampleSize);
        if (legacy) std::fill(p.begin()+15,p.end(),0);
        return p;
    };
    auto receive = [&](const Packet& p) {
        CHECK(rx.on_message(p.data(),p.size(),1,reply));
    };
    auto advance = [&](int n) {
        CHECK(rx.commit(n,input(n,0).data()));
        rx.build_commit(n,history);
        CHECK(tx.on_message(history.data(),history.size(),n,reply));
    };
    rx.set_accept_samples(false);
    rx.set_accept_samples(true);
    receive(sample(1));
    CHECK(rx.samples().best(1,0));
    advance(1);
    const auto unseen = sample(2);
    rx.set_accept_samples(false);
    advance(2); // the sender may continue progressing while we are opted out
    const auto delayed = sample(2 + kRollbackHorizon + delay + 1);
    Packet impossible;
    tx.build_sample(3+lead,input(3+lead,1).data(),impossible);
    CHECK(impossible.empty());
    rx.set_accept_samples(true);
    advance(3);
    rx.set_accept_samples(true);
    receive(delayed);
    receive(unseen);
    receive(sample(2+lead));
    CHECK(rx.samples().entries().empty() && rx.stats().samples_ignored == 3);
    receive(sample(3+lead));
    CHECK(rx.samples().best(3+lead,0) && rx.remote_latest() == 0);
    rx.reset(period, kGameFrameSpan);
    tx.reset(period, kGameFrameSpan);
    rx.set_accept_samples(true);
    receive(delayed);
    receive(sample(1));
    CHECK(rx.samples().best(1,0) && rx.stats().other_game == 1);
}

void history_exhausted() {
    Side side(0);
    mu_net::InputTransport tx;
    for (int n = 1; n <= mu_net::kMaxCommitHistory + 1; ++n) {
        side.commit(n);
        CHECK(tx.commit(n,input(n,1).data()));
        CHECK(side.tick() == (n <= mu_net::kMaxCommitHistory));
    }
    CHECK(side.guest.head == 7 && !side.guest.published);
    Side fresh(1);
    Packet p, reply;
    tx.build_commit(1, p);
    CHECK(fresh.link.on_message(p.data(), p.size(), 2, reply));
    CHECK(fresh.link.stats().gaps == 1 && !fresh.link.remote_latest() && !fresh.tick());
}
}

int main() {
    for (int rtt : {0,40,80,120,180,300}) compare(rtt,false);
    for (int rtt : {40,120,180,300}) compare(rtt,true);
    for (bool early : {false,true}) {
        for (int slot : {0,1}) blackout(slot,early);
        for (bool repeat : {false,true}) outcomes(early,repeat);
    }
    history_exhausted();
    for (int slot : {0,1})
        for (bool reordered : {false,true})
            for (bool committed : {false,true}) toggle_samples(slot,reordered,committed);
    for (int delay = mu_net::kMinInputDelay; delay <= mu_net::kMaxInputDelay; ++delay)
        for (bool legacy : {false,true}) unseen_samples(delay,legacy);
    std::puts("PASS unseen delayed reports, both formats, all supported delays and rematch");
    std::puts("PASS both mid-game early-input toggles and delayed duplicates");
    compare_asymmetric(40000,80000,0);
    compare_asymmetric(80000,40000,0);
    compare_asymmetric(40000,40000,6);
    compare_asymmetric(40000,40000,-6);
    compare_asymmetric(40000,120000,6);
    compare_asymmetric(120000,40000,-6);
    std::puts("PASS 24 asymmetric and clock-skew schedules across four early-input configurations");
    held_inputs = true;
    for (int rtt : {40,120,180,300}) compare(rtt,true);
    std::puts("PASS 14 three-arm schedules, 4 delayed corrections, 4 prediction outcomes and commit history exhaustion");
}
