// SPDX-License-Identifier: GPL-3.0-or-later
// Exact-endpoint setup shared by the preflight and scripted session targets.
#include "../net/rollback_session.h"
#ifdef S4_DIRECT_SESSION
#include "direct_session.h"
#endif
#ifndef S4_DIRECT_ARGS_ONLY
#include "monocypher.h"
#endif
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
#ifdef S4_DIRECT_SESSION
    launcher::Simulation simulation;
#endif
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
#ifdef S4_DIRECT_SESSION
    bool session = false;
    auto& sim = opts.simulation;
#ifdef S4_DIRECT_TITLE
    bool delay_set = false;
#endif
#else
    if (argc != 10) return false;
#endif
    std::string_view peer;
    bool mode = false, profile = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view key = argv[i];
#ifdef S4_DIRECT_SESSION
        if (key == "--session" && !session) { session = true; continue; }
        if (key == "--stress" && !sim.stress) { sim.stress = true; continue; }
        if (key == "--overlap-input" && !sim.overlap_input) { sim.overlap_input = true; continue; }
#ifdef S4_DIRECT_TITLE
        if (key == "--full-ticks" && !sim.full_ticks) { sim.full_ticks = true; continue; }
        if (key == "--gesture-probe" && !sim.gesture_probe) { sim.gesture_probe = true; continue; }
        if (key == "--legacy-landing-pilot" && !sim.legacy_landing_pilot) {
            sim.legacy_landing_pilot = true;
            continue;
        }
#endif
        if (key == "--synthetic-pads" && !sim.synthetic_pads) { sim.synthetic_pads = true; continue; }
#endif
        if (key == "--loopback" || key == "--direct") {
            if (mode) return false;
            mode = true;
            opts.loopback = key == "--loopback";
            continue;
        }
        if (++i == argc) return false;
        const std::string_view value = argv[i];
        if (value.empty()) return false;
#ifdef S4_DIRECT_SESSION
        if (key == "--image" && !sim.image) { sim.image = argv[i]; continue; }
#ifdef S4_DIRECT_TITLE
        if (key == "--game" && !sim.game_root) { sim.game_root = argv[i]; continue; }
        if (key == "--delay-ms" && !delay_set) {
            if (!number(value, sim.delay_ms) || sim.delay_ms > 120 || sim.delay_ms % 40) return false;
            delay_set = true;
            continue;
        }
#endif
        if (key == "--script" && !sim.script) { sim.script = argv[i]; continue; }
#ifdef _WIN32
        if (key == "--xinput-port" && sim.xinput_port < 0) {
            uint16_t port = 0;
            if (!number(value, port) || port < 1 || port > 4) return false;
            sim.xinput_port = port - 1;
            continue;
        }
#endif
        if (key == "--frames" && !sim.frames) {
            if (!number(value, sim.frames) || sim.frames < 16) return false;
#ifndef S4_DIRECT_TITLE
            if (sim.frames > 10000) return false;
#endif
            continue;
        }
        if (key == "--games" && !sim.games) {
            if (!number(value, sim.games) || !sim.games || sim.games > 5) return false;
            continue;
        }
#endif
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
#ifdef S4_DIRECT_SESSION
    const bool native = sim.xinput_port >= 0;
#ifdef S4_DIRECT_TITLE
    if (sim.overlap_input && sim.full_ticks) return false;
    // Overlap is negotiated in rules_profile. Only unmodified recordings
    // may use it over a direct link. Never forward diagnostic gestures.
    if (!opts.loopback && (sim.gesture_probe || !sim.script)) return false;
    if (sim.gesture_probe && (!sim.overlap_input || native || !sim.script || sim.stress)) return false;
#if defined(S4_TITLE_OUTPUT_TEST) || defined(S4_TITLE_CPU)
    if (!opts.loopback || native) return false;
#endif
    // A recorded direct peer uses the same negotiated receive queue as
    // loopback. Stress, hardware and diagnostic gestures remain local.
    if (sim.delay_ms && sim.stress) return false;
    SessionDescriptor title{};
    title.profile = opts.profile;
    if (!sim.game_root || !sim.accepts_title(title) || (sim.legacy_landing_pilot && opts.loopback)) return false;
#else
    if (sim.overlap_input && (!opts.loopback || !(native || sim.synthetic_pads))) return false;
#endif
    if (!session || !sim.image || bool(sim.script) + sim.synthetic_pads + native != 1 ||
        !sim.frames || !sim.games || ((sim.stress || native) && !opts.loopback)) return false;
#endif
    return profile && mode && opts.slot >= 0 && opts.port && endpoint(peer, opts);
}
} // namespace

// The parser test links neither the transport nor an executable guest.
#ifndef S4_DIRECT_ARGS_ONLY
namespace {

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

bool acknowledge(RollbackSession& session, PeerConnector& link, bool use_early) {
    const auto deadline = Clock::now() + 10s;
    while (Clock::now() < deadline) {
        session.tick();
        // INFO follows a verified descriptor on the ordered channel. Require
        // both its receipt and acknowledgement of our own reliable messages.
        if (session.state() == SessionState::Ready &&
            (use_early ? session.peer_takes_early_pads() : session.peer_info_received())) {
            link.flush();
            if (!link.reliable_pending()) return true;
        }
        if (session.state() == SessionState::Failed) break;
        std::this_thread::sleep_for(4ms);
    }
    return false;
}

// Only a closing peer needs this grace period. A running peer continues to
// pump the same connection in DriverMatch. Never delay driver validation here:
// a peer rejecting its own image can send BYE while we are processing acks.
void finish_setup(RollbackSession& session) {
    const auto deadline = Clock::now() + 200ms;
    while (session.state() == SessionState::Ready && Clock::now() < deadline) {
        session.tick();
        std::this_thread::sleep_for(4ms);
    }
    session.stop();
}

int run(Options& opts) {
    SessionDescriptor descriptor;
    descriptor.profile = opts.profile;
    descriptor.build_id = std::string(kPadSchema) + S4_REVISION;
#ifdef S4_DIRECT_SESSION
    if (!opts.simulation.prepare(descriptor, opts.slot)) {
#ifdef S4_DIRECT_TITLE
        std::fputs("Expected the pinned image, complete US title and local slot input. No partial mode.\n", stderr);
#else
        std::fputs("Expected a readable fixture image and one valid input source for this slot.\n", stderr);
#endif
        return 2;
    }
#endif
#ifdef S4_DIRECT_TITLE
    std::fputs("S4_TITLE_READY\n", stderr);
    std::fflush(stderr);
#endif
    Bytes32 invite{};
    if (!invitation(invite)) {
        crypto_wipe(invite.data(), invite.size());
        std::fputs("Expected a private invitation on redirected stdin (64 hex digits and newline).\n", stderr);
        return 2;
    }
    derive(invite, "s4/direct/preflight/match/v1", descriptor.match_id.data(), descriptor.match_id.size());
    PeerConnector link;
#ifdef S4_DIRECT_SESSION
    FaultLink test_link(link, {uint32_t(opts.slot + 1)});
#ifdef S4_DIRECT_TITLE
    InputDelay delay(link, uint64_t(opts.simulation.delay_ms) * 1000);
    Link& transport = opts.simulation.delay_ms ? static_cast<Link&>(delay) :
                      opts.simulation.stress ? static_cast<Link&>(test_link) : link;
#else
    Link& transport = opts.simulation.stress ? static_cast<Link&>(test_link) : link;
#endif
#else
    Link& transport = link;
#endif
    RollbackSession session;
    SessionOptions config;
    config.pump_thread = false;
#ifdef S4_DIRECT_TITLE
    config.early_inputs = !opts.simulation.full_ticks;
#endif
#ifdef S4_DIRECT_SESSION
    config.max_games = opts.simulation.games;
    config.time_sync = false;
#endif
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
        !session.start(descriptor, opts.slot, transport, &descriptor.players[1-opts.slot].identity_key)) {
        std::fputs("Could not initialize Direct Connect. Check the local UDP port and build.\n", stderr);
        return 3;
    }

    if (!acknowledge(session, link, config.early_inputs)) {
#ifdef S4_DIRECT_SESSION
        // A paused process can receive the peer's BYE while draining setup
        // ACKs after both descriptors matched. Report a local fixture refusal
        // consistently. This branch can only fail, even with a valid image.
        if (session.counters().setup_matched) {
            if (const int error = opts.simulation.check_input(session.descriptor())) return error;
        }
#endif
        std::fputs("Peer did not confirm. Check the invitation, opposite slots, build, profile, endpoint and setup.\n", stderr);
        return 4;
    }
#ifdef S4_DIRECT_SESSION
    const int result = opts.simulation.run(session, link, test_link,
#ifdef S4_DIRECT_TITLE
                                           delay, opts.loopback,
#endif
                                           opts.slot, opts.profile);
    if (session.state() == SessionState::Ready) finish_setup(session);
    return result;
#else
    finish_setup(session);
    std::printf("{\"status\":\"acknowledged\",\"profile\":\"%s\",\"slot\":%d,\"playable\":false}\n",
                opts.profile == GameplayProfile::Legacy ? "legacy" : "vanilla", opts.slot);
    return 0;
#endif
}
} // namespace

int main(int argc, char** argv) {
    Options opts;
    if (!parse_args(argc, argv, opts)) {
#ifdef S4_TITLE_CPU
        std::fputs("CPU rollback diagnostic: use tests/session/title_cpu.py with this build. "
                   "Vanilla, scripted loopback only. No window or playback.\n", stderr);
#elif defined(S4_DIRECT_TITLE)
        std::fputs("Usage: s4_direct_title --session --game TITLE --image FILE (--script LOCAL"
#ifdef _WIN32
                   "|--xinput-port 1..4"
#endif
                   ") --frames 16..65535 --games 1 (--profile vanilla | --profile legacy --legacy-landing-pilot) --slot 0|1 --port N "
                   "--peer IPv4:port --loopback|--direct [--stress | --delay-ms 0|40|80|120] [--full-ticks | --overlap-input [--gesture-probe]]\n"
                   "Muted headless title diagnostic. Direct requires scripts and matching one-way delay. Legacy pilot requires direct scripts. Stress, gesture probes and Windows XInput require loopback.\n", stderr);
#elif defined(S4_DIRECT_SESSION)
        std::fputs("Usage: s4_direct_session --session --image FILE (--script FILE|--synthetic-pads"
#ifdef _WIN32
                   "|--xinput-port 1..4"
#endif
                   ") --frames N --games N --profile legacy|vanilla --slot 0|1 --port N "
                   "--peer IPv4:port --loopback|--direct [--stress] [--overlap-input]\n"
                   "Synthetic fixture only. XInput requires Windows and --loopback on both peers.\n", stderr);
#else
        std::fputs("Usage: s4_direct --profile legacy|vanilla --slot 0|1 --port N --peer IPv4:port "
                   "--loopback|--direct\n", stderr);
#endif
        return 2;
    }
    return run(opts);
}
#endif
