// SPDX-License-Identifier: GPL-3.0-or-later
// Compile-time checks use synthetic input and callback ages only.
#include "../../game/power_shield.h"
#include <limits>

namespace {
using namespace gameplay::shield;

static_assert(next_trigger_age(trigger_inactive, 0.f, .249f) == trigger_inactive);
static_assert(next_trigger_age(trigger_inactive, .249f, .25f) == 0);
static_assert(next_trigger_age(0, .25f, 1.f) == 1);
static_assert(next_trigger_age(1, 1.f, .25f) == 2);
static_assert(next_trigger_age(0, .25f, .249f) == trigger_inactive);
static_assert(next_trigger_age(253, .25f, .25f) == trigger_inactive);
static_assert(next_trigger_age(trigger_inactive, 1.f, 1.f) == trigger_inactive);

static_assert(!power_eligible(false, 0));
static_assert(!power_eligible(true, trigger_inactive));
static_assert(power_eligible(true, 0));
static_assert(power_eligible(true, 1));
static_assert(!power_eligible(true, 2));
static_assert(power_eligible(true, 0, 0));
static_assert(power_eligible(true, 1, 1));
static_assert(!power_eligible(true, 0, 2));
static_assert(!power_eligible(true, 2, 0));
static_assert(!power_eligible(false, 0, 0));

static_assert(power_window(0) == PowerWindow{true, true});
static_assert(power_window(1) == PowerWindow{true, true});
static_assert(power_window(2) == PowerWindow{false, true});
static_assert(power_window(3) == PowerWindow{false, true});
static_assert(power_window(4) == PowerWindow{false, false});
static_assert(power_window(std::numeric_limits<unsigned>::max()) == PowerWindow{false, false});

// Roll back to an analog rise before the hard press. Correcting the
// digital edge by one callback changes entry, with no hidden timer state.
constexpr PowerWindow replay(unsigned saved, bool press_next, unsigned updates) {
    unsigned age = next_trigger_age(saved, .25f, 1.f);
    if (!press_next) age = next_trigger_age(age, 1.f, 1.f);
    return power_eligible(true, age, age) ? power_window(updates) : PowerWindow{};
}
static_assert(replay(0, false, 0) == PowerWindow{});
static_assert(replay(0, true, 1) == PowerWindow{true, true});
static_assert(replay(0, true, 2) == PowerWindow{false, true});
static_assert(replay(0, true, 3) == PowerWindow{false, true});
static_assert(replay(0, true, 4) == PowerWindow{});
} // namespace

int main() {}
