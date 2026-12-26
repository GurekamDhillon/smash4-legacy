// SPDX-License-Identifier: GPL-3.0-or-later
// One bounded pre-match exchange. No gameplay, lobby, relay or discovery.
#include "../net/rollback_session.h"
#include "monocypher.h"
#include <charconv>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
using namespace mu_net;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Options {
    Endpoint peer;
    uint16_t port = 0;
    int slot = -1;
    GameplayProfile profile = GameplayProfile::Legacy;
    bool loopback = false;
};

bool number(std::string_view text, uint16_t& out) {
    if (text.empty() || (text.size() > 1 && text.front() == '0')) return false;
    auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, out);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool endpoint(std::string_view text, Options& opts) {
    const auto split = text.find(':');
    if (split == text.npos || !number(text.substr(split+1), opts.peer.port) || !opts.peer.port)
        return false;
    auto ip = text.substr(0, split);
    opts.peer.address = ip;
    if (opts.loopback) return ip == "127.0.0.1" && opts.port != opts.peer.port;
    uint16_t octets[4]{};
    for (int i = 0; i < 4; ++i) {
        const auto dot = ip.find('.');
        if ((dot == ip.npos) != (i == 3) || !number(ip.substr(0, dot), octets[i]) || octets[i] > 255)
            return false;
        if (i < 3) ip.remove_prefix(dot+1);
    }
    // Conservative unicast subset. Loopback requires the separate local mode.
    return octets[0] > 0 && octets[0] < 224 && octets[0] != 127 &&
           octets[3] != 0 && octets[3] != 255;
}

bool parse_args(int argc, char** argv, Options& opts) {
    if (argc != 10) return false;
    std::string_view peer;
    bool mode = false, profile = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view key = argv[i];
        if (key == "--loopback" || key == "--direct") {
            if (mode) return false;
            mode = true;
            opts.loopback = key == "--loopback";
            continue;
        }
        if (++i == argc) return false;
        const std::string_view value = argv[i];
        if (key == "--slot" && opts.slot < 0 && (value == "0" || value == "1")) {
            opts.slot = value == "1";
        } else if (key == "--profile" && !profile && (value == "legacy" || value == "vanilla")) {
            profile = true;
            opts.profile = value == "legacy" ? GameplayProfile::Legacy : GameplayProfile::Vanilla;
        } else if (key == "--peer" && peer.empty()) {
            peer = value;
        } else if (key == "--port" && !opts.port) {
            if (!number(value, opts.port) || !opts.port) return false;
        } else return false;
    }
    return profile && mode && opts.slot >= 0 && opts.port && endpoint(peer, opts);
}

// An invitation is 32 freshly random bytes, hex-encoded by the launcher.
// Accept only a redirected line so that no terminal can echo the secret.
bool invitation(Bytes32& key) {
#ifdef _WIN32
    if (_isatty(_fileno(stdin))) return false;
#else
    if (isatty(fileno(stdin))) return false;
#endif
    char text[67]{};
    const bool ok = std::fgets(text, sizeof text, stdin) &&
        (std::strcmp(text+64, "\n") == 0 || std::strcmp(text+64, "\r\n") == 0) &&
        from_hex(text, 64, key.data(), key.size()) && !all_zero(key);
    crypto_wipe(text, sizeof text);
    return ok;
}

// Both holders can derive the two temporary participant identities. No
// long-term account key or invitation bytes go in the descriptor. The
// existing session handshake creates fresh ephemeral keys for every run.
void derive(const Bytes32& invite, std::string_view label, uint8_t* bytes, size_t size) {
    crypto_blake2b_keyed(bytes, size, invite.data(), invite.size(),
                        reinterpret_cast<const uint8_t*>(label.data()), label.size());
}

uint64_t micros() {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
}

int run(const Options& opts) {
    Bytes32 invite{};
    if (!invitation(invite)) {
        crypto_wipe(invite.data(), invite.size());
        std::fputs("Expected a private invitation on redirected stdin (64 hex digits and newline).\n", stderr);
        return 2;
    }
    SessionDescriptor descriptor;
    descriptor.profile = opts.profile;
    descriptor.build_id = std::string(kPadSchema) + S4_REVISION;
    // This preflight has no game image. Leave content_hash unset.
    derive(invite, "s4/direct/preflight/match/v1", descriptor.match_id.data(), descriptor.match_id.size());
    PeerConnector link;
    RollbackSession session;
    SessionOptions config;
    config.pump_thread = false;
    SessionCallbacks callbacks;
    callbacks.now_us = micros;
    session.configure(callbacks, config);
    for (int slot = 0; slot < 2; ++slot) {
        Bytes32 seed{};
        derive(invite, slot ? "s4/direct/preflight/1/v1" : "s4/direct/preflight/0/v1",
               seed.data(), seed.size());
        auto participant = identity_from_seed(seed);
        crypto_wipe(seed.data(), seed.size());
        auto& player = descriptor.players[slot];
        player.present = true;
        player.name = slot ? "P2" : "P1";
        player.identity_key = participant.public_key;
        if (slot == opts.slot) session.set_identity(participant);
        participant.wipe();
    }
    crypto_wipe(invite.data(), invite.size());
    if (std::string_view(S4_REVISION).empty() || std::string_view(S4_REVISION) == "unknown" ||
        !validate(descriptor, nullptr) || !link.open(opts.port, nullptr, opts.loopback) ||
        !link.connect_exact(opts.peer, micros(), nullptr) ||
        !session.start(descriptor, opts.slot, link, &descriptor.players[1-opts.slot].identity_key)) {
        std::fputs("Could not initialize Direct Connect. Check the local UDP port and build.\n", stderr);
        return 3;
    }

    const auto deadline = Clock::now() + 10s;
    auto ack = Clock::time_point::max();
    while (Clock::now() < deadline) {
        session.tick();
        // INFO is sent only after the peer accepts our matching descriptor.
        // Its authenticated revision-2 advertisement proves remote Ready.
        // No input is requested or sent. Keep servicing reliable acks briefly.
        if (session.state() == SessionState::Ready && session.peer_takes_early_pads()) {
            if (ack == Clock::time_point::max()) ack = Clock::now();
            link.flush();
            if (!link.reliable_pending() && Clock::now() - ack >= 200ms) break;
        }
        if (session.state() == SessionState::Failed) break;
        std::this_thread::sleep_for(4ms);
    }
    const bool agreed = ack != Clock::time_point::max();
    session.stop();
    if (!agreed) {
        std::fputs("Peer did not confirm. Check the invitation, opposite slots, build, profile and endpoint.\n", stderr);
        return 4;
    }
    std::printf("{\"status\":\"acknowledged\",\"profile\":\"%s\",\"slot\":%d,\"playable\":false}\n",
                opts.profile == GameplayProfile::Legacy ? "legacy" : "vanilla", opts.slot);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    Options opts;
    if (!parse_args(argc, argv, opts)) {
        std::fputs("Usage: s4_direct --profile legacy|vanilla --slot 0|1 --port N --peer IPv4:port "
                   "--loopback|--direct\n", stderr);
        return 2;
    }
    return run(opts);
}
