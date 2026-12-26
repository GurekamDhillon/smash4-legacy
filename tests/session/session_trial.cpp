// SPDX-License-Identifier: GPL-3.0-or-later
// One process, one simulation, one private script, ephemeral identity, IPv4 loopback only.
#include "../../net/driver_match.h"
#include "../../net/session_security.h"
#include "../../runtime/driver/script.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
#include <thread>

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

    Trial(int ms, int slot, int frames, int games, const char* image, const char* mode)
        : network(ms), slot(slot), frames(frames), games(games), image(image), mode(mode) {}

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
            if (session.state() == SessionState::Failed && mode != "mismatch") need(false, session.failure_text());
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
        d.action_buffer[0] = mode == "mismatch" ? uint8_t(slot) : 3;
        d.action_buffer[1] = 10;
        d.cancel_switches = 21;
        need(from_hex(content.data(), content.size(), d.content_hash.data(), d.content_hash.size()) &&
             from_hex(match.data(), match.size(), d.match_id.data(), d.match_id.size()), "content or match id");
        auto other = d;
        other.protocol_version = 1;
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
        serialize(d, canonical);
        need(parse(canonical.data(), canonical.size(), other) && validate(other, nullptr) &&
             other.action_buffer[1] == 10 && other.action_buffer[0] == d.action_buffer[0] &&
             other.cancel_switches == 21, "settings round trip");
        std::string why;
        need(network.socket.open(0, &why, true), "loopback bind " + why);
        std::vector<Endpoint> destinations;
        if (slot) destinations.push_back({"127.0.0.1", uint16_t(port)});
        need(network.socket.connect(destinations, micros(), &why), "connect " + why);
        Bytes32 seed{};
        need(random_bytes(seed.data(), seed.size()), "identity");
        auto id = identity_from_seed(seed);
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
        std::printf("PORT %u %s\n", unsigned(network.socket.local_port()), S4_REVISION);
        std::fflush(stdout);
        until([&] { return session.state() == SessionState::Failed ||
                           (session.state() == SessionState::Ready &&
                            (!opts.early_inputs || session.peer_takes_early_pads())); }, "setup");
        if (mode == "mismatch") {
            need(session.state() == SessionState::Failed && session.failure_text().find("match setup") != std::string::npos,
                 "wrong setup not explicitly rejected: " + session.failure_text());
            refused("setup");
        } else {
            need(session.state() == SessionState::Ready, "handshake");
        }
    }

    void play(int game) {
        need(driver::start(image, {}), "driver start");
        if (mode == "desync" && slot == 1) os::wr32(0x10040000, 0x42); // fixture scratch page
        s4net::DriverMatch match(session, slot);
        need(match.start(), "match start");
        const auto start = Clock::now();
        auto deadline = start;
        int ticks = 0, count = 0, sound[2]{};
        gameplay::ButtonBuffer linear;
        need(linear.configure(slot ? 10 : 3), "local press setup");
        auto consume = [](int n, gameplay::ButtonBuffer& buttons) -> uint32_t {
            gameplay::Press press;
            if (n % 4 != 0 || !buttons.take(os::PAD_A | os::PAD_B | os::PAD_X, press)) return 0;
            return press.buttons | (press.age << 4);
        };
        auto actions = [&](int n, gameplay::Controls& state) {
            const auto& s = state.switches;
            need(s.jump_grab && !s.jump_up_smash && s.glide_toss && !s.teeter_cancel && s.taunt_cancel &&
                 state.buttons[0].frames() == 3 && state.buttons[1].frames() == 10, "negotiated controls");
            return consume(n, state.buttons[0]) | (consume(n, state.buttons[1]) << 8);
        };
        auto confirmed = [&](const s4net::Completed& f) {
            need(f.number == ++count, "nonconsecutive release");
            linear.push(script.at(f.number - 1).player[slot]);
            need(consume(f.number, linear) == ((f.actions >> (slot * 8)) & 255), "press history diverged");
            auto h = f.hashes;
            std::printf("H %d %d %u %016llX %016llX %016llX %016llX\n", game, f.number - 1,
                        f.pictures, (unsigned long long)h.memory, (unsigned long long)h.threads,
                        (unsigned long long)h.drawn, (unsigned long long)h.heard);
        };
        auto muted = [&](sound::Device d, const int16_t*) { ++sound[d]; };
        while (match.local() < frames || !match.synced()) {
            need(Clock::now() < start + 30s + std::chrono::milliseconds(50 * frames), "match timeout");
            std::this_thread::sleep_until(deadline);
            int n = match.local();
            bool commit = n < frames && match.can_sample();
            os::Pad current = script.at(n).player[slot];
            if (!match.advance(commit ? &current : nullptr, confirmed, muted, actions)) {
                auto c = session.counters();
                if (mode == "desync" && c.desync && c.checksum_mismatches) {
                    refused("state");
                    return;
                }
                need(false, "exchange at " + std::to_string(n) + " " + session.failure_text());
            }
            deadline = start + std::chrono::microseconds(++ticks * 1001000LL / 60);
            std::this_thread::sleep_until(deadline - 10ms);
            session.tick();
            if (match.local() < frames && match.can_sample() && mode != "noearly") {
                // The device sample can change before the commit boundary.
                auto sample = script.at(match.local()).player[slot];
                if (match.local() % 53 == 0) sample.left_x = sample.left_x > 0 ? -0.9f : 0.9f;
                need(match.provisional(sample), "early sample");
            }
            std::this_thread::sleep_until(deadline - 4ms);
            session.tick();
        }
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
        std::printf("DONE %d %d %d %d %d %d %d %llu %llu %u %d %s %s\n", game, count, r.rewinds, r.replayed,
                    r.largest, r.stalls, r.early, (unsigned long long)c.checksums_compared,
                    (unsigned long long)c.transport.samples_received, c.ping_us, sound[0],
                    to_hex(result.transcript_digest.data(), 32).c_str(), to_hex(result.match_id.data(), 16).c_str());
        std::fflush(stdout);
        if (game < games) need(session.begin_next_game(), "rematch");
    }
};
} // namespace

int main(int argc, char** argv) {
    if (argc != 11) return 2;
    int slot = std::atoi(argv[3]), port = std::atoi(argv[4]), delay = std::atoi(argv[5]);
    int frames = std::atoi(argv[6]), games = std::atoi(argv[7]);
    if (slot < 0 || slot > 1 || port < 0 || port > 65535 || (slot == 0) != (port == 0) ||
        delay < 0 || delay > 120 || frames < 16 || frames > 10000 || games < 1 || games > 5) return 2;
    Trial trial(delay, slot, frames, games, argv[1], argv[8]);
    std::string why;
    need(trial.script.read(argv[2], why) && !trial.script.changes.empty(), "input script");
    for (const auto& c : trial.script.changes) need(c.player == slot, "remote data in local script");
    trial.connect(port, argv[9], argv[10]);
    if (trial.mode != "mismatch")
        for (int game = 1; game <= games; ++game) trial.play(game);
    return 0;
}
