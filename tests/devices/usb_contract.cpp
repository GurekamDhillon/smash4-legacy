// SPDX-License-Identifier: GPL-3.0-or-later
// The test target has no libusb link dependency. The alternate syntax-only
// build instantiates the complete production API without executing it.
#include "../../host/gc_inputs.h"
#ifdef S4_USB_CHECK_NATIVE
template class host::gc_usb::Reader<host::gc_usb::Libusb>;
template class host::gc_usb::Inputs<host::gc_usb::Libusb>;
#else
#include "../../host/menu_bridge.h"
#include "../presentation/caller.h"
#include <cstdio>
#include <cstdlib>
#include <type_traits>

namespace {
using namespace host;
using namespace host::gc_usb;
int checks = 0;
void check(bool value, const char* reason) {
    if (!value) {
        std::fprintf(stderr, "FAIL USB contract: %s\n", reason);
        std::exit(1);
    }
    ++checks;
}
constexpr AdapterCalibration cal{{128, 128, 128, 128, 16, 16}, {80, 80, 80, 80},
                                 {100, 100, 100, 100, 200, 200}};
constexpr Calibration all{cal, cal, cal, cal};

// Opaque tokens are compared by identity only. No operating-system object
// or USB context is created, even for the successful acquisition path.
struct Fixture {
    libusb_device_descriptor device{};
    libusb_config_descriptor config{};
    libusb_interface iface{};
    libusb_interface_descriptor alt{};
    std::array<libusb_endpoint_descriptor, 2> endpoints{};
    std::array<uint8_t, 37> data{0x21};
    int desc_rc = 0, cfg_rc = 0, open_rc = 0, claim_rc = 0, release_rc = 0;
    int start_rc = 0, read_rc = 0, written = 1, got = 37;
    int config_frees = 0, open_calls = 0, claims = 0, closes = 0, releases = 0, writes = 0, reads = 0;
    int tokens[4]{};
    libusb_device_handle* owner = nullptr;
    unsigned timeout = 0;

    libusb_device* selected() { return reinterpret_cast<libusb_device*>(this); }
    Fixture() {
        device.bDescriptorType = LIBUSB_DT_DEVICE;
        device.bLength = LIBUSB_DT_DEVICE_SIZE;
        device.idVendor = 0x057e;
        device.idProduct = 0x0337;
        device.bNumConfigurations = 1;
        config.bDescriptorType = LIBUSB_DT_CONFIG;
        config.bLength = LIBUSB_DT_CONFIG_SIZE;
        config.wTotalLength = 41;
        config.bNumInterfaces = 1;
        config.bConfigurationValue = 1;
        config.interface = &iface;
        iface.num_altsetting = 1;
        iface.altsetting = &alt;
        alt.bDescriptorType = LIBUSB_DT_INTERFACE;
        alt.bLength = LIBUSB_DT_INTERFACE_SIZE;
        alt.bInterfaceClass = LIBUSB_CLASS_HID;
        alt.bInterfaceNumber = 3;
        alt.bNumEndpoints = 2;
        alt.endpoint = endpoints.data();
        for (auto& ep : endpoints) {
            ep.bDescriptorType = LIBUSB_DT_ENDPOINT;
            ep.bLength = LIBUSB_DT_ENDPOINT_SIZE;
            ep.bmAttributes = LIBUSB_TRANSFER_TYPE_INTERRUPT;
            ep.bInterval = 1;
        }
        endpoints[0].bEndpointAddress = 0x06;
        endpoints[0].wMaxPacketSize = 5;
        endpoints[1].bEndpointAddress = 0x85;
        endpoints[1].wMaxPacketSize = 37;
        for (int n = 0; n < 4; ++n) {
            auto* p = data.data() + 1 + n * 9;
            p[0] = n == 2 ? 0 : n == 3 ? 0x20 : 0x10;
            p[1] = uint8_t(1 << n);
            p[3] = uint8_t(48 + n * 40);
            p[4] = p[5] = p[6] = 128;
            p[7] = 116;
            p[8] = 16;
        }
    }
};

struct Injected {
    Fixture& f;
    int describe(libusb_device* d, libusb_device_descriptor* out) {
        check(d == f.selected(), "device selection");
        *out = f.device;
        return f.desc_rc;
    }
    int config(libusb_device* d, libusb_config_descriptor** out) {
        check(d == f.selected(), "configuration source");
        if (!f.cfg_rc) *out = &f.config;
        return f.cfg_rc;
    }
    void free_config(libusb_config_descriptor* d) {
        check(d == &f.config, "configuration lifetime");
        ++f.config_frees;
    }
    int open(libusb_device* d, libusb_device_handle** h) {
        check(d == f.selected() && f.config_frees == f.open_calls + 1 && f.open_calls < 4, "open order");
        *h = reinterpret_cast<libusb_device_handle*>(&f.tokens[f.open_calls++]);
        return f.open_rc;
    }
    int claim(libusb_device_handle* h, int number) {
        check(number == 3 && h, "claim wrong interface");
        ++f.claims;
        if (f.owner) return LIBUSB_ERROR_BUSY;
        if (!f.claim_rc) f.owner = h;
        return f.claim_rc;
    }
    int release(libusb_device_handle* h, int number) {
        check(h == f.owner && number == 3, "released unowned claim");
        ++f.releases;
        f.owner = nullptr;
        return f.release_rc;
    }
    void close(libusb_device_handle* h) {
        check(h && h != f.owner, "closed before release");
        ++f.closes;
    }
    int transfer(libusb_device_handle* h, unsigned char address, unsigned char* data,
                 int length, int* count, unsigned timeout) {
        check(h == f.owner && timeout && timeout <= 50, "unclaimed or unbounded transfer");
        f.timeout = timeout;
        if (address == 0x06) {
            check(length == 1 && data[0] == 0x13, "unexpected output or rumble");
            ++f.writes;
            *count = f.written;
            return f.start_rc;
        }
        check(f.writes && address == 0x85 && length == 37, "wrong input endpoint");
        ++f.reads;
        std::copy_n(f.data.begin(), std::clamp(f.got, 0, length), data);
        *count = f.got;
        return f.read_rc;
    }
};
using Device = Reader<Injected>;
static_assert(!std::is_copy_constructible_v<Device> && !std::is_move_constructible_v<Device>);

uint64_t elapsed;
uint64_t clock_us() { return elapsed; }

void routing() {
    using launcher::io::Phase;
    using launcher::io::Sampler;
    using os::PadKind;
    Fixture f;
    Device reader(Injected{f});
    Inputs<Injected> local(reader, clock_us);
    check(reader.start(f.selected(), 3) == Result::Ok, "reader before capture");
    check(local.capture(all) == Result::InvalidArgument && !f.reads, "unbound capture");
    check(!local.bind(0, 4, 5000) && !local.bind(2, 0, 5000) &&
          !local.bind(0, 0, 0), "invalid seat, port or expiry");
    auto* first = local.bind(0, 3, 5000);
    check(first && !local.bind(1, 3, 5000) && !local.bind(0, 0, 5000), "duplicate port or seat");
    auto* second = local.bind(1, 0, 5000);
    check(second, "reversed seats");
    Sampler a(*first), b(*second);
    os::Pad p, q;
    auto both = [&](int frame, Phase phase) {
        const auto reads = f.reads;
        check(a.poll(frame, phase, p) && b.poll(frame, phase, q), "poll both seats");
        check(f.reads == reads, "USB read on simulation thread");
    };
    both(0, Phase::Commit);
    check(p.kind == PadKind::None && q.kind == PadKind::None, "empty initial sample");
    elapsed = 1000;
    check(local.capture(all) == Result::Ok && f.reads == 1, "one read per report");
    both(1, Phase::Early);
    check(p.buttons == os::PAD_Y && q.buttons == os::PAD_A && p.left_x == .4f &&
          q.left_x == -1.f && p.left_trigger == .5f && !p.right_trigger, "port travel");
    f.data[29] = 2;
    check(local.capture(all) == Result::Ok, "same timestamp new report");
    both(1, Phase::Revised);
    check(p.buttons == os::PAD_B && q.buttons == os::PAD_A, "revised first seat");
    f.data[2] = 4;
    check(local.capture(all) == Result::Ok, "late update");
    both(1, Phase::Commit);
    check(p.buttons == os::PAD_B && q.buttons == os::PAD_X && a.revised_changes == 1 &&
          !a.final_changes && !b.revised_changes && b.final_changes == 1, "independent revision counts");
    // Port 1 is occupied throughout. Losing port 3 must never substitute it.
    f.data[28] = 0;
    check(local.capture(all) == Result::Ok, "disconnect before poll");
    f.data[28] = 0x20;
    check(local.capture(all) == Result::Ok, "reconnect before poll");
    both(2, Phase::Commit);
    check(p.kind == PadKind::None && q.buttons == os::PAD_X, "neutral reconnect commit");
    both(3, Phase::Commit);
    check(p.buttons == os::PAD_B && q.buttons == os::PAD_X, "same ports after reconnect");
    f.read_rc = LIBUSB_ERROR_TIMEOUT;
    f.got = 0;
    elapsed += 5000;
    check(local.capture(all) == Result::Timeout && reader.ready(), "timeout retains ownership");
    both(4, Phase::Commit);
    check(p.buttons && q.buttons, "reports valid at inclusive deadline");
    elapsed++;
    both(5, Phase::Early);
    check(p.kind == PadKind::None && q.kind == PadKind::None, "timeout cannot refresh old report");
    f.read_rc = 0;
    f.got = 37;
    check(local.capture(all) == Result::Ok, "recovered before final poll");
    both(5, Phase::Commit);
    check(p.kind == PadKind::None && q.kind == PadKind::None, "expired inputs release once");
    both(6, Phase::Commit);
    check(p.buttons && q.buttons, "expiry recovery");
    auto bad = all;
    bad[0].positive[2] = 0;
    check(local.capture(bad) == Result::Calibration && reader.ready(), "bad calibration");
    both(7, Phase::Commit);
    check(!p.buttons && !q.buttons, "bad calibration releases both");
    check(local.capture(all) == Result::Ok, "restored calibration");
    both(8, Phase::Commit);
    check(p.buttons && q.buttons, "after calibration recovery");
    f.read_rc = LIBUSB_ERROR_NO_DEVICE;
    check(local.capture(all) == Result::Detached && !reader.ready(), "adapter lost");
    both(9, Phase::Commit);
    check(p.kind == PadKind::None && q.kind == PadKind::None && !f.owner, "detach clears all seats");
    // A single local participant can occupy either seat. Unselected ports
    // remain unavailable even if plugged in after capture has started.
    Inputs<Injected> guest(reader, clock_us);
    f.read_rc = 0;
    check(reader.start(f.selected(), 3) == Result::Ok, "explicit second open");
    auto* only = guest.bind(1, 1, 5000);
    check(only && guest.capture(all) == Result::Ok && !guest.bind(0, 2, 5000), "fixed solo seat");
    Sampler solo(*only);
    check(solo.poll(0, Phase::Commit, p) && p.kind == PadKind::GameCube &&
          p.buttons == os::PAD_B && p.left_x == -.5f, "solo second seat");
    --elapsed;
    check(guest.capture(all) == Result::RejectedSample && reader.ready(), "nonmonotonic capture");
    ++elapsed;
    f.got = 36;
    check(guest.capture(all) == Result::Length && !reader.ready(), "short transfer closes reader");
    check(solo.poll(1, Phase::Commit, p) && p.kind == PadKind::None, "short transfer releases seat");
}

// Real menus and samplers, with raw button bits from two injected USB ports.
// Menu selection consumes unmodified buttons. Once Play begins, only P1 has
// the saved A-to-B mapping, regardless of which physical socket P1 uses.
void through_menus() {
    using namespace presentation;
    using launcher::io::Phase;
    using launcher::io::Sampler;
    Fixture f;
    Device reader(Injected{f});
    Inputs<Injected> local(reader, clock_us);
    check(reader.start(f.selected(), 3) == Result::Ok, "menu adapter");
    auto* first = local.bind(0, 2, 5000);
    auto* second = local.bind(1, 1, 5000);
    check(first && second, "menu bindings");
    Sampler raw1(*first), raw2(*second);
    caller::Content data;
    caller::Host h(data);
    host::menu::MappedDevice m1(h.menus, *first, 0), m2(h.menus, *second, 1);
    Sampler game1(m1), game2(m2);
    os::Pad p, q;
    check(!game1.poll(0, Phase::Commit, p), "mapped input unavailable in menu");
    int frame = 0;
    auto step = [&](unsigned one, unsigned two) {
        for (auto [port, buttons] : {std::pair{2u, one}, std::pair{1u, two}}) {
            auto* raw = f.data.data() + 1 + 9 * port;
            raw[0] = 0x10;
            raw[1] = uint8_t(buttons);
            raw[2] = uint8_t(buttons >> 8);
            raw[3] = 128;
            raw[7] = 16;
        }
        elapsed += 1000;
        check(local.capture(all) == Result::Ok, "menu USB capture");
        check(raw1.poll(frame, Phase::Commit, h.held.player[0]) &&
              raw2.poll(frame, Phase::Commit, h.held.player[1]), "menu raw input");
        ++frame;
        return h.step();
    };
    auto tap = [&](unsigned one, unsigned two) {
        const auto event = step(one, two);
        step(0, 0);
        return event;
    };
    constexpr unsigned a = 1, b = 2, right = 32, down = 64, up = 128, start = 256;
    step(0, 0);
    for (const auto button : {a, down, down, a, right, b, up, up, a}) tap(button, 0);
    check(h.menus.place() == Place::Fighters, "USB navigation to fighter select");
    tap(a, a);
    tap(0, start);
    check(h.menus.place() == Place::Stages, "USB P2 confirmation");
    check(step(0, a) == Go::Game && h.started == 1 && h.match, "USB match selection");
    f.data[20] = 1; // physical port 2, A
    f.data[26] = 216;
    f.data[27] = 116;
    f.data[22] = 48;
    f.data[23] = 228;
    check(local.capture(all) == Result::Ok, "game control capture");
    const int reads = f.reads;
    for (auto phase : {Phase::Early, Phase::Revised, Phase::Commit}) {
        check(game1.poll(0, phase, p) && game2.poll(0, phase, q), "game samples");
        check(p.buttons == os::PAD_B && q.buttons == os::PAD_A, "only P1 remaps A to B");
        check(p.left_x == -1.f && p.left_y == 1.f && p.left_trigger == 1.f &&
              p.right_trigger == .5f && !q.left_trigger, "game analog travel");
    }
    check(f.reads == reads, "game and menu consumers never touch USB");
    check(h.finish(Outcome::Tie) == Go::Moved && !game1.poll(1, Phase::Commit, p),
          "game mapping ends with match");
}

void descriptors() {
    auto reject = [](auto edit, Result expected = Result::Descriptor, int frees = 1) {
        Fixture f;
        edit(f);
        Device d(Injected{f});
        check(d.start(f.selected(), 3) == expected && !d.ready(), "descriptor accepted");
        check(f.config_frees == frees && !f.open_calls && !f.claims && !f.writes, "descriptor side effects");
    };
    reject([](auto& f) { f.desc_rc = LIBUSB_ERROR_IO; }, Result::Descriptor, 0);
    reject([](auto& f) { f.desc_rc = LIBUSB_ERROR_NO_DEVICE; }, Result::Detached, 0);
    reject([](auto& f) { f.device.idVendor ^= 1; }, Result::Unsupported, 0);
    reject([](auto& f) { f.device.idProduct ^= 1; }, Result::Unsupported, 0);
    reject([](auto& f) { f.device.bLength = 1; }, Result::Descriptor, 0);
    reject([](auto& f) { f.device.bNumConfigurations = 0; }, Result::Descriptor, 0);
    reject([](auto& f) { f.cfg_rc = LIBUSB_ERROR_NOT_FOUND; }, Result::Descriptor, 0);
    reject([](auto& f) { f.cfg_rc = LIBUSB_ERROR_NO_DEVICE; }, Result::Detached, 0);
    reject([](auto& f) { f.config.wTotalLength = 31; });
    reject([](auto& f) { f.config.interface = nullptr; });
    reject([](auto& f) { f.config.bConfigurationValue = 0; });
    reject([](auto& f) { f.iface.altsetting = nullptr; });
    reject([](auto& f) { f.iface.num_altsetting = 2; });
    reject([](auto& f) { f.alt.bAlternateSetting = 1; });
    reject([](auto& f) { f.alt.bInterfaceNumber = 0; });
    reject([](auto& f) { f.alt.bInterfaceClass = LIBUSB_CLASS_MASS_STORAGE; });
    reject([](auto& f) { f.alt.bNumEndpoints = 1; });
    reject([](auto& f) { f.alt.endpoint = nullptr; });
    reject([](auto& f) { f.endpoints[0].bmAttributes = LIBUSB_TRANSFER_TYPE_BULK; });
    reject([](auto& f) { f.endpoints[0].bEndpointAddress = 0x86; });
    reject([](auto& f) { f.endpoints[0].bEndpointAddress = 0; });
    reject([](auto& f) { f.endpoints[1].bEndpointAddress = 0xff; });
    reject([](auto& f) { f.endpoints[1].wMaxPacketSize = 36; });
    reject([](auto& f) { f.endpoints[1].bInterval = 0; });
}
void ownership() {
    Fixture f;
    {
        Device a(Injected{f}), b(Injected{f});
        Snapshot s;
        check(a.start(nullptr, 3) == Result::InvalidArgument &&
              a.start(f.selected(), -1) == Result::InvalidArgument &&
              a.start(f.selected(), 256) == Result::InvalidArgument && a.read(all, s) == Result::Closed,
              "unselected adapter");
        std::swap(f.endpoints[0], f.endpoints[1]);
        check(a.start(f.selected(), 3) == Result::Ok && a.ready() && f.writes == 1, "start");
        check(a.start(f.selected(), 3) == Result::InUse && b.start(f.selected(), 3) == Result::InUse &&
              f.closes == 1 && !f.releases && f.writes == 1, "concurrent claim");
        check(a.read(all, s, 0) == Result::InvalidArgument && a.read(all, s, 51) == Result::InvalidArgument &&
              !f.reads, "timeout guard");
        check(a.read(all, s) == Result::Ok && f.timeout == 2 && s.status[0] == AdapterStatus::Connected &&
              s.pads[0].buttons == os::PAD_A && s.pads[0].left_x == -1 &&
              s.pads[1].buttons == os::PAD_B && s.pads[1].left_trigger == .5f &&
              s.status[2] == AdapterStatus::Disconnected && s.pads[2].kind == os::PadKind::None &&
              s.pads[3].buttons == os::PAD_Y && s.pads[3].left_x == .4f, "four-port sample");
        f.got = 0;
        f.read_rc = LIBUSB_ERROR_TIMEOUT;
        check(a.read(all, s, 50) == Result::Timeout && f.timeout == 50 && a.ready() &&
              !s.pads[0].buttons && s.status[3] == AdapterStatus::Invalid && f.reads == 2, "timeout stale state");
        f.got = 37;
        f.read_rc = 0;
        auto broken = all;
        broken[3].positive[4] = 0;
        check(a.read(broken, s) == Result::Calibration && !s.pads[0].buttons && a.ready(), "partial snapshot");
        f.data[1] = 0;
        check(a.read(all, s, 1) == Result::Ok && s.status[0] == AdapterStatus::Disconnected &&
              !s.pads[0].buttons && s.status[3] == AdapterStatus::Connected, "port disconnect");
        check(!a.close() && !a.close() && f.releases == 1 && f.closes == 2, "idempotent close");
        check(b.start(f.selected(), 3) == Result::Ok && f.writes == 2, "reopen");
    }
    check(!f.owner && f.closes == 3 && f.releases == 2 && f.writes == 2, "scope cleanup");
}
void failures() {
    auto setup = [](auto edit, Result expected, int releases, int closes) {
        Fixture f;
        edit(f);
        Device d(Injected{f});
        check(d.start(f.selected(), 3) == expected && !d.ready() && f.releases == releases &&
              f.closes == closes && f.writes == releases && !f.owner, "setup cleanup");
    };
    setup([](auto& f) { f.open_rc = LIBUSB_ERROR_ACCESS; }, Result::Open, 0, 0);
    setup([](auto& f) { f.claim_rc = LIBUSB_ERROR_ACCESS; }, Result::Claim, 0, 1);
    setup([](auto& f) { f.written = 0; }, Result::Start, 1, 1);
    setup([](auto& f) { f.start_rc = LIBUSB_ERROR_TIMEOUT; }, Result::Start, 1, 1);
    setup([](auto& f) { f.start_rc = LIBUSB_ERROR_NO_DEVICE; }, Result::Detached, 1, 1);
    auto read = [](auto edit, Result expected) {
        Fixture f;
        Device d(Injected{f});
        Snapshot s;
        check(d.start(f.selected(), 3) == Result::Ok && d.read(all, s) == Result::Ok, "before error");
        edit(f);
        check(d.read(all, s) == expected && !d.ready() && !s.pads[0].buttons &&
              f.releases == 1 && f.closes == 1 && f.writes == 1 && !f.owner, "read cleanup");
    };
    read([](auto& f) { f.got = 36; }, Result::Length);
    read([](auto& f) { f.got = 38; }, Result::Length);
    read([](auto& f) { f.data[0] = 0x20; }, Result::Report);
    read([](auto& f) { f.read_rc = LIBUSB_ERROR_TIMEOUT; f.got = 5; }, Result::Transfer);
    read([](auto& f) { f.read_rc = LIBUSB_ERROR_PIPE; }, Result::Transfer);
    read([](auto& f) { f.read_rc = f.release_rc = LIBUSB_ERROR_NO_DEVICE; }, Result::Detached);
    Fixture f;
    Device d(Injected{f});
    f.release_rc = LIBUSB_ERROR_IO;
    check(d.start(f.selected(), 3) == Result::Ok && d.close() == LIBUSB_ERROR_IO &&
          !d.ready() && f.closes == 1 && !f.owner, "release failure");
}
} // namespace
int main() {
    descriptors();
    ownership();
    failures();
    routing();
    through_menus();
    std::printf("PASS %d checks, injected USB endpoints only, no device access\n", checks);
}
#endif
