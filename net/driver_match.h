// SPDX-License-Identifier: GPL-3.0-or-later
// The native match loop. Called once per display tick from the simulation thread.
// The host retains device ownership. Only a finalized frame can reach its audio queue.
#pragma once
#include "driver_peer.h"
#include "rollback_session.h"
#include "../host/confirmed_audio.h"
#include "../host/input_events.h"
#include "../host/landing_feedback.h"
#include "../host/fighter_binding.h"
#include "../game/controls.h"
#include <optional>

namespace s4net {
struct Completed {
    int number = 0;
    uint32_t pictures = 0;
    driver::Hashes hashes{};
    uint32_t actions = 0;
    // Both canonical pads as consumed on this exact revision of the frame.
    // Replaced on rewind and exposed to the observer only on confirmation.
    driver::Pads pads{};

    // A short equality check for the existing COMMIT field. Zero means absent.
    uint32_t check() const {
        uint32_t h = 2166136261u ^ actions;
        for (auto x : {uint64_t(number), uint64_t(pictures), hashes.memory, hashes.threads, hashes.drawn, hashes.heard}) {
            h = (h ^ uint32_t(x)) * 16777619u;
            h = (h ^ uint32_t(x >> 32)) * 16777619u;
        }
        return h ? h : 1;
    }
};

class DriverMatch {
    mu_net::RollbackSession& session;
    const int seat;
    DriverPeer peer;
    host::subframe::Stream subframes;
    std::optional<host::subframe::InputEvents> device;
    uint32_t game = 0;
    host::ConfirmedAudio audio;
    mu_net::InputTransport inputs;
    std::array<Completed, horizon + 2> frames{};
    struct ControlFrame {
        int number = -1;
        gameplay::Controls state{};
        std::optional<gameplay::Effects> effects;
        std::optional<host::FighterOwners> owners;
    };
    // A correction can replay seven frames and add one new frame. Retain
    // two more control states for a redraw starting at their predecessor.
    // Vanilla hands the canonical pads straight to the stock guest. No Legacy
    // edge tracking, automatic landing reduction or gameplay callbacks run.
    std::optional<std::array<ControlFrame, horizon + 3>> controls;
    std::optional<host::FighterSeats> bound_seats;
    uint32_t last_check = 0;
    std::array<uint32_t, horizon + 1> confirmed_checks{};
    int submitted = 0, advertised = 0;
    bool ready = false;
    LocalInput input = LocalInput::Open;
public:
    DriverMatch(mu_net::RollbackSession& session, int local_slot)
        : session(session), seat(local_slot), peer(local_slot) {}
    bool start() { return initialize(0); }
#ifdef S4_SYNTHETIC_MATCH_CHECKPOINT
    // Both sides must have the same independently pinned fixture. No
    // negotiation or remote checkpoint loading. Start with fresh controls.
    struct TrialCheckpoint {
        mu_net::Bytes32 descriptor;
        uint32_t game;
        uint64_t frame;
        uint32_t pictures;
        driver::Hashes hashes;
    };
    bool start_trial(const TrialCheckpoint& pin) {
        if (ready || session.state() != mu_net::SessionState::Ready ||
            seat != session.local_slot() || !pin.frame ||
            pin.frame > UINT64_MAX - mu_net::kGameFrameSpan ||
            session.game_index() != pin.game || mu_net::digest(session.descriptor()) != pin.descriptor ||
            driver::frame() != pin.frame || driver::pictures() != pin.pictures ||
            driver::hashes() != pin.hashes) return false;
        return initialize(pin.frame);
    }
#endif
private:
    bool initialize(uint64_t origin) {
        if (ready || session.state() != mu_net::SessionState::Ready ||
            seat != session.local_slot() || driver::frame() != origin) return false;
        const auto& d = session.descriptor();
        if (!mu_net::validate(d, nullptr) || d.input_delay != 0 || !audio.install()) return false;
        game = session.game_index();
        if (origin) peer = DriverPeer(seat, origin);
        if (d.profile == mu_net::GameplayProfile::Vanilla) {
            controls.reset();
            ready = true;
            return true;
        }
        auto& base = controls.emplace()[0];
        base.number = 0;
        for (int i = 0; i < driver::PLAYERS; ++i) {
            if (!base.state.buttons[i].configure(d.action_buffer[i])) return false;
            base.state.l_cancel[i].configure((d.manual_l_cancel & (1u << i)) != 0);
        }
        const auto mask = d.cancel_switches;
        base.state.switches = {bool(mask & 1), bool(mask & 2), bool(mask & 4), bool(mask & 8), bool(mask & 16)};
        ready = true;
        return true;
    }
public:
    int confirmed() const { return peer.confirmed(); }
    int local() const { return submitted; }
    int acknowledged() const { return inputs.peer_ack(); }
    bool synced() const {
        return submitted > 0 && advertised == submitted && confirmed() == submitted && acknowledged() == submitted &&
               inputs.remote_latest() == submitted && inputs.remote_checksum_frame() == submitted &&
               inputs.remote_checksum() == last_check;
    }
    const Counters& counts() const { return peer.counts(); }
    // Limit sampled input lead as well as speculative gameplay. A slow or
    // suspended peer cannot accumulate an unbounded queue of stale local pads.
    bool can_sample() const {
        return ready && input == LocalInput::Open && submitted - confirmed() < horizon + 1;
    }
    // Irreversible for this match. Keep advancing with nullptr until
    // synced(), including any submitted frame still waiting to run.
    void finish_input() { input = LocalInput::Finished; }
    template<class Bridge, std::size_t Capacity>
    bool bind_graphics(host::GraphicsRestore<Bridge, Capacity>& pair) {
        return ready && !submitted && peer.bind_graphics(pair);
    }
    // Bind before the first tick. Reports can be forwarded by the adapter
    // thread during a replay, without accessing the simulation or its counters.
    bool bind_device(unsigned port) {
        if (!ready || submitted || device || port >= 4) return false;
        device.emplace(game, port);
        return true;
    }
private:
    auto sender() {
        return [this](int target, const Bytes& value) {
            return session.send_early_pad(target, value.data());
        };
    }
public:
    host::subframe::Result device_event(unsigned port, uint64_t serial, uint64_t us, const os::Pad& pad) {
        return device ? device->arrived(port, serial, us, pad, sender()) : host::subframe::Result::Unavailable;
    }
    host::subframe::Result adapter_event(uint64_t serial, uint64_t us, const uint8_t* data, size_t count,
                                        const host::AdapterCalibration& cal) {
        return device ? device->adapter(serial, us, data, count, cal, sender()) : host::subframe::Result::Unavailable;
    }
    bool latch(os::Pad& pad, host::subframe::Report* capture = nullptr) {
        return device && can_sample() && device->latch(submitted + 1, pad, capture);
    }
    bool latch_read(os::Pad& pad, unsigned port, uint64_t serial, uint64_t us,
                    host::subframe::Report* capture = nullptr) {
        return device && can_sample() && device->latch_read(submitted + 1, pad, port, serial, us, capture);
    }
    // The device producer stamps the game and target at capture. Drain its
    // events on this match's owner thread, between advance calls.
    host::subframe::Result report(host::subframe::Report r, const os::Pad& pad) {
        using host::subframe::Result;
        Bytes bytes;
        if (device || !can_sample()) return Result::Unavailable;
        if (!host::pad_wire::pack(pad, bytes)) return Result::Invalid;
        return subframes.observe(r, bytes, sender());
    }
    template<class Observe, class Play>
    bool advance(const os::Pad* pad, Observe observe, Play play) {
        return advance(pad, observe, play, [](int, gameplay::Controls&) -> uint32_t { return 0; });
    }
    // Return a deterministic digest of the actions taken at this tick. The
    // caller can use the checkpointed controls in a simulation-only hook.
    template<class Observe, class Play, class Actions>
    bool advance(const os::Pad* pad, Observe observe, Play play, Actions actions) {
        return advance(pad, observe, play, actions, [](int) { return gameplay::Controls::Hitlag{}; });
    }
    // Resolve hitlag from the restored simulation for each corrected frame.
    // A display tick can cover several different fighter states.
    template<class Observe, class Play, class Actions, class Hitlag, class Mark = std::nullptr_t>
    bool advance(const os::Pad* pad, Observe observe, Play play, Actions actions, Hitlag hitlag,
                 Mark mark = nullptr) {
        if (bound_seats) return false;
        auto prepare = [&](int n, const driver::Pads& pads, gameplay::Controls& state,
                           uint32_t& digest, ControlFrame& saved, bool rebuilding) {
            if (rebuilding && saved.effects) return false;
            saved.effects.reset();
            state.push(pads, hitlag(n));
            digest = actions(n, state);
            return true;
        };
        return advance_prepared(pad, observe, play, prepare, mark);
    }

    // One provider per Legacy match. Read and apply are replay-safe guest
    // operations. Only the observer may publish feedback.take(frame.number).
    // The optional timing callback covers reset and replay through the
    // old head, excluding a new frame and any carried-surface redraw.
    template<class Observe, class Play, class Read, class Apply, class Mark = std::nullptr_t>
    bool advance_with_events(const os::Pad* pad, Observe observe, Play play,
                             host::LandingFeedback<DriverMatch>& feedback, Read read, Apply apply,
                             Mark mark = nullptr) {
        if (bound_seats || !controls || !feedback.belongs_to(*this)) return false;
        auto prepare = [&](int n, const driver::Pads& pads, gameplay::Controls& state,
                           uint32_t& digest, ControlFrame& saved, bool rebuilding) {
            // Reapply the original guest writes without reading fresh events,
            // advancing the adapter or replacing an already published tint.
            if (rebuilding) return saved.effects &&
                apply(n, std::as_const(saved.state), std::as_const(*saved.effects), digest);
            auto remember = [&](int frame, const gameplay::Controls& pushed,
                                const gameplay::Effects& effects, uint32_t& result) {
                saved.effects = effects;
                return apply(frame, pushed, effects, result);
            };
            return feedback.prepare(n, pads, state, read, remember, digest);
        };
        return advance_prepared(pad, observe, play, prepare, mark);
    }

    // Legacy resolver callbacks can visit fighters in either order. Resolve
    // returns optional<FighterOwners> in absolute seat order. Read returns
    // optional<FighterCallbacks> in visit order. Apply consumes seat-ordered
    // effects and the exact keys to write, including on a carried redraw.
    template<class Observe, class Play, class Resolve, class Read, class Apply, class Mark = std::nullptr_t>
    bool advance_with_fighters(const os::Pad* pad, Observe observe, Play play,
                               host::LandingFeedback<DriverMatch>& feedback,
                               const host::FighterSeats& seats, Resolve resolve, Read read,
                               Apply apply, Mark mark = nullptr) {
        if (!controls || !feedback.belongs_to(*this) || !host::valid_owners(seats,{})) return false;
        if (bound_seats ? *bound_seats!=seats : submitted!=0) return false;
        auto prepare = [&](int n, const driver::Pads& pads, gameplay::Controls& state,
                           uint32_t& digest, ControlFrame& saved, bool rebuilding) {
            const std::optional<host::FighterOwners> current = resolve(n);
            if (!current || !host::valid_owners(seats,*current)) return false;
            // Never target a recycled actor or re-read action events on redraw.
            if (rebuilding) return saved.effects && saved.owners==current &&
                apply(n, std::as_const(saved.state), *current, std::as_const(*saved.effects), digest);
            auto ordered = [&](int frame, const driver::Pads& input) -> std::optional<gameplay::Events> {
                const std::optional<host::FighterCallbacks> rows = read(frame,input);
                if (!rows) return {};
                // Use this pass's predecessor, not the abandoned predicted
                // head or a prior attempt at the same tick. advance_prepared
                // has already verified its number before calling prepare.
                const auto& before = (*controls)[(frame-1) % controls->size()].owners;
                if (frame>1 && !before) return {};
                auto bound = host::bind_fighters(seats,*current,*rows,before.value_or(host::FighterOwners{}));
                if (!bound) return {};
                return bound->events;
            };
            auto remember = [&](int frame, const gameplay::Controls& pushed,
                                const gameplay::Effects& effects, uint32_t& result) {
                saved.owners = current;
                saved.effects = effects;
                return apply(frame,pushed,*current,effects,result);
            };
            return feedback.prepare(n,pads,state,ordered,remember,digest);
        };
        if (!advance_prepared(pad,observe,play,prepare,mark)) return false;
        bound_seats = seats;
        return true;
    }

private:
    template<class Observe, class Play, class Prepare, class Mark = std::nullptr_t>
    bool advance_prepared(const os::Pad* pad, Observe& observe, Play& play, Prepare& prepare,
                          Mark mark = nullptr) {
        Bytes bytes;
        if (!ready || (pad && (!can_sample() || !host::pad_wire::pack(*pad, bytes)))) return false;
        if (device && pad && !device->matches(bytes)) return false;
        if (!session.driver_exchange(submitted + int(pad != nullptr), pad ? bytes.data() : nullptr,
                                     confirmed(), last_check, inputs,
                                     std::span(confirmed_checks).first(confirmed() - advertised))) return ready = false;
        advertised = confirmed();
        if (pad) {
            ++submitted;
            if (device ? !device->committed(submitted, bytes, can_sample(), sender())
                       : !subframes.committed(game, submitted, bytes)) return ready = false;
        }
        uint32_t applied = 0;
        driver::Pads consumed{};
        auto begin = [&](int n, const driver::Pads& pads) {
            if (!ready || !audio.begin(n)) return false;
            // One advance can simulate several frames. Start each action
            // accumulator from zero, just as the redraw path does.
            applied = 0;
            consumed = pads;
            if (!controls) return true;
            auto& history = *controls;
            const auto& before = history[(n - 1) % history.size()];
            if (before.number != n - 1) return false;
            auto& current = history[n % history.size()];
            current.number = n;
            current.state = before.state;
            return prepare(n, pads, current.state, applied, current, false);
        };
        auto record = [&](int n) {
            if (!audio.finish()) ready = false;
            frames[n % frames.size()] = {n, driver::pictures(), driver::hashes(), applied, consumed};
        };
        auto publish = [&](int n) {
            const auto& frame = frames[n % frames.size()];
            if (!ready || frame.number != n || !audio.publish(n, play)) { ready = false; return; }
            if (n <= advertised || n - advertised > horizon + 1) { ready = false; return; }
            confirmed_checks[n - advertised - 1] = last_check = frame.check();
            observe(frame);
        };
        auto rebuild = [&](int n, auto step) {
            const auto& original = frames[n % frames.size()];
            if (!ready || original.number != n) return false;
            return audio.discard_step([&] {
                if (controls) {
                    auto& history = *controls;
                    const auto& before = history[(n - 1) % history.size()];
                    auto& current = history[n % history.size()];
                    if (before.number != n - 1 || current.number != n) return false;
                    auto state = before.state;
                    uint32_t digest = 0;
                    if (!prepare(n, original.pads, state, digest, current, true) ||
                        digest != original.actions) return false;
                }
                return step(original.pads) && driver::pictures() == original.pictures &&
                       driver::hashes() == original.hashes;
            });
        };
        if (!peer.tick(inputs, begin, record, publish, rebuild, mark, input)) ready = false;
        if (device && can_sample()) device->resume(sender());
        return ready;
    }
};
} // namespace s4net
