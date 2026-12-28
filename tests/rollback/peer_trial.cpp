// SPDX-License-Identifier: GPL-3.0-or-later
// Each child receives only its own input script. peers.py moves the messages
// between children and compares the confirmed frames to a third process.
#include "../../net/driver_peer.h"
#include "../../host/confirmed_audio.h"
// The fixture makes one target per source. Keep the transport in this test's
// translation unit until the platform's build links the full network library.
#include "../../net/input_transport.cpp"
#include "../../runtime/driver/script.h"
#include "../../runtime/state/save.h"
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#ifndef S4_REVISION
#define S4_REVISION "unknown"
#endif
#ifndef S4_BUILD
#define S4_BUILD "unknown"
#endif

namespace {
using host::pad_wire::Bytes;
void check(bool ok, const char* why) {
    if (!ok) {
        std::fprintf(stderr, "peer failed at frame %llu: %s\n", (unsigned long long)driver::frame(), why);
        std::exit(1);
    }
}
struct Frame { int number; uint32_t pictures; driver::Hashes hash; };
using Packet = std::vector<uint8_t>;
void emit(const Packet& p) {
    if (!p.empty()) std::cout << ' ' << mu_net::to_hex(p.data(), p.size());
}
}

int main(int argc, char** argv) {
    using Policy = s4net::LateHints;
    Policy policy = Policy::Immediate;
    bool measure = false;
    while (argc > 6) {
        const std::string arg = argv[argc-1];
        if (arg == "--time-corrections" && !measure) measure = true;
        else if (arg == "--coalesce-late-stick" && policy == Policy::Immediate)
            policy = Policy::CoalesceLeftStick;
        else if (arg == "--coalesce-old-drift" && policy == Policy::Immediate)
            policy = Policy::CoalesceOldDrift;
        else break;
        --argc;
    }
    // A repeated or misplaced switch must never be mistaken for a title path.
    for (int i = 7; i < argc; ++i)
        if (std::string(argv[i]).rfind("--", 0) == 0) return 2;
    if (policy != Policy::Immediate && std::string(argv[5]) != "1") return 2;
    if (argc != 6 && (argc < 9 || argc > 11 || std::string(argv[6]) != "--from-checkpoint")) return 2;
    const int slot = std::atoi(argv[3]), end = std::atoi(argv[4]), early = std::atoi(argv[5]);
    if (slot < 0 || slot > 1 || end < 1 || end > 100000 || early < 0 || early > 1) return 2;
    driver::Script script;
    std::string why;
    check(script.read(argv[2], why) && !script.changes.empty(), "script");
    for (const auto& row : script.changes) check(row.player == slot, "opponent input leaked to local script");
    driver::Script prefix;
    uint64_t origin = 0;
    os::Options options;
    if (argc >= 9) {
        auto last = argv[8] + std::strlen(argv[8]);
        auto parsed = std::from_chars(argv[8], last, origin);
        if (parsed.ec != std::errc{} || parsed.ptr != last || origin == 0 || origin > 1000000) return 2;
        check(prefix.read(argv[7], why) && !prefix.changes.empty(), "checkpoint route");
        for (const auto& row : prefix.changes)
            check(row.frame < origin, "future input leaked to checkpoint route");
        if (argc >= 10) options.game = argv[9];
        if (argc == 11) {
            options.probe_update_only = true;
            options.partial_archives = argv[10];
            std::fputs("Diagnostic only: incomplete base title.\n", stderr);
        }
    }
    check(driver::start(argv[1], options), "start");
    for (uint64_t f = 0; f < origin; ++f)
        check(driver::step(prefix.at(f)) == driver::Step::Done, "checkpoint warmup");
    if (origin) {
        const auto h = driver::hashes();
        std::printf("I %s %s %llu %u %016llX %016llX %016llX %016llX\n", S4_REVISION, S4_BUILD,
                    (unsigned long long)(driver::frame() - 1), driver::pictures(),
                    (unsigned long long)h.memory, (unsigned long long)h.threads,
                    (unsigned long long)h.drawn, (unsigned long long)h.heard);
        std::fflush(stdout);
    }
    host::ConfirmedAudio audio;
    check(audio.install(), "audio sink");
    int blocks[2] = {};
    auto begin = [&](int n, const driver::Pads&) { check(audio.begin(n), "audio staging"); };
    s4net::DriverPeer peer(slot, origin, policy);
    if (policy == Policy::CoalesceOldDrift) std::cout << "P coalesce-old-drift" << std::endl;
    mu_net::InputTransport link;
    link.reset(16683);
    link.set_accept_samples(early != 0);
    std::array<Frame, s4net::horizon + 2> pending{};
    auto record = [&](int n) {
        check(audio.finish(), "audio overflow");
        pending[n % pending.size()] = {n, driver::pictures(), driver::hashes()};
    };
    auto confirm = [&](int n) {
        const auto& f = pending[n % pending.size()];
        check(f.number == n, "lost pending confirmation");
        auto h = f.hash;
        // A muted consumer checks actual sample values, order and device.
        // The driver independently produced h.heard inside the mixer.
        uint64_t heard = 0;
        auto consume = [&](sound::Device d, const int16_t* data) {
            check(d == sound::TV || d == sound::GAMEPAD, "device");
            ++blocks[d];
            for (int i = 0; i < sound::PAIRS * 2; ++i) {
                heard = (heard ^ uint16_t(data[i]) ^ uint64_t(d) << 16) * 0x100000001B3ull;
                heard ^= heard >> 31;
            }
        };
        check(audio.publish(n, consume) && heard == h.heard, "wrong corrected audio");
        check(!audio.publish(n, consume) && !audio.begin(n), "duplicate playback or rewrite");
    };

    for (int t = 0; t < end + 128; ++t) {
        const uint64_t now = 1 + uint64_t(t) * 1001000 / 60;
        Packet commit, sample;
        if (t < end) {
            Bytes own;
            check(host::pad_wire::pack(script.at(t).player[slot], own) &&
                  link.commit(t + 1, own.data()), "commit");
            if (early && t + 1 < end) {
                // Synthetic one-frame-ahead reports, with occasional corrections
                // so a receiver that treats a SAMPLE as final will diverge.
                auto p = script.at(t + 1).player[slot];
                if ((t + 1) % (origin ? 11 : 73) == 0) p.left_x = p.left_x > 0 ? -0.93f : 0.93f;
                check(host::pad_wire::pack(p, own), "sample");
                link.build_sample(t + 2, own.data(), sample);
            }
        }
        link.build_commit(now, commit);
        std::cout << "S";
        emit(commit);
        emit(sample);
        std::cout << std::endl;

        std::string line;
        if (!std::getline(std::cin, line)) return 2;
        if (line == "Q") {
            auto s = peer.counts();
            check(blocks[0] && blocks[0] == blocks[1], "incomplete audio");
            const auto& x = link.stats();
            check(peer.confirmed() == end && link.remote_latest() == end && link.peer_ack() == end &&
                  !x.malformed && !x.gaps && !x.conflicts && !x.too_far_ahead && !x.other_game, "incomplete");
            check(!state::stats.digest_fallback, "configured digest mode unavailable");
            std::cout << "D " << peer.confirmed() << ' ' << link.peer_ack() << ' ' << s.rewinds
                      << ' ' << s.replayed << ' ' << s.largest << ' ' << s.stalls << ' ' << s.early
                      << ' ' << s.speculative << ' ' << link.samples().judged() << ' ' << link.samples().exact()
                      << ' ' << x.commits_received << ' ' << x.acks_received
                      << ' ' << blocks[0] << ' ' << blocks[1]
                      << ' ' << s.first_predictions << ' ' << s.first_early
                      << ' ' << s.prediction_matches << ' ' << s.repeat_matches
                      << ' ' << s.rescued << ' ' << s.introduced << ' ' << s.both_missed << std::endl;
            return 0;
        }
        std::istringstream in(line);
        std::string word;
        check(bool(in >> word) && word == "R", "command");
        std::vector<Packet> replies;
        while (in >> word) {
            check(!word.empty() && word.size() <= 4096 && !(word.size() % 2), "packet size");
            Packet bytes(word.size() / 2), reply;
            check(mu_net::from_hex(word.data(), word.size(), bytes.data(), bytes.size()), "packet encoding");
            const auto was = link.remote_latest();
            check(link.on_message(bytes.data(), bytes.size(), now, reply), "transport");
            if (bytes[0] != mu_net::kMsgCommit) check(link.remote_latest() == was, "false confirmation");
            if (!reply.empty()) replies.push_back(std::move(reply));
        }
        // Include restore, captures, intermediate hashes and confirmed audio.
        // Keep formatting and pipe backpressure outside the timing interval.
        const auto prior = peer.confirmed();
        const auto replayed = peer.counts().replayed;
        const auto head = driver::frame();
        using Clock = std::chrono::steady_clock;
        const auto start = measure ? Clock::now() : Clock::time_point{};
        check(peer.tick(link, begin, record, confirm), "rollback");
        const auto finish = measure ? Clock::now() : Clock::time_point{};
        const auto depth = peer.counts().replayed - replayed;
        if (measure && depth) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(finish-start).count();
            std::cout << "T " << t << ' ' << depth << ' ' << driver::frame()-head << ' ' << elapsed << '\n';
        }
        for (int n = prior+1; n <= peer.confirmed(); ++n) {
            const auto& f = pending[n % pending.size()];
            check(f.number == n, "lost confirmed digest");
            const auto& h = f.hash;
            std::printf("H %llu %u %016llX %016llX %016llX %016llX\n",
                        (unsigned long long)(origin + n - 1), f.pictures,
                        (unsigned long long)h.memory, (unsigned long long)h.threads,
                        (unsigned long long)h.drawn, (unsigned long long)h.heard);
        }
        std::cout << "A " << link.peer_ack();
        for (const auto& p : replies) emit(p);
        std::cout << std::endl;
    }
    return 1;
}
