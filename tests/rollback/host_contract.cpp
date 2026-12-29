// SPDX-License-Identifier: GPL-3.0-or-later
// No real USB or audio device is opened.
#include "../../host/confirmed_audio.h"
#include "../../host/gc_report.h"
#include "../../host/driver_pad.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using namespace host;
void require(bool ok, const char* reason) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", reason);
        std::exit(1);
    }
}
void audio_contract() {
    int16_t pcm[2 * sound::PAIRS] = {};
    auto original = sound::sink;
    {
        ConfirmedAudio a, other;
        require(a.install() && !other.install(), "audio ownership");
        require(!a.begin(17) && a.begin(1), "audio horizon");
        sound::sink(sound::TV, pcm);
        require(a.finish() && a.begin(2), "audio staging");
        sound::sink(sound::TV, pcm);
        require(a.finish() && a.begin(1), "audio replacement");
        pcm[0] = 41;
        sound::sink(sound::TV, pcm);
        pcm[0] = -42;
        sound::sink(sound::GAMEPAD, pcm);
        pcm[0] = 0;
        require(a.finish() && a.begin(2) && a.finish(), "silent replacement");
        std::vector<int> sent;
        auto output = [&](sound::Device d, const int16_t* samples) {
            sent.push_back(samples[0] + int(d) * 100);
        };
        require(!a.publish(2, output) && !a.publish(0, output) && a.publish(1, output) &&
                !a.publish(1, output) && a.publish(2, output) && !a.begin(2), "audio publication order");
        require(sent == std::vector<int>{41, 58}, "heard stale, reordered, or duplicate PCM");
        require(a.begin(3), "overflow setup");
        for (int i = 0; i < 17; ++i) sound::sink(sound::TV, pcm);
        require(!a.finish() && !a.publish(3, output), "audio overflow went unnoticed");
    }
    require(sound::sink == original, "original sink not restored");
}
constexpr AdapterCalibration calibration{{128, 130, 120, 128, 20, 15},
                                         {80, 90, 60, 64}, {100, 80, 90, 80, 160, 180}};
void adapter_contract() {
    std::array<uint8_t, 37> report{0x21};
    os::Pad pad{};
    auto read = [&](unsigned p) {
        return decode_adapter(report.data(), report.size(), p, calibration, pad);
    };
    for (unsigned port = 0; port < 4; ++port) {
        auto* p = report.data() + 1 + port * 9;
        require(read(port) == AdapterStatus::Disconnected, "not unplugged");
        p[0] = port % 2 ? 0x10 : 0x20;
        p[1] = 0x91; p[2] = 0x0f;
        p[3] = 88; p[4] = 170; p[5] = 20; p[6] = 250; p[7] = 100; p[8] = 2;
        require(read(port) == AdapterStatus::Connected && pad.kind == os::PadKind::GameCube, "wrong slot");
        require(pad.buttons == (os::PAD_A | os::PAD_LEFT | os::PAD_UP | os::PAD_PLUS |
                os::PAD_ZR | os::PAD_L | os::PAD_R), "button map");
        require(pad.left_x == -0.5f && pad.left_y == 0.5f && pad.right_x == -1 && pad.right_y == 1
                && pad.left_trigger == 0.5f && pad.right_trigger == 0, "asymmetric travel or trigger clamp");
        p[0] = 0;
        require(read(port) == AdapterStatus::Disconnected && pad.kind == os::PadKind::None &&
                !pad.buttons && pad.left_x == 0, "sticky disconnect");
    }
    report[1] = 0x10;
    auto bad = calibration;
    bad.positive[5] = 0;
    require(decode_adapter(report.data(), 37, 0, bad, pad) == AdapterStatus::Invalid &&
            decode_adapter(report.data(), 36, 0, calibration, pad) == AdapterStatus::Invalid &&
            read(4) == AdapterStatus::Invalid, "invalid calibration, size or port");
    report[0] = 0;
    require(read(0) == AdapterStatus::Invalid, "wrong report ID");
}

void lookahead(const char* image) {
    // Script-equivalent analog reports through the same quantization as a peer.
    std::vector<driver::Pads> inputs(600);
    std::array<uint8_t, 37> report{0x21, 0x10, 0, 0, 128, 130, 120, 128, 20, 15};
    for (int i = 0; i < int(inputs.size()); ++i) {
        report[2] = uint8_t(i % 13 == 0);
        report[4] = uint8_t(i % 2 ? 228 : 48);
        os::Pad pad;
        pad_wire::Bytes bytes;
        require(decode_adapter(report.data(), 37, 0, calibration, pad) == AdapterStatus::Connected &&
                pad_wire::pack(pad, bytes) && pad_wire::unpack(bytes, inputs[i].player[0]), "raw input path");
        inputs[i].player[1] = {os::PadKind::Pro, 0, i % 3 ? 0.5f : -0.75f};
    }
    require(driver::start(image, {}), "baseline start");
    std::vector<driver::Hashes> straight;
    std::vector<uint32_t> swaps;
    for (auto p : inputs) {
        require(driver::step(p) == driver::Step::Done, "baseline step");
        straight.push_back(driver::hashes());
        swaps.push_back(driver::pictures());
    }
    require(driver::start(image, {}), "restart");
    int changed = 0;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const auto pre = driver::hashes();
        const auto count = driver::pictures();
        driver::capture();
        auto guess = inputs[i];
        guess.player[0].left_x *= -1;
        guess.player[1].left_x *= -1;
        require(driver::step(guess) == driver::Step::Done, "preview step");
        changed += driver::hashes().drawn != straight[i].drawn;
        require(driver::restore(i) && driver::frame() == i && driver::pictures() == count &&
                driver::hashes() == pre, "preview altered saved state");
        require(driver::step(inputs[i]) == driver::Step::Done && driver::hashes() == straight[i] &&
                driver::pictures() == swaps[i], "preview changed confirmed path");
    }
    require(changed > 0, "no meaningful preview");
    std::printf("PASS: 600 isolated one-frame previews, %d different drawings, 0 confirmed differences\n", changed);

    // Slide across more than one full history. Drop the old branch with
    // unrecorded writes still pending, restore the new anchor twice, and
    // compare the rebuilt future to the same independent baseline.
    require(driver::start(image, {}), "sliding restart");
    for (size_t i = 0; i < 2*driver::MOST_CAPTURES; ++i) {
        const auto pre = driver::hashes();
        const auto count = driver::pictures();
        driver::capture_window_start();
        require(!i || !driver::restore(i-1), "obsolete anchor survived");
        require(driver::frame() == i && driver::hashes() == pre && driver::pictures() == count,
                "starting a window changed state");
        for (size_t k = 0; k < 7; ++k) {
            if (k) driver::capture();
            auto guess = inputs[i+k];
            guess.player[1].left_x *= -1;
            require(driver::step(guess) == driver::Step::Done, "sliding prediction");
        }
        require(driver::restore(i+3) && driver::restore(i) && driver::hashes() == pre &&
                driver::pictures() == count, "lost intermediate or anchor");
        for (size_t k = 0; k < 7; ++k)
            require(driver::step(inputs[i+k]) == driver::Step::Done &&
                    driver::hashes() == straight[i+k] && driver::pictures() == swaps[i+k],
                    "sliding correction mismatch");
        require(driver::restore(i) && driver::hashes() == pre &&
                driver::step(inputs[i]) == driver::Step::Done &&
                driver::hashes() == straight[i] && driver::pictures() == swaps[i],
                "sliding confirmation mismatch");
    }
    std::puts("PASS: 32 sliding windows, historical branches retired, 224 corrected frames");
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    audio_contract();
    adapter_contract();
    std::puts("PASS: corrected PCM, silence, overflow, device ownership, four adapter ports and disconnects");
    lookahead(argv[1]);
}
