// SPDX-License-Identifier: GPL-3.0-or-later
// Headless peers. Never exchange mounted files or raw drawing commands.
#include "direct_session.h"
#include "session_input.h"
#include "../host/early_capture.h"
#ifdef S4_DIRECT_TITLE
#include "title_input.h"
#include "title_output.h"
#include "../runtime/driver/landing_jump.h"
#ifdef S4_TITLE_CPU
#include "title_cpu.h"
#include <memory>
#endif
#else
#include "session_output.h"
#endif
#include "../net/driver_match.h"
#include "../runtime/driver/script.h"
#include "monocypher.h"
#include "monocypher-ed25519.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <sstream>
#include <string_view>
#include <thread>
#ifdef _WIN32
#include "../host/xinput_provider.h"
#include <optional>
#endif

namespace launcher {
using namespace mu_net;
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

#ifdef S4_DIRECT_TITLE
bool pinned_image(const char* path, title::Hash& hash) {
    return path && title::image(path, hash) &&
           to_hex(hash.data(), hash.size()) == S4_TITLE_IMAGE_SHA512;
}

bool mount_identity(const char* path, const char* game, const title::Hash& hash, Bytes32& out,
                    bool landing_pilot) {
    os::Options boot{};
    boot.game = game;
    boot.legacy_profile = boot.legacy_auto_landing = landing_pilot;
    if (!game || !driver::start(path, boot)) return false;
    if (landing_pilot && !driver::landing::enable({0, 0}, driver::landing::default_buttons)) return false;
    title::Hash update{};
    const bool ok = title::fingerprint(hash, update, out);
    return ok && to_hex(update.data(), update.size()) == S4_TITLE_RPX_SHA512;
}
#else
bool image_digest(const char* path, Bytes32& digest, bool require_fixture = false) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return false;
    const auto size = fs::file_size(path, error);
    if (error || !size || size > 65536) return false;
    std::ifstream stream(path, std::ios::binary);
    std::vector<uint8_t> bytes(size);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) || stream.peek() != EOF) return false;
    if (require_fixture) {
        std::array<uint8_t, 64> hash{};
        crypto_sha512(hash.data(), bytes.data(), bytes.size());
        if (to_hex(hash.data(), hash.size()) != S4_FIXTURE_SHA512) return false;
    }
    crypto_blake2b(digest.data(), digest.size(), bytes.data(), bytes.size());
    return true;
}

// Preserve the driver's own hashing sink. The driver frame number is still
// zero-based while a command is emitted. DriverMatch confirms from one.
class DrawCapture {
    static inline DrawCapture* owner = nullptr;
    decltype(gfx::sink) previous = nullptr;
    static void draw(const uint32_t* words, size_t count) {
        owner->previous(words, count);
        owner->output.draw(int(driver::frame()) + 1, words, count);
    }
public:
    io::OrderedOutput<s4net::horizon + 1> output;
    bool install() {
        if (owner || !gfx::sink) return false;
        previous = gfx::sink;
        owner = this;
        gfx::sink = draw;
        return true;
    }
    ~DrawCapture() {
        if (owner == this) {
            if (gfx::sink == draw) gfx::sink = previous;
            owner = nullptr;
        }
    }
};
#endif

// Matches the canonical, little-endian records calculated independently by
// tests/session/direct_session.py from a two-pad offline driver trace.
struct Confirmations {
    crypto_blake2b_ctx hash, delivery;
    std::vector<uint8_t> record;
#ifdef S4_DIRECT_TITLE
    title::Confirmed sink;
    crypto_blake2b_ctx controls;
#else
    io::MutedPresenter sink;
#endif
    bool progressing = true;
    Confirmations() {
        crypto_blake2b_init(&hash, 32);
        crypto_blake2b_init(&delivery, 32);
#ifdef S4_DIRECT_TITLE
        crypto_blake2b_init(&controls, 32);
#endif
    }
#ifdef S4_DIRECT_TITLE
    void append(const s4net::Completed& frame, bool landing_pilot) {
        // Test corrected input only. A predicted remote pad can be empty
        // while waiting for the other peer. VPAD exposes a single GamePad.
        const auto a = frame.pads.player[0].kind, b = frame.pads.player[1].kind;
        if (!progressing || a == os::PadKind::None || b == os::PadKind::None ||
            (landing_pilot && !driver::landing::supported_pair(a, b)) ||
            (a == os::PadKind::GamePad && b == os::PadKind::GamePad) || !sink.accept(frame)) {
#else
    void append(DrawCapture& capture, const s4net::Completed& frame) {
        if (!progressing || !capture.output.publish(frame.number, frame.pictures, sink) ||
            sink.drawn != frame.hashes.drawn || sink.heard != frame.hashes.heard) {
#endif
            progressing = false;
            return;
        }
        record.clear();
        Writer w(record);
        w.u32(frame.number - 1);
        w.u32(frame.pictures);
        w.u64(frame.hashes.memory);
        w.u64(frame.hashes.threads);
        w.u64(frame.hashes.drawn);
        w.u64(frame.hashes.heard);
        crypto_blake2b_update(&hash, record.data(), record.size());
        record.clear();
        w.u32(frame.number - 1);
        w.u64(sink.drawn);
        w.u64(sink.heard);
        crypto_blake2b_update(&delivery, record.data(), record.size());
#ifdef S4_DIRECT_TITLE
        // The negotiated transcript includes the per-session identity.
        // Separately bind the two fixed-size confirmed pads in seat order
        // for offline comparisons across fresh, independent sessions.
        for (const auto& player : frame.pads.player) {
            host::pad_wire::Bytes bytes{};
            if (!host::pad_wire::pack(player, bytes)) {
                progressing = false;
                return;
            }
            crypto_blake2b_update(&controls, bytes.data(), bytes.size());
        }
#endif
    }
    static std::string finish(crypto_blake2b_ctx& context) {
        Bytes32 digest;
        crypto_blake2b_final(&context, digest.data());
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
    // The source type and conditions belong to the negotiated settings.
    // Each player's own samples stay local until the corresponding tick.
    // Agree on the provider, keeping the physical port private to this peer.
    d.rules_profile = 0x53000000u | (uint32_t(stress) << 23) | (uint32_t(synthetic_pads) << 22) |
                      (uint32_t(xinput_port >= 0) << 21) |
                      (uint32_t(overlap_input) << 19) |
                      (uint32_t(games) << 16) | frames;
#ifdef S4_DIRECT_TITLE
    if (!accepts_title(d)) return false;
    d.rules_profile ^= 0x07000000u; // distinct title session domain
    if (legacy_landing_pilot) d.rules_profile = landing_domain | (d.rules_profile & 0x00ffffffu);
#ifdef S4_TITLE_CPU
    d.rules_profile ^= 0x02000000u; // do not pair a CPU probe with a timing peer
#endif
    if (gesture_probe) {
        if (!overlap_input || full_ticks || stress || xinput_port >= 0 || !script) return false;
        d.rules_profile ^= 0x01000000u; // dedicated scripted provisional-input domain
    }
    d.rules_profile |= uint32_t(full_ticks) << 20;
    // Title sessions always play one game. Bits 17-18 bind both peers
    // to the same fixed one-way delay without changing zero-delay setup.
    d.rules_profile |= uint32_t(delay_ms / 40) << 17;
#else
    if (!image_digest(image, d.content_hash)) return false;
#endif
    auto prepare_title = [&]() {
#ifdef S4_DIRECT_TITLE
        title::Hash hash{};
        return pinned_image(image, hash) &&
               mount_identity(image, game_root, hash, d.content_hash, legacy_landing_pilot);
#else
        return true;
#endif
    };
    if (synthetic_pads || xinput_port >= 0) return prepare_title();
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
#ifdef S4_DIRECT_TITLE
        if (change.pad.kind == os::PadKind::None) return false;
#endif
        local.resize(size_t(end), change.pad);
    }
#ifdef S4_DIRECT_TITLE
    if (gesture_probe && !io::GestureInput(local).valid()) return false;
#endif
    return prepare_title();
}

int Simulation::check_input(const SessionDescriptor& agreed) const {
#ifdef S4_DIRECT_TITLE
    title::Hash hash{};
    if (!accepts_title(agreed) || !pinned_image(image, hash))
        return fail(5, "The title or profile differs from this build.");
    if (legacy_landing_pilot && ((agreed.rules_profile & 0xff000000u) != landing_domain ||
        driver::landing::configured() != driver::landing::Windows{0, 0}))
        return fail(5, "The agreed Legacy landing rules are unavailable.");
#else
    Bytes32 current;
    if (!image_digest(image, current, true) || current != agreed.content_hash)
        return fail(5, "The driver requires its original synthetic fixture image.");
#endif
    return 0;
}

int Simulation::run(RollbackSession& session, PeerConnector& link, FaultLink& test_link,
#ifdef S4_DIRECT_TITLE
                    const InputDelay& delay, bool loopback,
#endif
                    int slot,
                    GameplayProfile profile) const {
    std::ostringstream reply;
#if defined(S4_TITLE_CPU) && defined(S4_TITLE_OUTPUT_TEST)
    reply << "{\"status\":\"synthetic-title-cpu\",\"profile\":\""
#elif defined(S4_TITLE_CPU)
    reply << "{\"status\":\"headless-title-cpu\",\"profile\":\""
#elif defined(S4_TITLE_OUTPUT_TEST)
    reply << "{\"status\":\"synthetic-title-test\",\"profile\":\""
#elif defined(S4_DIRECT_TITLE)
    reply << "{\"status\":\"headless-title\",\"profile\":\""
#else
    reply << "{\"status\":\"simulated\",\"profile\":\""
#endif
          << (profile == GameplayProfile::Legacy ? "legacy" : "vanilla")
          << "\",\"slot\":" << slot << ",\"playable\":false,\"input\":\""
          << (xinput_port >= 0 ? "xinput" : synthetic_pads ? "synthetic" : "script") << "\"";
#ifdef S4_DIRECT_TITLE
    // Describe the selected transport, never an address or device identity.
    // Preserve existing loopback receipts. A direct route alone does not
    // prove that the two participants used separate physical machines.
    if (legacy_landing_pilot) {
        if (loopback) return fail(5, "The Legacy landing pilot requires two direct scripts.");
        reply << ",\"legacy_landing_pilot\":true";
    }
    if (!loopback) {
        const std::string_view revision{S4_REVISION};
        reply << ",\"transport\":\"direct\"";
        if (revision.size() == 40 && revision.find_first_not_of("0123456789abcdef") == revision.npos)
            reply << ",\"source_revision\":\"" << revision << "\"";
    }
#endif
    reply << ",\"games\":[";
    for (int game = 1; game <= games; ++game) {
        if (const int error = check_input(session.descriptor())) return error;
        if (session.state() != SessionState::Ready || session.descriptor().profile != profile)
            return fail(5, "Session is not ready for the agreed profile.");
#ifndef S4_DIRECT_TITLE
        if (!driver::start(image, {}))
            return fail(5, "The driver could not start with the agreed profile.");
#endif
#ifdef S4_TITLE_CPU
        // prepare() already started and fingerprinted this driver at frame zero.
        // Destroy the match before its graphics owner, on the simulation thread.
        auto cpu = std::make_unique<title::CpuOutput>();
#endif
        s4net::DriverMatch match(session, slot);
#ifdef S4_DIRECT_TITLE
        if (!match.start() || !match.bind_device(slot))
#else
        DrawCapture capture;
        if (!match.start() || !match.bind_device(slot) || !capture.install())
#endif
            return fail(5, "Driver could not start the negotiated session.");
#ifdef S4_TITLE_CPU
        if (!cpu->attach(match)) return fail(5, "CPU rollback graphics binding failed.");
#endif
        io::ScriptInput script_input(local);
        io::SyntheticInput synthetic(slot);
        io::InputProvider* provider = &script_input;
#ifdef S4_DIRECT_TITLE
        io::GestureInput gesture_input(local);
        if (gesture_probe) provider = &gesture_input;
#endif
        if (synthetic_pads) provider = &synthetic;
#ifdef _WIN32
        // No reads until the peers agree, validate the fixture and start the
        // driver. Reset the release latch and capture sequence on every game.
        std::optional<host::windows::XInputProvider> native;
        if (xinput_port >= 0)
            provider = &native.emplace(unsigned(xinput_port), 100000, &XInputGetState);
#endif
        io::Sampler sampler(*provider);
        Confirmations output;
#ifdef S4_DIRECT_TITLE
        // Keep the enclosing call as a separate measure. The eight inner
        // intervals include restore, all seven steps and their frame hashes.
        static_assert(s4net::horizon == 7);
        std::vector<int64_t> correction;
        correction.reserve(frames);
        std::array<std::vector<int64_t>, 8> phases;
        std::vector<int64_t> seven;
        seven.reserve(frames);
        // The pre-advance frame count is the exclusive end of the replay.
        // Keep numeric offsets only for scripted diagnostics.
        struct Window { uint64_t head; bool advanced; };
        std::vector<Window> windows;
        if (xinput_port < 0) windows.reserve(frames);
        int timed = 0, seven_forward = 0;
        uint64_t paced_stalls = 0;
        const bool use_hints = !full_ticks;
#else
        constexpr bool use_hints = true;
#endif
        const auto dropped = test_link.dropped, reordered = test_link.reordered;
        const mu_net::FaultPlan faults{1, 150, 0, 450, 3, false};
        if (stress) {
#ifdef S4_DIRECT_TITLE
            // A scripted loopback test starts with no remote input. Keep
            // setup/control reliable. Once one peer has simulated seven
            // speculative frames, a different first pad must rewind all seven.
            auto initial = faults;
            initial.blackout = true;
            test_link.set_plan(initial);
#else
            test_link.set_plan(faults);
#endif
        }
        const auto start = Clock::now();
        const auto timeout = start + 30s + std::chrono::milliseconds(100 * frames);
        auto next = start;
        int ticks = 0;
        io::InputCadence cadence(start);
        uint64_t serial = 0;
        auto stamp = [&] {
            return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count());
        };
        auto submit_hint = [&](const os::Pad& pad) {
            const auto result = match.device_event(slot, ++serial, stamp(), pad);
            // Provisional traffic is optional. Loss cannot block a real commit.
            return result != host::subframe::Result::Invalid && result != host::subframe::Result::Stale;
        };
#ifdef S4_DIRECT_TITLE
        uint64_t worker_polls = 0;
#endif
        auto report = [&](int target, bool revised) {
#ifdef S4_DIRECT_TITLE
            // Advance uses a private transport snapshot. Service incoming
            // revisions during a slow replay as well as sending our own.
            // Session::tick serializes with exchange and send_early_pad.
            // Leave fault-plan changes and delayed receives on the owner.
            if (overlap_input && !stress && !delay_ms) {
                session.tick();
                ++worker_polls;
            }
#endif
            os::Pad pad{};
            return sampler.poll(target, revised ? io::Phase::Revised : io::Phase::Early, pad) &&
                   submit_hint(pad);
        };
        // The worker may touch the device event path and the locked session only.
        // Its destructor joins before report, sampler or match can go away.
        host::EarlyCapture capture_worker;
        if (overlap_input && !capture_worker.start(report))
            return fail(6, "Could not start overlapped controller capture.");
        while (match.local() < frames || !match.synced()) {
            if (Clock::now() >= timeout) return fail(6, "Timed out waiting for confirmed frames.");
            std::this_thread::sleep_until(next);
            const int n = match.local();
            if (n == frames) match.finish_input();
#ifdef S4_DIRECT_TITLE
            if (stress && n == 7) test_link.set_plan(faults);
#endif
            // Let delayed packets drain before the final commit and rematch.
            if (stress && n + 8 >= frames) test_link.set_plan({});
            os::Pad pad{};
            const bool commit = n < frames && match.can_sample();
            if (commit && (!sampler.poll(n, io::Phase::Commit, pad) ||
                           !match.latch_read(pad, slot, ++serial, stamp())))
                return fail(6, "Local controller could not commit this frame.");
            // The previous worker handoff has finished. If advance reopens
            // the window, resume the latest physical state for this target.
            if (overlap_input && xinput_port >= 0 && !commit && n > 0 && n < frames &&
                (!sampler.refresh_stalled(n, pad) || !submit_hint(pad)))
                return fail(6, "Could not refresh a stalled controller sample.");
            auto deadline = cadence.deadline(ticks);
#ifdef S4_DIRECT_TITLE
            // A loading spike can put both reads behind us before arm().
            // Rebase the diagnostic only after the whole window was missed.
            if (gesture_probe) deadline = cadence.recover(ticks, Clock::now());
#endif
            // Hand the sampler and serial to the worker only after latch.
            // The device buffers hints while the prediction window is full.
            if (overlap_input && commit && n + 1 < frames &&
                !capture_worker.arm(n + 1, deadline - 10ms, deadline - 4ms))
                return fail(6, "Could not arm controller capture.");
#ifdef S4_DIRECT_TITLE
            if (!commit && n == 0) {
                session.tick();
                if (session.state() != SessionState::Ready) return fail(6, "Session ended before first input.");
                next = Clock::now() + 2ms;
                continue;
            }
            const auto previous = match.counts().replayed;
            const auto head = driver::frame();
            const auto prior_confirmed = match.confirmed();
            std::array<Clock::time_point, 9> marks{};
            int marked = 0;
            auto mark = [&](int index) {
                if (index == marked && index < int(marks.size())) marks[marked++] = Clock::now();
                else marked = -1;
            };
            const auto begin = Clock::now();
            if (!match.advance(commit ? &pad : nullptr,
                               [&](const s4net::Completed& f) {
#ifdef S4_TITLE_CPU
                                   cpu->confirm(f);
#endif
                                   output.append(f, legacy_landing_pilot);
                               },
                               [&](sound::Device d, const int16_t* pcm) { output.sink.audio(d, pcm); },
                               [](int, gameplay::Controls&) -> uint32_t { return 0; },
                               [](int) { return gameplay::Controls::Hitlag{}; }, mark) ||
                !output.progressing || !output.sink.ok()) {
#ifdef S4_TITLE_CPU
                cpu->diagnose(match);
#endif
                const auto state = session.counters();
                // Fixed fields only. No addresses, packet data or filenames.
                std::fprintf(stderr, "S4_STOP local=%d remote=%d confirmed=%d simulated=%d "
                             "rewind=%d mismatch=%d gone=%d stream=%d audio=%d rejected=%d peak=%d\n",
                             match.local(), int(state.remote_frame), match.confirmed(), int(driver::frame()),
                             int(match.counts().replayed - previous), int(state.desync), int(state.peer_gone),
                             int(output.progressing), int(output.sink.ok()),
                             int(delay.rejected()), int(delay.peak()));
                return fail(6, "The title peer or confirmed stream failed.");
            }
            const auto elapsed = Clock::now() - begin;
#ifdef S4_TITLE_CPU
            if (!cpu->after_advance(match)) {
                cpu->diagnose(match);
                return fail(6, "Incomplete CPU graphics stream.");
            }
#endif
            const auto depth = match.counts().replayed - previous;
            if (depth) ++timed;
            if (marked != (depth == 7 ? 9 : 0)) return fail(6, "Missing or out-of-order rewind timing.");
            if (depth == 7) {
                auto ns = [](auto delta) { return std::chrono::duration_cast<std::chrono::nanoseconds>(delta).count(); };
                correction.push_back(ns(marks.back() - marks.front()));
                for (size_t i = 0; i < phases.size(); ++i)
                    phases[i].push_back(ns(marks[i+1] - marks.front()) - ns(marks[i] - marks.front()));
                seven.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count());
                const bool advanced = driver::frame() > head;
                if (advanced) ++seven_forward;
                if (xinput_port < 0) windows.push_back({head, advanced});
            }
#else
            capture.output.begin_tick();
            if (!match.advance(commit ? &pad : nullptr,
                               [&](const s4net::Completed& f) { output.append(capture, f); },
                               [&](sound::Device d, const int16_t* pcm) { capture.output.audio(d, pcm); }))
                return fail(6, "Input exchange, state comparison or driver step failed.");
            if (!output.progressing || !capture.output.ok())
                return fail(6, "Synthetic guest output was incomplete or out of order.");
#endif
            ++ticks;
            next = deadline;
            std::this_thread::sleep_until(next - 10ms);
            session.tick();
            const bool predict = !overlap_input && use_hints && match.local() < frames && match.can_sample();
            if (predict && !report(match.local(), false))
                return fail(6, "Could not send the next provisional sample.");
            std::this_thread::sleep_until(next - 4ms);
            session.tick();
            if (predict && (synthetic_pads || xinput_port >= 0) && !report(match.local(), true))
                return fail(6, "Could not revise a provisional sample.");
            if (overlap_input && !capture_worker.finish())
                return fail(6, "Overlapped controller capture failed.");
#ifdef S4_DIRECT_TITLE
            // Late display deadlines can all be in the past during a loading
            // spike. An unchanged stall still sends a redundant heartbeat.
            // Pace those retries so a delayed peer cannot be flooded.
            // Never hold a fresh commit, a rewind, or a new confirmation here.
            if (delay_ms && !commit && !depth && driver::frame() == head &&
                match.confirmed() == prior_confirmed && !match.synced() &&
                Clock::now() < begin + 2ms) {
                ++paced_stalls;
                std::this_thread::sleep_until(begin + 2ms);
            }
#endif
        }
        GameResult result{};
#ifdef S4_DIRECT_TITLE
        auto distribution = [&](std::vector<int64_t>& times, bool call) {
            std::sort(times.begin(), times.end());
            auto percentile = [&](size_t p) {
                return times.empty() ? "null" : std::to_string(times[(times.size()*p + 99)/100 - 1]);
            };
            reply << "{\"samples\":" << times.size()
                  << ",\"sum\":" << std::accumulate(times.begin(), times.end(), int64_t{0});
            if (call) reply << ",\"with_forward\":" << seven_forward;
            reply << ",\"misses_12ms\":"
                  << (times.end() - std::lower_bound(times.begin(), times.end(), 12000000LL))
                  << ",\"p50\":" << percentile(50) << ",\"p95\":" << percentile(95)
                  << ",\"p99\":" << percentile(99) << ",\"max\":" << percentile(100) << "}";
        };
        if (timed != match.counts().rewinds) return fail(6, "Correction accounting mismatch.");
#ifdef S4_TITLE_CPU
        if (!cpu->finish(match, frames)) {
            cpu->diagnose(match);
            return fail(6, "Missing or inconsistent final CPU graphics evidence.");
        }
#endif
#endif
        if (sampler.commits != frames ||
#ifdef S4_DIRECT_TITLE
            output.sink.frames != frames ||
#else
            output.sink.presented != frames || capture.output.replaced != match.counts().replayed ||
#endif
            !conclude(session, link, frames, game, game < games, result))
            return fail(7, "Peers did not agree on the complete input transcript.");
        const auto c = session.counters();
        const auto& r = match.counts();
#ifdef S4_DIRECT_TITLE
        if (full_ticks && (sampler.early || sampler.revisions || r.early || c.transport.samples_received))
            return fail(7, "Unexpected provisional sample in full-tick mode.");
        if (delay_ms && (delay.rejected() || !delay.delivered()))
            return fail(7, "Input delay simulation failed or did not run.");
#endif
        if (!c.checksums_compared || c.checksum_mismatches || c.messages_malformed ||
            c.packets_rejected || c.transport.conflicts || c.transport.gaps)
            return fail(7, "Incomplete checksums or inconsistent input history.");
        if (game > 1) reply << ',';
        reply << "{\"number\":" << game << ",\"frames\":" << frames
              << ",\"confirmed\":" << match.confirmed() << ",\"acknowledged\":" << match.acknowledged()
              << ",\"commits\":" << sampler.commits << ",\"early_polls\":" << sampler.early
              << ",\"overlap_input\":" << (overlap_input ? "true" : "false")
              << ",\"revisions\":" << sampler.revisions << ",\"revised_changes\":" << sampler.revised_changes
              << ",\"final_changes\":" << sampler.final_changes
#ifdef S4_DIRECT_TITLE
              << ",\"gesture_probe\":" << (gesture_probe ? "true" : "false");
#ifdef S4_TITLE_CPU
        cpu->describe(reply, r);
#endif
        if (gesture_probe) reply << ",\"probe_rebases\":" << cadence.rebases
                                 << ",\"probe_worker_polls\":" << worker_polls;
        if (!gesture_probe && overlap_input)
            reply << ",\"overlap_receive_polls\":" << worker_polls;
        reply
              << ",\"swaps\":" << output.sink.pictures() << ",\"presented\":0"
              << ",\"early_inputs\":" << (full_ticks ? "false" : "true")
              << ",\"delay_ms\":" << delay_ms << ",\"delayed_queued\":" << delay.queued()
              << ",\"paced_stalls\":" << paced_stalls
              << ",\"delayed_delivered\":" << delay.delivered() << ",\"delayed_peak\":" << delay.peak()
              << ",\"controls_digest\":\"" << output.finish(output.controls) << "\""
              << ",\"first_predictions\":" << r.first_predictions << ",\"first_early\":" << r.first_early
              << ",\"rescued\":" << r.rescued << ",\"introduced\":" << r.introduced
              << ",\"timed_rewinds\":" << timed << ",\"depth7_worst_phases_ns\":";
        // Keep one actual critical path before sorting the individual series.
        if (correction.empty()) {
            reply << "null";
        } else {
            const auto worst = std::max_element(correction.begin(), correction.end()) - correction.begin();
            reply << '[';
            for (size_t i = 0; i < phases.size(); ++i) {
                if (i) reply << ',';
                reply << phases[i][worst];
            }
            reply << ']';
        }
        // Emit the unsorted observations only after the session is complete.
        // No trace writes, extra clock reads or pad data inside advance().
        if (xinput_port < 0) {
            reply << ",\"depth7_windows\":[";
            for (size_t i = 0; i < windows.size(); ++i) {
                if (i) reply << ',';
                reply << '[' << windows[i].head << ',' << int(windows[i].advanced) << ',' << seven[i];
                for (const auto& phase : phases) reply << ',' << phase[i];
                reply << ']';
            }
            reply << ']';
        }
        const auto& lead = c.transport.sample_lead;
        reply << ",\"sample_lead\":{\"earlier\":" << lead.earlier
              << ",\"same_poll\":" << lead.same_poll << ",\"clock_errors\":" << lead.clock_errors
              << ",\"max_us\":" << lead.max_us << ",\"gestures\":" << lead.gestures
              << ",\"first_target\":" << lead.first_target << ",\"press_us\":" << lead.press_us
              << ",\"turn_us\":" << lead.turn_us << "}";
        reply << ",\"depth7_call_ns\":";
        distribution(seven, true);
        reply << ",\"depth7_replay_ns\":";
        distribution(correction, false);
        reply << ",\"depth7_phases_ns\":[";
        for (size_t i = 0; i < phases.size(); ++i) {
            if (i) reply << ',';
            distribution(phases[i], false);
        }
        reply << "]"
#else
              << ",\"presented\":" << output.sink.presented << ",\"replaced\":" << capture.output.replaced
#endif
              << ",\"tv_blocks\":" << output.sink.tv_blocks
              << ",\"pad_blocks\":" << output.sink.pad_blocks
              << ",\"checksums\":" << c.checksums_compared << ",\"rewinds\":" << r.rewinds
              << ",\"replayed\":" << r.replayed << ",\"depth\":" << r.largest
              << ",\"stalls\":" << r.stalls << ",\"speculative\":" << r.speculative
              << ",\"early\":" << r.early << ",\"samples\":" << c.transport.samples_received
              << ",\"dropped\":" << test_link.dropped - dropped
              << ",\"reordered\":" << test_link.reordered - reordered
              << ",\"agreement\":true,\"state_digest\":\"" << output.finish(output.hash)
              << "\",\"output_digest\":\"" << output.finish(output.delivery)
              << "\",\"transcript\":\"" << to_hex(result.transcript_digest.data(), 32) << "\"}";
        if (game < games && !session.begin_next_game()) return fail(7, "Rematch refused.");
    }
    session.stop();
    reply << "]}";
    std::puts(reply.str().c_str());
    return 0;
}
} // namespace launcher
