// SPDX-License-Identifier: GPL-3.0-or-later
// Offline regression. No generated title, device, renderer or linked host.
// clang++ -std=c++20 -Iruntime/ppc -fsyntax-only tests/driver/roster_timing_test.cpp
#include "../rollback/roster_timing.h"

namespace {
using namespace roster_timing;
static_assert(parse(10, "") == Mode::standard);
static_assert(parse(11, "--timing-batch") == Mode::extended);
static_assert(parse(9, "") == Mode::invalid && parse(12, "--timing-batch") == Mode::invalid);
static_assert(parse(11, "") == Mode::invalid && parse(11, "--timing-batch=1") == Mode::invalid);
constexpr const char *args[] = {nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,
                                "--timing-batch","--saves","local"};
constexpr const char *standard[] = {nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,
                                    "--saves","local"};
constexpr bool selectionCases() {
    if (selection(10, args).saves || selection(11, args).saves || selection(12, args).mode != Mode::invalid ||
        selection(11, standard).mode != Mode::invalid || selection(14, args).mode != Mode::invalid ||
        selection(12, standard).mode != Mode::standard || selection(13, args).mode != Mode::extended ||
        std::string_view(selection(13, args).saves) != "local") return false;
    const char *bad[13]{};
    for (int i=10; i<13; ++i) bad[i]=args[i];
    for (const auto *v : {"", "--saves", "--timing-batch"}) {
        bad[12]=v;
        if (selection(13,bad).mode != Mode::invalid) return false;
    }
    bad[12]="local"; bad[10]="--saves";
    return selection(13,bad).mode == Mode::invalid;
}
static_assert(selectionCases());
static_assert(count == 15);
static_assert(validSeats(Mode::standard, 3, 8, 4, 3));
static_assert(!validSeats(Mode::standard, 3, 3, 4, 4));
static_assert(!validSeats(Mode::invalid, 3, 3, 4, 4));
static_assert(validSeats(Mode::extended, 3, 3, 4, 4));
static_assert(!validSeats(Mode::extended, 3, 3, 4, 3));
static_assert(!validSeats(Mode::extended, 3, 8, 0, 3));
static_assert(!validSeats(Mode::extended, 3, 8, 3, 10));

constexpr bool schedule() {
    unsigned jabs = 0, dashes = 0, jumps = 0, steps = 0;
    for (unsigned i = 0; i < count; ++i) {
        const auto &t = trials[i];
        for (unsigned j = 0; j < i; ++j)
            if (std::string_view(t.name) == trials[j].name)
                return false;
        steps += t.length() * 2 + 14;
        if (t.length() > longest || t.checkpoint() + 7 > t.length())
            return false;
        if (t.action == Action::jab) {
            jabs |= 1u << t.value;
            if (t.length() < t.value + 8)
                return false;
        } else if (t.action == Action::dash)
            dashes |= 1u << t.value;
        else
            jumps |= 1u << t.value;
    }
    return jabs == ((1u << 24) | (1u << 20) | (1u << 16) | (1u << 12) | (1u << 8) | 1u)
        && dashes == ((1u << 8) | (1u << 7) | (1u << 5) | (1u << 4) | (1u << 3))
        && jumps == 15 && steps == 918;
}
static_assert(schedule());

constexpr bool inputWindows(unsigned startup) {
    for (const auto &t : trials)
        for (unsigned s : {0u, 1u}) {
            const auto kind = s ? os::PadKind::Pro : os::PadKind::GamePad;
            unsigned changed = 0;
            for (unsigned k = 0; k < t.length(); ++k) {
                const auto a = t.pad(kind, s, startup, k, false);
                const auto b = t.pad(kind, s, startup, k, true);
                const float axis = t.action == Action::dash ? (s ? -1.f : 1.f) : 0.f;
                for (const auto &pad : {a,b})
                    if (pad.kind != kind || pad.left_x != axis || pad.left_y || pad.right_x ||
                        pad.right_y || pad.left_trigger || pad.right_trigger)
                        return false;
                unsigned buttons = 0;
                if (t.action == Action::jump) {
                    const unsigned down = 10 - startup, release = 10 + ((t.value >> s) & 1);
                    if (k >= down && k < release)
                        buttons = os::PAD_X;
                } else if (k == t.value || (t.action == Action::jab && !k))
                    buttons = os::PAD_A;
                if (a.buttons != buttons)
                    return false;
                if (a.buttons == b.buttons)
                    continue;
                const auto mismatch = t.action == Action::jump ? 10u : t.value;
                if (mismatch != k || k < t.checkpoint() || k >= t.checkpoint()+7 ||
                    (a.buttons ^ b.buttons) != (t.action == Action::jump ? os::PAD_X : os::PAD_A))
                    return false;
                ++changed;
            }
            if (changed != 1)
                return false;
        }
    return true;
}
static_assert(inputWindows(1) && inputWindows(2) && inputWindows(3));
static_assert(inputWindows(4) && inputWindows(5) && inputWindows(6));
static_assert(inputWindows(7) && inputWindows(8) && inputWindows(9));
} // namespace

int main() {}
