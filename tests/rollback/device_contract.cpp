// SPDX-License-Identifier: GPL-3.0-or-later
// This executable never opens a real controller or an audio endpoint.
#ifdef _WIN32
#include "../../host/windows_devices.h"
#include "../../host/xinput_provider.h"
#endif
#include "../../host/pcm_pipe.h"
#include "../../host/confirmed_audio.h"
#include "../../host/driver_pad.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>

namespace {
using namespace host;
void check(bool ok, const char* why) {
    if (!ok) { std::fprintf(stderr, "FAIL devices: %s\n", why); std::exit(1); }
}
using Block = std::array<int16_t, sound::PAIRS * 2>;
int16_t value(unsigned n) { return int16_t((n * 7 + 3) % 30001 - 15000); }
Block block(unsigned first) {
    Block b;
    for (size_t i = 0; i < b.size(); ++i) b[i] = value(first * 2 + unsigned(i));
    return b;
}
void boundaries() {
    PcmPipe<256> q;
    const auto b = block(0);
    std::array<int16_t, 600> dest;
    dest.fill(1);
    check(q.submit(sound::GAMEPAD, b.data()) && q.pull(dest.data(), 1) == 0 && !dest[0] && !dest[1], "routing");
    check(q.submit(sound::TV, b.data()) && !q.submit(sound::TV, b.data()) &&
          q.dropped() == sound::PAIRS, "drop whole block on overflow");
    check(q.pull(dest.data(), 64) == 64 && q.submit(sound::TV, block(144).data()), "partial read or wrap");
    check(q.pull(dest.data(), 300) == 224 && q.silenced() == 77, "underrun counters");
    for (unsigned i = 0; i < dest.size(); ++i)
        check(dest[i] == (i < 448 ? value(128+i) : 0), "wrap order or stale audio");
    q.submit(sound::TV, b.data());
    q.clear();
    check(!q.silenced() && !q.dropped() && !q.pull(dest.data(), 3), "session reset");
    PcmPipe<256> pad(sound::GAMEPAD);
    auto prior = sound::sink;
    sound::sink = nullptr;
    {
        ConfirmedAudio a;
        check(a.install() && a.begin(1), "tap");
        sound::sink(sound::GAMEPAD, block(32).data());
        check(a.finish() && a.begin(1), "discard predicted block");
        sound::sink(sound::TV, block(48).data());
        sound::sink(sound::GAMEPAD, b.data());
        check(a.finish() && a.publish(1, std::ref(pad)) && !a.publish(1, std::ref(pad)), "commit exactly once");
        check(pad.pull(dest.data(), 300) == sound::PAIRS && std::equal(b.begin(), b.end(), dest.begin()), "corrected playback");
    }
    sound::sink = prior;
}
void stress() {
    PcmPipe<2048> q;
    constexpr unsigned blocks = 4096;
    std::thread producer([&] {
        for (unsigned n = 0; n < blocks; ++n) {
            auto b = block(n * sound::PAIRS);
            while (!q.submit(sound::TV, b.data())) std::this_thread::yield();
        }
    });
    std::array<int16_t, 514> buf;
    for (unsigned pos = 0; pos < blocks * sound::PAIRS;) {
        size_t count = q.pull(buf.data(), 1 + pos % 257);
        for (unsigned i = 0; i < count * 2; ++i) check(buf[i] == value(pos * 2 + i), "concurrent order");
        pos += unsigned(count);
        if (!count) std::this_thread::yield();
    }
    producer.join();
}
#ifdef _WIN32
DWORD WINAPI fake(DWORD port, XINPUT_STATE* state) noexcept {
    if (port == 3) return ERROR_DEVICE_NOT_CONNECTED;
    state->Gamepad = {XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_THUMB |
                      XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_BACK, 30, 255, -32768, 32767, -16384, 0};
    return ERROR_SUCCESS;
}
// Keep the physical port observable even when its sample is neutral.
DWORD selected_port;
XINPUT_GAMEPAD report;
bool connected;
DWORD WINAPI injected(DWORD port, XINPUT_STATE* state) noexcept {
    check(port == selected_port, "wrong physical XInput port");
    if (!connected) return ERROR_DEVICE_NOT_CONNECTED;
    state->Gamepad = report;
    return ERROR_SUCCESS;
}
void pad_ports() {
    using launcher::io::Phase;
    constexpr struct { WORD bit; uint32_t button; } buttons[] = {
        {XINPUT_GAMEPAD_A, os::PAD_A}, {XINPUT_GAMEPAD_B, os::PAD_B},
        {XINPUT_GAMEPAD_X, os::PAD_X}, {XINPUT_GAMEPAD_Y, os::PAD_Y},
        {XINPUT_GAMEPAD_LEFT_SHOULDER, os::PAD_L}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, os::PAD_R},
        {XINPUT_GAMEPAD_START, os::PAD_PLUS}, {XINPUT_GAMEPAD_BACK, os::PAD_MINUS},
        {XINPUT_GAMEPAD_DPAD_LEFT, os::PAD_LEFT}, {XINPUT_GAMEPAD_DPAD_RIGHT, os::PAD_RIGHT},
        {XINPUT_GAMEPAD_DPAD_UP, os::PAD_UP}, {XINPUT_GAMEPAD_DPAD_DOWN, os::PAD_DOWN},
        {XINPUT_GAMEPAD_LEFT_THUMB, os::PAD_STICK_L}, {XINPUT_GAMEPAD_RIGHT_THUMB, os::PAD_STICK_R}
    };
    for (DWORD port = 0; port < 4; ++port) {
        selected_port = port;
        connected = true;
        windows::XInputProvider provider(port, 30000, injected, [] { return uint64_t(1000); });
        launcher::io::Sampler sampler(provider);
        os::Pad p;
        auto poll = [&](Phase phase = Phase::Commit) {
            check(sampler.poll(sampler.commits, phase, p), "injected XInput sample");
            check(!p.left_trigger && !p.right_trigger, "Pro leaked analog triggers");
        };
        for (auto [bit, button] : buttons) {
            report = {bit, 0, 0, 0, 0, 0, 0};
            poll();
            check(p.kind == os::PadKind::Pro && p.buttons == button, "XInput button mapping");
        }
        for (int left = 29; left <= 31; ++left) {
            for (int right = 29; right <= 31; ++right) {
                report = {0, BYTE(left), BYTE(right), 0, 0, 0, 0};
                poll();
                check(p.buttons == ((left > 30 ? os::PAD_ZL : 0u) | (right > 30 ? os::PAD_ZR : 0u)),
                      "independent XInput trigger thresholds");
            }
        }
        // XInput preserves raw travel. The session rounds to 1/100 of full
        // scale, so +/-163 counts are neutral and +/-164 are the first step.
        report = {0, 0, 0, -163, 163, 163, -163};
        poll(Phase::Early);
        check(!p.buttons && !p.left_x && !p.left_y && !p.right_x && !p.right_y, "center jitter");
        report = {0, 0, 0, 164, -164, -164, 164};
        poll(Phase::Revised);
        check(p.left_x == .01f && p.left_y == -.01f && p.right_x == -.01f && p.right_y == .01f,
              "first positive and negative stick step");
        report = {XINPUT_GAMEPAD_A, 255, 255, -32768, 32767, -16384, 16384};
        os::Pad raw;
        check(windows::read_pad(port, raw, injected) == ERROR_SUCCESS && raw.left_x == -1 &&
              raw.left_y == 1 && raw.right_x == -.5f && raw.right_y > .5f, "asymmetric raw travel");
        poll();
        check(p.buttons == (os::PAD_A | os::PAD_ZL | os::PAD_ZR) && p.left_x == -1 &&
              p.left_y == 1 && p.right_x == -.5f && p.right_y == .5f, "full and half travel");
        connected = false;
        for (Phase phase : {Phase::Early, Phase::Revised, Phase::Commit}) {
            poll(phase);
            check(p.kind == os::PadKind::None && !p.buttons && !p.left_x && !p.left_y &&
                  !p.right_x && !p.right_y, "disconnect must commit neutral even on fast reconnect");
            connected = true;
        }
        poll();
        check(p.kind == os::PadKind::Pro && p.buttons == (os::PAD_A | os::PAD_ZL | os::PAD_ZR) &&
              p.left_x == -1 && p.left_y == 1, "reconnected controller stayed neutral");
    }
    std::puts("PASS 4 injected XInput ports, 14 buttons each, trigger boundaries, sticks and reconnect");
}
struct Device {
    UINT32 padding = 0, frames = 0, flags = 0;
    HRESULT acquire = S_OK;
    std::array<int16_t, 1024> buf;
    HRESULT GetCurrentPadding(UINT32* n) { *n = padding; return S_OK; }
    HRESULT GetBuffer(UINT32 n, BYTE** b) {
        check(n <= buf.size()/2 && !frames, "WASAPI acquire");
        *b = reinterpret_cast<BYTE*>(buf.data());
        return acquire;
    }
    HRESULT ReleaseBuffer(UINT32 n, DWORD f) { frames = n; flags = f; return S_OK; }
};
void windows_test() {
    using namespace host::windows;
    os::Pad p, decoded;
    pad_wire::Bytes wire;
    check(!read_pad(0, p, fake) && p.kind == os::PadKind::Pro && pad_wire::pack(p, wire) &&
          pad_wire::unpack(wire, decoded) && decoded.left_x == -1 && decoded.left_y == 1 &&
          decoded.right_x == -.5f && !decoded.right_trigger && !decoded.left_trigger &&
          decoded.buttons == (os::PAD_A | os::PAD_L | os::PAD_STICK_R | os::PAD_DOWN | os::PAD_MINUS | os::PAD_ZR),
          "input map or trigger threshold");
    check(read_pad(3, p, fake) == ERROR_DEVICE_NOT_CONNECTED && p.kind == os::PadKind::None &&
          !p.buttons && p.left_x == 0 && read_pad(4, p, fake) == ERROR_BAD_ARGUMENTS, "disconnect");
    const auto fmt = output_format();
    check(fmt.nChannels == 2 && fmt.nBlockAlign == 4 && fmt.nAvgBytesPerSec == 192000 &&
          fmt.nSamplesPerSec == 48000 && fmt.wBitsPerSample == 16, "PCM format");
    PcmPipe<> q;
    Output idle;
    check(!idle.event() && idle.refill(q) == E_UNEXPECTED, "unstarted output");
    Device d;
    d.padding = 400;
    check(service(d, d, 400, q) == S_FALSE && !d.frames, "full endpoint");
    check(service(d, d, 399, q) == E_UNEXPECTED, "bad padding");
    d.padding = 200;
    d.acquire = AUDCLNT_E_DEVICE_INVALIDATED;
    check(q.submit(sound::TV, block(0).data()) && FAILED(service(d, d, 400, q)) && !d.frames, "lost device");
    d.acquire = S_OK;
    check(service(d, d, 400, q) == S_OK && d.frames == 200 && !d.flags && q.silenced() == 56, "partial commit");
    for (unsigned i = 0; i < 400; ++i) check(d.buf[i] == (i < 288 ? value(i) : 0), "device data");
    d.frames = 0;
    check(service(d, d, 400, q) == S_OK && d.flags == AUDCLNT_BUFFERFLAGS_SILENT, "silence");
    std::puts("PASS injected XInput, event buffer, disconnect, invalidation and silence");
}
#endif
}
int main() {
    boundaries();
    stress();
    std::puts("PASS 589824 ordered stereo pairs, wrap, corrected playback, overflow, restart and routing");
#ifdef _WIN32
    pad_ports();
    windows_test();
#endif
}
