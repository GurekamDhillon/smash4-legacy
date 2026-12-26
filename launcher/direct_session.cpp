// SPDX-License-Identifier: GPL-3.0-or-later
// Headless scripted peer. Only normalized local pad samples cross the wire.
#include "direct_session.h"
#include "../net/driver_match.h"
#include "../runtime/driver/script.h"
#include "monocypher.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

namespace launcher {
using namespace mu_net;
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

bool image_digest(const char* path, Bytes32& digest) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return false;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    crypto_blake2b_ctx hash;
    crypto_blake2b_init(&hash, digest.size());
    std::array<uint8_t, 32768> block;
    while (stream.read(reinterpret_cast<char*>(block.data()), block.size()) || stream.gcount())
        crypto_blake2b_update(&hash, block.data(), size_t(stream.gcount()));
    crypto_blake2b_final(&hash, digest.data());
    return stream.eof() && !stream.bad() && fs::file_size(path, error) > 0 && !error;
}

// Matches the canonical, little-endian records calculated independently by
// tests/session/direct_session.py from a two-pad offline driver trace.
struct Confirmations {
    crypto_blake2b_ctx hash;
    std::vector<uint8_t> record;
    int count = 0;
    bool progressing = true;
    Confirmations() { crypto_blake2b_init(&hash, 32); }
    void append(const s4net::Completed& frame) {
        // tests/driver/guest.c swaps exactly once per tick. Other runnable OS
        // threads can advance the driver clock even if the guest is stuck.
        if (frame.number != ++count || frame.pictures != uint32_t(count)) progressing = false;
        record.clear();
        Writer w(record);
        w.u32(frame.number - 1);
        w.u32(frame.pictures);
        w.u64(frame.hashes.memory);
        w.u64(frame.hashes.threads);
        w.u64(frame.hashes.drawn);
        w.u64(frame.hashes.heard);
        crypto_blake2b_update(&hash, record.data(), record.size());
    }
    std::string finish() {
        Bytes32 digest;
        crypto_blake2b_final(&hash, digest.data());
        return to_hex(digest.data(), digest.size());
    }
};

// A draw marks the end of the agreed input window. No match result is
// submitted to a server. Keep pumping until both peers have signed off.
bool conclude(RollbackSession& session, PeerConnector& link, int frames, int game,
              bool rematch, GameResult& result) {
    std::array<uint8_t, kGameEndPayloadSize> payload{};
    for (int i = 0; i < 4; ++i) {
        payload[4-i] = uint8_t(frames >> (8*i));
        payload[8-i] = uint8_t(game >> (8*i));
    }
    payload[13] = 0xff;
    payload[14] = 1;
    session.on_game_end(payload.data(), payload.size());
    const auto deadline = Clock::now() + 12s;
    while (Clock::now() < deadline) {
        session.tick();
        if (session.state() == SessionState::Failed) return false;
        if (session.result(result) && result.peer_agreement >= 0) {
            if (result.peer_agreement != 1) return false;
            link.flush();
            if (rematch ? session.next_game() == NextGame::Agreed : !link.reliable_pending())
                return result.transcript_complete && result.transcript_frames == frames &&
                    result.frame_length == uint32_t(frames) && result.game_index == uint32_t(game) &&
                    !result.desync && !result.disconnected;
        }
        std::this_thread::sleep_for(2ms);
    }
    return false;
}

int fail(int code, const char* reason) {
    std::fprintf(stderr, "Peer simulation stopped. %s\n", reason);
    return code;
}
} // namespace

bool Simulation::prepare(SessionDescriptor& d, int slot) {
    std::error_code error;
    driver::Script input;
    std::string why;
    if (!fs::is_regular_file(script, error) || fs::file_size(script, error) > 4 * 1024 * 1024 ||
        error || !input.read(script, why) || input.changes.empty() || input.changes.front().frame)
        return false;
    local.clear();
    local.reserve(frames);
    for (size_t i = 0; i < input.changes.size(); ++i) {
        const auto& change = input.changes[i];
        const auto end = i + 1 == input.changes.size() ? frames : input.changes[i+1].frame;
        if (change.player != slot || change.frame >= end || end > frames) return false;
        local.resize(size_t(end), change.pad);
    }
    // Signed into the same descriptor as the gameplay profile, revision and
    // image. Never hash the same script for both peers: they own different slots.
    d.rules_profile = 0x53000000u | (uint32_t(stress) << 23) | (uint32_t(games) << 16) | frames;
    return image_digest(image, d.content_hash);
}

int Simulation::run(RollbackSession& session, PeerConnector& link, FaultLink& test_link, int slot,
                    GameplayProfile profile) const {
    std::ostringstream reply;
    reply << "{\"status\":\"simulated\",\"profile\":\""
          << (profile == GameplayProfile::Legacy ? "legacy" : "vanilla")
          << "\",\"slot\":" << slot << ",\"playable\":false,\"games\":[";
    for (int game = 1; game <= games; ++game) {
        Bytes32 current;
        if (session.descriptor().profile != profile || !image_digest(image, current) ||
            current != session.descriptor().content_hash || !driver::start(image, {}))
            return fail(5, "Local driver setup failed or the image changed.");
        s4net::DriverMatch match(session, slot);
        if (!match.start()) return fail(5, "Driver could not start the negotiated session.");
        Confirmations output;
        const auto dropped = test_link.dropped, reordered = test_link.reordered;
        if (stress) test_link.set_plan({1, 150, 0, 450, 3, false});
        const auto start = Clock::now();
        const auto timeout = start + 30s + std::chrono::milliseconds(100 * frames);
        auto next = start;
        int ticks = 0;
        while (match.local() < frames || !match.synced()) {
            if (Clock::now() >= timeout) return fail(6, "Timed out waiting for confirmed frames.");
            std::this_thread::sleep_until(next);
            const int n = match.local();
            // Let delayed packets drain before the final commit and rematch.
            if (stress && n + 8 >= frames) test_link.set_plan({});
            const auto* sample = n < frames && match.can_sample() ? &local[n] : nullptr;
            if (!match.advance(sample, [&](const s4net::Completed& f) { output.append(f); },
                               [](sound::Device, const int16_t*) {}))
                return fail(6, "Input exchange, state comparison or driver step failed.");
            if (!output.progressing) return fail(6, "Synthetic guest stopped producing ordered frames.");
            next = start + std::chrono::microseconds(++ticks * 1001000LL / 60);
            std::this_thread::sleep_until(next - 10ms);
            session.tick();
            if (match.local() < frames && match.can_sample() && !match.provisional(local[match.local()]))
                return fail(6, "Could not send the next provisional sample.");
            std::this_thread::sleep_until(next - 4ms);
            session.tick();
        }
        GameResult result{};
        if (output.count != frames ||
            !conclude(session, link, frames, game, game < games, result))
            return fail(7, "Peers did not agree on the complete input transcript.");
        const auto c = session.counters();
        const auto& r = match.counts();
        if (!c.checksums_compared || c.checksum_mismatches || c.messages_malformed ||
            c.packets_rejected || c.transport.conflicts || c.transport.gaps)
            return fail(7, "Incomplete checksums or inconsistent input history.");
        if (game > 1) reply << ',';
        reply << "{\"number\":" << game << ",\"frames\":" << frames
              << ",\"confirmed\":" << output.count << ",\"acknowledged\":" << match.acknowledged()
              << ",\"checksums\":" << c.checksums_compared << ",\"rewinds\":" << r.rewinds
              << ",\"replayed\":" << r.replayed << ",\"depth\":" << r.largest
              << ",\"stalls\":" << r.stalls << ",\"speculative\":" << r.speculative
              << ",\"early\":" << r.early << ",\"samples\":" << c.transport.samples_received
              << ",\"dropped\":" << test_link.dropped - dropped
              << ",\"reordered\":" << test_link.reordered - reordered
              << ",\"agreement\":true,\"state_digest\":\"" << output.finish()
              << "\",\"transcript\":\"" << to_hex(result.transcript_digest.data(), 32) << "\"}";
        if (game < games && !session.begin_next_game()) return fail(7, "Rematch refused.");
    }
    session.stop();
    reply << "]}";
    std::puts(reply.str().c_str());
    return 0;
}
} // namespace launcher
