// SPDX-License-Identifier: GPL-3.0-or-later
// One process, one simulation, one private script, ephemeral identity, IPv4 loopback only.
#include "../../net/driver_match.h"
#include "../../net/session_security.h"
#include "../../runtime/driver/script.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace mu_net;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
uint64_t micros() {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
}
void need(bool ok, const std::string& what) {
    if (!ok) { std::fprintf(stderr, "FAIL %s\n", what.c_str()); std::exit(1); }
}

struct TickTimes {
    uint64_t advance_us = 0, rewind_us = 0, stalled_us = 0, max_advance = 0, max_late = 0;
    int late_ticks = 0, late_stalls = 0;
    int rewind_stalls = 0, streak = 0, max_streak = 0;
    uint64_t rewind_stall_us = 0;

    void record(const s4net::Counters& before, const s4net::Counters& after, uint64_t cost, uint64_t late) {
        const bool stalled = after.stalls != before.stalls;
        advance_us += cost;
        if (after.rewinds != before.rewinds) rewind_us += cost;
        if (stalled) {
            stalled_us += cost;
            max_streak = std::max(max_streak, ++streak);
            if (after.rewinds != before.rewinds) {
                ++rewind_stalls;
                rewind_stall_us += cost;
            }
        } else {
            streak = 0;
        }
        if (late * 60 >= 1001000) { ++late_ticks; late_stalls += stalled; }
        max_advance = std::max(max_advance, cost);
        max_late = std::max(max_late, late);
    }
};

// Exercise exact timing boundaries without sleeping or depending on OS scheduling.
void check_times() {
    TickTimes t;
    s4net::Counters c{};
    auto tick = [&](bool rewind, bool stall, uint64_t cost, uint64_t late) {
        const auto before = c;
        c.rewinds += rewind;
        c.stalls += stall;
        t.record(before, c, cost, late);
    };
    tick(false, false, 10, 16683);
    tick(true, false, 40, 16684);
    tick(false, true, 15, 900);
    tick(true, true, 55, 20000);
    tick(false, false, 1, 0);
    need(t.advance_us == 121 && t.rewind_us == 95 && t.stalled_us == 70,
         "overlapping rewind and stall time");
    need(t.rewind_stalls == 1 && t.rewind_stall_us == 55 && t.max_streak == 2 && !t.streak,
         "stall overlap or consecutive stall tracking");
    need(t.late_ticks == 2 && t.late_stalls == 1 && t.max_late == 20000 && t.max_advance == 55,
         "late tick threshold and maximum");
}

// Delay the input channel at the receive boundary. Deliver control packets
// inside the connector callback so the verified path can be pinned there.
struct Delayed : Link {
    struct Item { uint64_t due; uint8_t channel; std::vector<uint8_t> payload; };
    PeerConnector socket;
    std::deque<Item> inbox;
    uint64_t delay_us;
    explicit Delayed(int ms) : delay_us(uint64_t(ms) * 1000) {}
    bool send(uint8_t ch, const uint8_t* p, size_t size, bool reliable) override {
        return socket.send(ch, p, size, reliable);
    }
    void poll(uint64_t now, const Receiver& receiver) override {
        socket.poll(now, [&](uint8_t ch, const uint8_t* p, size_t n) {
            if (ch == kChannelControl) { receiver(ch, p, n); return; }
            inbox.push_back({now + delay_us, ch, {p, p+n}});
        });
        while (!inbox.empty() && inbox.front().due <= now) {
            const auto& m = inbox.front();
            receiver(m.channel, m.payload.data(), m.payload.size());
            inbox.pop_front();
        }
    }
    bool connected() const override { return socket.connected(); }
    bool failed(std::string* why) const override { return socket.failed(why); }
    uint32_t generation() const override { return socket.generation(); }
    void pin_path() override { socket.pin_path(); }
    void flush() override { socket.flush(); }
};
struct Trial {
    Delayed network;
    RollbackSession session;
    driver::Script script;
    const int slot, frames, games;
    const char* image;
    const std::string mode;
    const GameplayProfile profile;

    Trial(int ms, int slot, int frames, int games, const char* image, const char* mode, GameplayProfile profile)
        : network(ms), slot(slot), frames(frames), games(games), image(image), mode(mode), profile(profile) {}

    bool setup_fault() const {
        return mode == "mismatch" || mode == "lcancel_mismatch" || mode == "profile_mismatch";
    }
    uint8_t manual_mask() const {
        if (mode == "lcancel_mismatch") return uint8_t(1u << slot);
        if (network.delay_us == 120000) return 2;
        if (network.delay_us == 80000) return 1;
        return network.delay_us == 40000 ? 3 : 0;
    }

    void refused(const char* why) {
        // Keep the socket open until both peers independently reached the
        // expected terminal state. The parent communicates no match data.
        network.flush();
        std::printf("REFUSED %s\n", why);
        std::fflush(stdout);
        need(std::getchar() == 'Q', "missing shutdown barrier");
    }

    template<class Done> void until(Done done, const char* phase) {
        const auto limit = Clock::now() + 15s;
        while (!done()) {
            session.tick();
            if (session.state() == SessionState::Failed && !setup_fault()) need(false, session.failure_text());
            need(Clock::now() < limit, std::string("timeout ") + phase + " " + session.failure_text());
            std::this_thread::sleep_for(4ms);
        }
    }
    void connect(int port, const std::string& content, const std::string& match) {
        SessionDescriptor d;
        d.build_id = std::string(kPadSchema) + S4_REVISION;
        d.players[0].present = d.players[1].present = true;
        d.players[0].name = "A";
        d.players[1].name = "B";
        need(d.profile == GameplayProfile::Legacy && d.manual_l_cancel == 0, "unexpected rules default");
        d.profile = profile;
        if (mode == "profile_mismatch") {
            // Change only the profile. Both descriptors have zero assists.
            d.profile = slot == 0 ? GameplayProfile::Legacy : GameplayProfile::Vanilla;
        } else if (profile == GameplayProfile::Legacy) {
            d.action_buffer[0] = mode == "mismatch" ? uint8_t(slot) : 3;
            d.action_buffer[1] = 10;
            d.cancel_switches = 21;
            d.manual_l_cancel = manual_mask();
        }
        need(from_hex(content.data(), content.size(), d.content_hash.data(), d.content_hash.size()) &&
             from_hex(match.data(), match.size(), d.match_id.data(), d.match_id.size()), "content or match id");
        auto other = d;
        other.protocol_version = 0x5303;
        need(!validate(other, nullptr), "old protocol accepted");
        other = d;
        other.build_id = "legacy";
        need(!validate(other, nullptr), "wrong pad schema accepted");
        other = d;
        other.action_buffer[1] = 11;
        need(!validate(other, nullptr), "unplayable action buffer accepted");
        other = d;
        other.cancel_switches = 32;
        need(!validate(other, nullptr), "reserved switch accepted");
        std::vector<uint8_t> canonical;
        auto stock = d;
        stock.profile = GameplayProfile::Vanilla;
        stock.action_buffer[0] = stock.action_buffer[1] = stock.cancel_switches = stock.manual_l_cancel = 0;
        need(validate(stock, nullptr), "stock settings refused");
        for (int fault = 0; fault < 5; ++fault) {
            auto bad = stock;
            if (fault < 2) bad.action_buffer[fault] = 1;
            if (fault == 2) bad.cancel_switches = 1;
            if (fault == 3) bad.manual_l_cancel = 1;
            if (fault == 4) bad.profile = GameplayProfile(2);
            serialize(bad, canonical);
            need(!validate(bad, nullptr) && !parse(canonical.data(), canonical.size(), other),
                 "unknown profile or assisted Vanilla accepted");
        }
        other = d;
        other.manual_l_cancel = 4;
        serialize(other, canonical);
        need(!validate(other, nullptr) && !parse(canonical.data(), canonical.size(), other), "reserved timing bit");
        serialize(d, canonical);
        need(parse(canonical.data(), canonical.size(), other) && validate(other, nullptr) &&
             other.action_buffer[1] == d.action_buffer[1] && other.action_buffer[0] == d.action_buffer[0] &&
             other.cancel_switches == d.cancel_switches && other.manual_l_cancel == d.manual_l_cancel &&
             other.profile == d.profile, "settings round trip");
        canonical[4] = 3;
        need(!parse(canonical.data(), canonical.size(), other), "prior descriptor format accepted");
        std::string why;
        need(network.socket.open(0, &why, true), "loopback bind " + why);
        std::vector<Endpoint> destinations;
        if (port) destinations.push_back({"127.0.0.1", uint16_t(port)});
        need(network.socket.connect(destinations, micros(), &why), "connect " + why);
        Bytes32 seed{};
        need(random_bytes(seed.data(), seed.size()), "identity");
        auto id = identity_from_seed(seed);
        {
            // An explicit pin must never silently override the setup's pin.
            RollbackSession probe;
            probe.set_identity(id);
            auto pinned = d;
            pinned.players[1-slot].identity_key[0] = 1;
            Bytes32 expected{};
            expected[0] = 2;
            need(!probe.start(pinned, slot, network, &expected) &&
                 probe.failure_text().find("identity conflicts") != std::string::npos,
                 "conflicting peer pins accepted or refused for the wrong reason");
        }
        session.set_identity(id);
        id.wipe();
        SessionOptions opts;
        opts.pump_thread = false;
        opts.time_sync = false;
        opts.max_games = games;
        opts.early_inputs = mode != "noearly";
        SessionCallbacks callbacks;
        callbacks.now_us = micros;
        session.configure(callbacks, opts);
        need(session.start(d, slot, network), "session start");
        std::printf("PORT %u %s %s %04x %u\n", unsigned(network.socket.local_port()), S4_REVISION,
                    profile == GameplayProfile::Legacy ? "legacy" : "vanilla",
                    unsigned(kProtocolVersion), unsigned(kDescriptorFormat));
        std::fflush(stdout);
        until([&] { return session.state() == SessionState::Failed ||
                           (session.state() == SessionState::Ready &&
                            (!opts.early_inputs || session.peer_takes_early_pads())); }, "setup");
        if (setup_fault()) {
            need(session.state() == SessionState::Failed && session.failure_text().find("match setup") != std::string::npos,
                 "wrong setup not explicitly rejected: " + session.failure_text());
            refused(mode == "profile_mismatch" ? "profile" : mode == "lcancel_mismatch" ? "lcancel" : "setup");
        } else {
            need(session.state() == SessionState::Ready, "handshake");
        }
    }

    // Synthetic landing opportunities only. Pack an event (automatic, success,
    // miss) and the current tint into one byte for every corrected input tick.
    static gameplay::Controls::Hitlag hitlag(int n) {
        // Script landing entry only on active ticks. RuntimeAdapter correctly
        // suppresses both landing transitions and action consumption in hitlag.
        if (n % 12 == 5) return {};
        return {n % 41 == 2, n % 41 == 14};
    }
    static uint32_t landing_sample(int n, gameplay::LCancel& state) {
        std::optional<float> lag;
        if (n % 12 == 5) {
            gameplay::Parameters p{};
            p.landingairn_lag = 19;
            lag = state.land(p, gameplay::Aerial::Neutral);
        }
        return landing_code(n,state.manual(),state.flash(),lag);
    }
    static uint32_t landing_code(int n, bool manual, const gameplay::LCancelFlash& tint,
                                 std::optional<float> lag) {
        need(lag.has_value() == (n % 12 == 5), "landing event presence");
        uint32_t event = 0;
        if (lag) {
            const bool green = tint.g == 1 && tint.amount > 0;
            event = !manual ? 1 : green ? 2 : 3;
            need(*lag == (event == 3 ? 19 : 9), "landing duration disagrees with flash");
        }
        if (tint.amount == 0) {
            need(event < 2, "manual landing produced no flash");
            return event;
        }
        need(manual, "automatic flash");
        const auto intensity = uint32_t(std::lround(tint.amount * 4 / .85f));
        need(intensity >= 1 && intensity <= 4, "invalid flash level");
        return event | (intensity << 2) | (tint.r == 1 ? 32u : 0u);
    }

    void play(int game) {
        need(session.descriptor().profile == profile, "profile changed before play or rematch");
        const bool legacy = profile == GameplayProfile::Legacy;
        need(driver::start(image, {}), "driver start");
        if (mode == "desync" && slot == 1) os::wr32(0x10040000, 0x42); // fixture scratch page
        need(session.local_slot() == slot, "session changed player seat");
        for (int wrong : {-1, 1-slot, 2})
            need(!std::make_unique<s4net::DriverMatch>(session, wrong)->start(), "wrong seat started");
        s4net::DriverMatch match(session, slot);
        need(match.start(), "match start");
        gameplay::RuntimeAdapter actor;
        host::LandingFeedback feedback(actor,match);
        if (legacy) {
            gameplay::MatchSetup setup{};
            setup.rules.air_dodge_speed = 3;
            for (auto& p : setup.players) {
                p.flick = .7f;
                p.stats.landingairn_lag = 19;
            }
            need(actor.start(session.descriptor(),setup), "fixture adapter");
        }
        // Formatting and blocking pipe writes are diagnostics, not simulation.
        // Hold only the fixture hashes and counters, never pixels or audio.
        struct Tick { int depth, stall; uint64_t cost, late; };
        std::vector<Tick> samples;
        samples.reserve(2 * frames + 32);
        std::vector<s4net::Completed> released;
        released.reserve(frames);
        const auto start = Clock::now();
        auto deadline = start;
        int ticks = 0, count = 0, sound[2]{};
        uint64_t serial = 0;
        auto report = [&](const os::Pad& sample) {
            using host::subframe::Result;
            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
            auto r = match.report({uint32_t(game), match.local()+1, ++serial, uint64_t(us)}, sample);
            need(r == Result::Sent || r == Result::Quiet, "early sample");
        };
        TickTimes times;
        gameplay::ButtonBuffer linear;
        gameplay::LCancel linear_landing;
        if (legacy) {
            linear_landing.configure((manual_mask() & (1u << slot)) != 0);
            need(linear.configure(slot ? 10 : 3), "local press setup");
        }
        auto consume = [](int n, gameplay::ButtonBuffer& buttons) -> uint32_t {
            gameplay::Press press;
            if (n % 4 != 0 || !buttons.take(os::PAD_A | os::PAD_B | os::PAD_X, press)) return 0;
            return press.buttons | (press.age << 4);
        };
        // Scripted guest events only. The independent linear oracle below
        // still exercises the individual controls without RuntimeAdapter.
        auto events = [&](int n, const driver::Pads&) -> std::optional<gameplay::Events> {
            need(legacy, "Legacy events used in Vanilla");
            gameplay::Events e{};
            for (int i : {0,1}) {
                e[i].present = true;
                e[i].hitlag = hitlag(n)[i];
                if (n % 4 == 0) e[i].eligible_press = os::PAD_A | os::PAD_B | os::PAD_X;
                if (n % 12 == 5) e[i].landing = gameplay::Aerial::Neutral;
            }
            return e;
        };
        auto actions = [&](int n, const gameplay::Controls& state,
                           const gameplay::Effects& effects, uint32_t& combined) {
            need(legacy, "Legacy action callback ran in Vanilla");
            const auto& s = state.switches;
            need(s.jump_grab && !s.jump_up_smash && s.glide_toss && !s.teeter_cancel && s.taunt_cancel &&
                 state.buttons[0].frames() == 3 && state.buttons[1].frames() == 10, "negotiated controls");
            combined = 0;
            for (int i = 0; i < 2; ++i) {
                need(state.l_cancel[i].manual() == bool(manual_mask() & (1u << i)), "manual timing changed");
                const auto& effect = effects[i];
                combined |= (effect.press.buttons | (effect.press.age << 4)) << (8*i);
                combined |= landing_code(n,state.l_cancel[i].manual(),effect.flash,effect.landing_lag)
                            << (16 + 8*i);
            }
            return true;
        };
        auto confirmed = [&](const s4net::Completed& f) {
            need(f.number == ++count, "nonconsecutive release");
            if (legacy) {
                const auto pad = script.at(f.number - 1).player[slot];
                linear.push(pad);
                linear_landing.push(pad, hitlag(f.number)[slot]);
                need((hitlag(f.number)[slot] ? 0 : consume(f.number, linear)) == ((f.actions >> (slot * 8)) & 255), "press history diverged");
                need(landing_sample(f.number, linear_landing) == ((f.actions >> (16 + slot * 8)) & 255),
                     "landing history diverged");
                const auto landed = feedback.take(f.number);
                need(landed && landed->players[slot] == linear_landing.flash(), "confirmed tint diverged");
            } else {
                need(!f.actions, "Legacy action leaked into Vanilla");
            }
            released.push_back(f);
        };
        auto muted = [&](sound::Device d, const int16_t*) { ++sound[d]; };
        while (match.local() < frames || !match.synced()) {
            need(Clock::now() < start + 30s + std::chrono::milliseconds(50 * frames), "match timeout");
            std::this_thread::sleep_until(deadline);
            int n = match.local();
            bool commit = n < frames && match.can_sample();
            os::Pad current = script.at(n).player[slot];
            const auto before = match.counts();
            const auto begin = Clock::now();
            const auto* input = commit ? &current : nullptr;
            const bool advanced = legacy
                ? match.advance_with_events(input, confirmed, muted, feedback, events, actions)
                : match.advance(input, confirmed, muted);
            if (!advanced) {
                auto c = session.counters();
                if (mode == "desync" && c.desync && c.checksum_mismatches) {
                    refused("state");
                    return;
                }
                need(false, "exchange at " + std::to_string(n) + " " + session.failure_text());
            }
            const uint64_t cost = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - begin).count();
            const uint64_t late = std::chrono::duration_cast<std::chrono::microseconds>(begin - deadline).count();
            times.record(before, match.counts(), cost, late);
            samples.push_back({match.counts().replayed - before.replayed,
                               match.counts().stalls - before.stalls, cost, late});
            deadline = start + std::chrono::microseconds(++ticks * 1001000LL / 60);
            std::this_thread::sleep_until(deadline - 10ms);
            session.tick();
            if (match.local() < frames && match.can_sample() && mode != "noearly") {
                // The device sample can change before the commit boundary.
                auto sample = script.at(match.local()).player[slot];
                if (match.local() % 53 == 0) sample.left_x = sample.left_x > 0 ? -0.9f : 0.9f;
                if (match.local() % 12 == 4) sample.buttons ^= os::PAD_ZR;
                report(sample);
            }
            std::this_thread::sleep_until(deadline - 4ms);
            session.tick();
            if (match.local() < frames && match.can_sample() && mode != "noearly")
                report(script.at(match.local()).player[slot]);
        }
        const uint64_t elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        need(mode != "desync", "injected divergence missed");
        need(count == frames && sound[0] == sound[1] && sound[0] >= 5 * count, "incomplete playback");
        // Fixture result. Nothing is written to any online outbox.
        std::array<uint8_t, kGameEndPayloadSize> payload{};
        for (int i = 0; i < 4; ++i) {
            payload[4-i] = uint8_t(frames >> (8*i));
            payload[8-i] = uint8_t(game >> (8*i));
        }
        payload[13] = 0xff; // draw
        payload[14] = 1;
        session.on_game_end(payload.data(), payload.size());
        GameResult result;
        until([&] { return session.result(result) && result.peer_agreement >= 0 &&
                          (game == games || session.next_game() == NextGame::Agreed); }, "result");
        if (game == games)
            until([&] { return !network.socket.reliable_pending(); }, "reliable result acknowledgement");
        const auto c = session.counters();
        const auto& r = match.counts();
        need(result.peer_agreement == 1 && result.transcript_complete && result.transcript_frames == frames &&
             result.frame_length == uint32_t(frames) && result.game_index == uint32_t(game) &&
             !result.desync && !result.disconnected && c.checksums_compared && !c.checksum_mismatches &&
             !c.messages_malformed && !c.packets_rejected && !c.transport.conflicts && !c.transport.gaps &&
             (mode == "noearly" ? !c.transport.samples_received : c.transport.samples_received > 0), "session counters");
        const auto mask = session.descriptor().manual_l_cancel;
        need(mask == (legacy ? manual_mask() : 0), "landing settings changed");
        need(r.first_predictions <= count && r.first_predictions <= r.speculative &&
             r.first_early <= r.first_predictions && r.first_early <= r.early &&
             r.rescued + r.introduced <= r.first_early &&
             r.prediction_matches >= r.rescued && r.repeat_matches >= r.introduced &&
             r.prediction_matches + r.introduced + r.both_missed == r.first_predictions &&
             r.repeat_matches + r.rescued + r.both_missed == r.first_predictions &&
             (mode != "noearly" || !r.early), "inconsistent confirmed predictions");
        for (const auto& f : released) {
            auto h = f.hashes;
            std::printf("H %d %d %u %016llX %016llX %016llX %016llX %08X\n", game, f.number - 1,
                        f.pictures, (unsigned long long)h.memory, (unsigned long long)h.threads,
                        (unsigned long long)h.drawn, (unsigned long long)h.heard, f.actions);
        }
        int tick = 0;
        for (const auto& t : samples)
            std::printf("T %d %d %d %d %llu %llu\n", game, ++tick, t.depth, t.stall,
                        (unsigned long long)t.cost, (unsigned long long)t.late);
        std::printf("DONE %d %d %d %d %d %d %d %llu %llu %u %d %d %llu %llu %llu %llu %llu %d %d %llu "
                    "%d %d %d %d %d %d %d %d %d %d %llu %d %s %s\n",
                    game, count, r.rewinds, r.replayed,
                    r.largest, r.stalls, r.early, (unsigned long long)c.checksums_compared,
                    (unsigned long long)c.transport.samples_received, c.ping_us, sound[0],
                    ticks, (unsigned long long)elapsed_us, (unsigned long long)times.advance_us,
                    (unsigned long long)times.rewind_us, (unsigned long long)times.stalled_us, (unsigned long long)times.max_advance,
                    times.late_ticks, times.late_stalls, (unsigned long long)times.max_late,
                    int(mask), r.speculative, r.first_predictions, r.first_early, r.prediction_matches,
                    r.repeat_matches, r.rescued, r.introduced, r.both_missed,
                    times.rewind_stalls, (unsigned long long)times.rewind_stall_us, times.max_streak,
                    to_hex(result.transcript_digest.data(), 32).c_str(), to_hex(result.match_id.data(), 16).c_str());
        std::fflush(stdout);
        if (game < games) need(session.begin_next_game(), "rematch");
    }
};
} // namespace

int main(int argc, char** argv) {
    check_times();
    if (argc != 11 && argc != 12) return 2;
    const std::string profile = argc == 12 ? argv[11] : "legacy";
    if (profile != "legacy" && profile != "vanilla") return 2;
    int slot = std::atoi(argv[3]), port = std::atoi(argv[4]), delay = std::atoi(argv[5]);
    int frames = std::atoi(argv[6]), games = std::atoi(argv[7]);
    if (slot < 0 || slot > 1 || port < 0 || port > 65535 ||
        delay < 0 || delay > 120 || frames < 16 || frames > 10000 || games < 1 || games > 5) return 2;
    Trial trial(delay, slot, frames, games, argv[1], argv[8],
                profile == "legacy" ? GameplayProfile::Legacy : GameplayProfile::Vanilla);
    std::string why;
    need(trial.script.read(argv[2], why) && !trial.script.changes.empty(), "input script");
    for (const auto& c : trial.script.changes) need(c.player == slot, "remote data in local script");
    trial.connect(port, argv[9], argv[10]);
    if (!trial.setup_fault())
        for (int game = 1; game <= games; ++game) trial.play(game);
    return 0;
}
