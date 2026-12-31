// SPDX-License-Identifier: GPL-3.0-or-later
// US v304 offline two-player selection recording. Keep logs and dash.txt private.
// roster_match IMAGE PADS GAME stock|dash|movement SCRIPT_ID_HEX KIND1 KIND2 TICKS1 TICKS2
// TICKS are independently expected startup counts. Do not derive them from the run.
#include "motion_probe.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
namespace {
constexpr U base = 3253;
Script script;
// Each visit replays both fighters from the same live neutral state.
constexpr unsigned spanTicks = 18;
const char *names[] = {"idle",    "tap1",       "hold2",       "hold3",  "hold4", "hold5",        "hold6",
                       "hold7",   "hold8",      "hold9",       "hold",   "walk",  "dash",         "flick",
                       "retreat", "crouch",     "guard",       "grab",   "jab",   "up",           "side",
                       "down",    "neutralB",   "upB",         "sideB",  "downB", "double",       "air",
                       "nair",    "fair",       "uair",        "bair",   "dair",  "aerial_guard", "roll",
                       "spot",    "second_jab", "dash_attack", "reverse",
                       "stick_up", "stick_down", "early_dash_attack"};
constexpr unsigned count = sizeof names / sizeof names[0];
void supply(os::Pad &v, U s, U trial, U k) {
    using namespace os;
    v = Pad{v.kind};
    float f = s ? -1.f : 1.f;
    if (trial <= 10) {
        if (k < trial || trial == 10)
            v.buttons = PAD_X;
        return;
    }
    if (trial >= 26 && trial <= 33) {
        if (!k)
            v.buttons = PAD_X;
        if (k == 10) {
            if (trial == 26)
                v.buttons = PAD_X;
            if (trial >= 28 && trial <= 32)
                v.buttons = PAD_A;
            if (trial == 29)
                v.left_x = f;
            if (trial == 30)
                v.left_y = 1;
            if (trial == 31)
                v.left_x = -f;
            if (trial == 32)
                v.left_y = -1;
            if (trial == 33)
                v.buttons = PAD_R;
        }
        if (trial == 27 && k >= 7)
            v.left_x = f;
        return;
    }
    // The current first spawn has a ladder overhead. Compare vertical
    // A inputs with C-stick attacks without steering toward the ladder.
    if (trial == 39 || trial == 40) {
        if (!k)
            v.buttons = PAD_X;
        if (k == 10)
            v.right_y = trial == 39 ? 1.f : -1.f;
        return;
    }
    // The opposite platform can end before the original attack on tick 6.
    if (trial == 41) {
        v.left_x = f;
        if (k == 2)
            v.buttons = PAD_A;
        return;
    }
    switch (trial) {
    case 11:
        v.left_x = f * .55f;
        break;
    case 12:
        v.left_x = f;
        break;
    case 13:
        if (!k)
            v.left_x = f;
        break;
    case 14:
        v.left_x = -f;
        break;
    case 15:
        v.left_y = -1;
        break;
    case 16:
        v.buttons = PAD_R;
        break;
    case 17:
        if (!k)
            v.buttons = PAD_ZR;
        break;
    case 34:
    case 35:
        v.buttons = PAD_R;
        if (k == 5) {
            if (trial == 34)
                v.left_x = f;
            else
                v.left_y = -1;
        }
        break;
    case 36:
        if (!k || k == 8)
            v.buttons = PAD_A;
        break;
    case 37:
        v.left_x = f;
        if (k == 6)
            v.buttons = PAD_A;
        break;
    case 38:
        v.left_x = (k >= 5 ? -f : f);
        break;
    default:
        if (!k) {
            v.buttons = trial < 22 ? PAD_A : PAD_B;
            if (trial == 19 || trial == 23)
                v.left_y = 1;
            if (trial == 20 || trial == 24)
                v.left_x = f;
            if (trial == 21 || trial == 25)
                v.left_y = -1;
        }
    }
}
Event tick(U j, U k, bool predict = false) {
    need(frame() == base + k, "step boundary");
    auto p = script.at(base + k);
    need(p.player[0].kind == os::PadKind::GamePad && p.player[1].kind == os::PadKind::Pro, "pads");
    for (U s = 0; s < 2; s++)
        supply(p.player[s], s, predict ? 0 : j, k);
    need(step(p) == Step::Done && frame() == base + k + 1, "step");
    return sample();
}
} // namespace
int main(int argc, char **argv) {
    using namespace driver;
    if (argc != 10)
        return 2;
    auto number = [](std::string_view token, uint64_t limit, int radix = 10) {
        uint64_t value = 0;
        const auto end = token.data() + token.size();
        const auto result = std::from_chars(token.data(), end, value, radix);
        if (result.ec != std::errc{} || result.ptr != end || value > limit)
            std::exit(2);
        return value;
    };
    const auto id = number(argv[5], std::numeric_limits<uint64_t>::max(), 16);
    const U kinds[] = {U(number(argv[6], 57)), U(number(argv[7], 57))};
    const U frames[] = {U(number(argv[8], 9)), U(number(argv[9], 9))};
    if (kinds[0] == kinds[1] || !frames[0] || !frames[1])
        return 2;
    const auto mode = std::string_view(argv[4]);
    if (mode != "stock" && mode != "movement" && mode != "dash")
        return 2;
    std::string why;
    need(script.read(argv[2], why) && script.id == id, "recording");
    os::Options opt{};
    opt.game = argv[3];
    if (mode != "stock") {
        opt.legacy_profile = true;
        opt.legacy_jump_startup = mode == "movement";
        opt.legacy_dash = "dash.txt";
    }
    need(start(argv[1], opt), "boot");
    for (U i = 0; i < base; i++)
        need(frame() == i && step(script.at(i)) == Step::Done && frame() == i + 1, "warmup");
    capture_window_start();
    const Event begin = sample();
    std::printf("route %016llX %s %u %u\n", (unsigned long long)script.id, argv[4], begin.fighters[0].a.kind,
                begin.fighters[1].a.kind);
    std::fflush(stdout);
    for (U s = 0; s < 2; s++) {
        need(begin.fighters[s].a.kind == kinds[s], "selection");
        need(begin.fighters[s].a.status == 0, "not idle");
    }
    need(begin.fighters[0].a.handle != begin.fighters[1].a.handle, "same owner");
    static Event all[count][spanTicks];
    U corrected = 0, distinct = 0;
    for (U pass = 0; pass < 2; pass++)
        for (U n = 0; n < count; n++) {
            const U j = pass ? count - 1 - n : n;
            const U at = ((j >= 26 && j <= 33) || j == 39 || j == 40) ? 7u : 0u;
            need(restore(base) && frame() == base && sample() == begin, "rewind");
            if (!pass) {
                std::printf("trial %u %s\n", j, names[j]);
                report(pass, j, -1, begin);
            }
            for (U k = 0; k < spanTicks; k++) {
                if (pass && k && k == at)
                    capture();
                auto e = tick(j, k);
                for (U s = 0; s < 2; s++)
                    need(e.fighters[s].a.handle == begin.fighters[s].a.handle &&
                             e.fighters[s].a.kind == begin.fighters[s].a.kind,
                         "seat change");
                if (!pass) {
                    all[j][k] = e;
                    report(pass, j, int(k), e);
                } else
                    need(e == all[j][k], "reversed repeat");
            }
            if (pass) {
                auto reset = [&] {
                    need(restore(base + at) && frame() == base + at &&
                             sample() == (at ? all[j][at - 1] : begin),
                         "prediction start");
                };
                reset();
                bool changed = false;
                for (U k = at; k < at + 7; k++)
                    if (!(tick(j, k, true) == all[j][k]))
                        changed = true;
                if (!j)
                    need(!changed, "idle prediction");
                if (changed)
                    ++distinct;
                reset();
                for (U k = at; k < at + 7; k++) {
                    auto e = tick(j, k);
                    need(e == all[j][k], "correction");
                    report(2, j, int(k), e);
                    ++corrected;
                }
            }
            std::fflush(stdout);
        }
    // These assertions require actual takeoff at the independently supplied
    // tick. A different animation alone cannot establish a faster jump.
    for (U s = 0; s < 2; s++) {
        const float floor = std::bit_cast<float>(begin.fighters[s].y);
        const U up = frames[s];
        float maxShort = 0, minFull = std::numeric_limits<float>::max();
        for (U k = 0; k < spanTicks; k++) {
            auto &b = all[0][k].fighters[s];
            need(b.a.status == 0 && std::bit_cast<float>(b.y) == floor, "idle control");
        }
        for (U j = 1; j <= 10; j++) {
            for (U k = 0; k <= up; k++) {
                const auto &b = all[j][k].fighters[s];
                need(!b.gate, "kinetic gate");
                float dy = 0;
                for (U i = 0; i < 8; i++)
                    if (b.mask & (1u << i))
                        dy += std::bit_cast<float>(b.slots[2 * i + 1]);
                const float y = std::bit_cast<float>(b.y);
                if (k < up) {
                    need(b.a.status == 10 && b.a.motion == 24 && y == floor && dy == 0, "startup");
                    continue;
                }
                const bool shortHop = j <= up;
                need(b.a.status == 11 && b.a.motion == (shortHop ? 26u : 25u) && y > floor &&
                         std::isfinite(dy) && dy > 0,
                     "takeoff");
                if (shortHop)
                    maxShort = std::max(maxShort, dy);
                else
                    minFull = std::min(minFull, dy);
            }
        }
        need(maxShort > 0 && minFull > maxShort && minFull < std::numeric_limits<float>::max(),
             "hop separation");
    }
    need(distinct >= 10 && distinct < count, "prediction controls");
    std::printf("done %u %u %u %u\n", count, spanTicks, corrected, distinct);
}
