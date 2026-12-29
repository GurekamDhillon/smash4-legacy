// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace host {
// Optional, match-scoped handoff of exactly two physical reads. The owner
// commits on the simulation thread, arms once for the next zero-based input,
// then calls finish before touching the sampler or serial again. No backlog.
// The callback and everything it references must outlive this object.
class EarlyCapture {
    using Time = std::chrono::steady_clock::time_point;
    enum class Phase { Idle, Armed, Done, Failed };
    struct State {
        std::mutex mutex;
        std::condition_variable_any changed;
        Phase phase = Phase::Idle;
        int target = -1;
        Time early{}, revised{};
        // Last member destroyed first. Stop wakes both kinds of wait, and
        // joining completes before any of the callback's state disappears.
        std::jthread worker;

        template<class Callback>
        void run(std::stop_token stop, Callback& capture) noexcept {
            std::unique_lock lock(mutex);
            try {
                while (changed.wait(lock, stop, [&] { return phase == Phase::Armed; })) {
                    const int frame = target;
                    for (bool second : {false, true}) {
                        changed.wait_until(lock, stop, second ? revised : early, [] { return false; });
                        if (stop.stop_requested()) return;
                        // No helper lock during device reads or session sends.
                        lock.unlock();
                        const bool ok = capture(frame, second);
                        lock.lock();
                        if (!ok) {
                            phase = Phase::Failed;
                            changed.notify_all();
                            return;
                        }
                    }
                    phase = Phase::Done;
                    changed.notify_all();
                }
            } catch (...) {
                if (!lock.owns_lock()) lock.lock();
                phase = Phase::Failed;
                changed.notify_all();
            }
        }
    };
    const std::thread::id owner = std::this_thread::get_id();
    std::unique_ptr<State> state;
public:
    EarlyCapture() = default;
    EarlyCapture(const EarlyCapture&) = delete;
    EarlyCapture& operator=(const EarlyCapture&) = delete;

    template<class Callback>
    bool start(Callback& capture) noexcept {
        if (std::this_thread::get_id() != owner || state) return false;
        try {
            auto s = std::make_unique<State>();
            s->worker = std::jthread([p = s.get(), &capture](std::stop_token stop) {
                p->run(stop, capture);
            });
            state = std::move(s);
            return true;
        } catch (...) { return false; }
    }

    bool arm(int target, Time early, Time revised) noexcept {
        if (std::this_thread::get_id() != owner || !state || target < 0 || revised < early)
            return false;
        try {
            std::lock_guard lock(state->mutex);
            if (state->phase != Phase::Idle || target <= state->target) return false;
            state->target = target;
            state->early = early;
            state->revised = revised;
            state->phase = Phase::Armed;
            state->changed.notify_all();
            return true;
        } catch (...) { return false; }
    }

    bool finish() noexcept {
        if (std::this_thread::get_id() != owner) return false;
        if (!state) return true;
        try {
            std::unique_lock lock(state->mutex);
            state->changed.wait(lock, [&] { return state->phase != Phase::Armed; });
            if (state->phase == Phase::Failed) return false;
            state->phase = Phase::Idle;
            return true;
        } catch (...) { return false; }
    }
};
} // namespace host
