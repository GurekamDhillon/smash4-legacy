// SPDX-License-Identifier: GPL-3.0-or-later
// Opt-in GameCube adapter transport. Protocol reference: Melee Unlocked's
// port/runtime/host/gc_adapter.cpp. The caller chooses a device and interface.
// No scanning, reset, configuration change, auto-detach, rumble or worker.
#pragma once
#include "gc_report.h"
#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <libusb.h>

namespace host::gc_usb {
struct Libusb {
    static constexpr auto describe = &libusb_get_device_descriptor;
    static constexpr auto config = &libusb_get_active_config_descriptor;
    static constexpr auto free_config = &libusb_free_config_descriptor;
    static constexpr auto open = &libusb_open;
    static constexpr auto close = &libusb_close;
    static constexpr auto claim = &libusb_claim_interface;
    static constexpr auto release = &libusb_release_interface;
    static constexpr auto transfer = &libusb_interrupt_transfer;
};

enum class Result {
    Ok, InvalidArgument, InUse, Closed, Unsupported, Descriptor, Open, Claim, Start,
    Timeout, Detached, Transfer, Length, Report, Calibration, RejectedSample
};
using Calibration = std::array<AdapterCalibration, 4>;
struct Snapshot {
    std::array<os::Pad, 4> pads{};
    std::array<AdapterStatus, 4> status{};
};

namespace detail {
struct Endpoints { uint8_t in = 0, out = 0; };

inline bool layout(const libusb_config_descriptor& cfg, int number, Endpoints& pair) {
    if (cfg.bDescriptorType != LIBUSB_DT_CONFIG || cfg.bLength != LIBUSB_DT_CONFIG_SIZE ||
        !cfg.bConfigurationValue || !cfg.bNumInterfaces || !cfg.interface ||
        cfg.wTotalLength < LIBUSB_DT_CONFIG_SIZE + cfg.bNumInterfaces * LIBUSB_DT_INTERFACE_SIZE +
                           2 * LIBUSB_DT_ENDPOINT_SIZE) return false;
    const libusb_interface_descriptor* selected = nullptr;
    for (unsigned i = 0; i < cfg.bNumInterfaces; ++i) {
        const auto& iface = cfg.interface[i];
        if (iface.num_altsetting < 1 || !iface.altsetting) return false;
        const auto& alt = iface.altsetting[0];
        if (alt.bInterfaceNumber != number) continue;
        // Do not assume an alternate setting is active or switch it on the caller.
        if (selected || iface.num_altsetting != 1 || alt.bAlternateSetting != 0 ||
            alt.bDescriptorType != LIBUSB_DT_INTERFACE || alt.bLength != LIBUSB_DT_INTERFACE_SIZE ||
            (alt.bInterfaceClass != LIBUSB_CLASS_HID && alt.bInterfaceClass != LIBUSB_CLASS_VENDOR_SPEC) ||
            alt.bNumEndpoints != 2 || !alt.endpoint) return false;
        selected = &alt;
    }
    if (!selected) return false;
    for (int i = 0; i < 2; ++i) {
        const auto& ep = selected->endpoint[i];
        const uint8_t address = ep.bEndpointAddress;
        const bool input = (address & LIBUSB_ENDPOINT_DIR_MASK) != 0;
        auto& slot = input ? pair.in : pair.out;
        if (ep.bDescriptorType != LIBUSB_DT_ENDPOINT || ep.bLength != LIBUSB_DT_ENDPOINT_SIZE ||
            (ep.bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) != LIBUSB_TRANSFER_TYPE_INTERRUPT ||
            !(address & LIBUSB_ENDPOINT_ADDRESS_MASK) || (address & 0x70) || slot || !ep.bInterval ||
            ep.wMaxPacketSize < (input ? 37 : 1) || ep.wMaxPacketSize > 1024) return false;
        slot = address;
    }
    return pair.in && pair.out;
}
} // namespace detail

// Single owner. Keep the caller's libusb context alive until close() completes.
// The native API is selected only by the default specialization.
template<class Api = Libusb>
class Reader {
    Api api;
    libusb_device_handle* handle = nullptr;
    uint64_t session = 0;
    int number = -1;
    detail::Endpoints pair{};
    Result failed(Result reason, int rc) {
        close();
        return rc == LIBUSB_ERROR_NO_DEVICE ? Result::Detached : reason;
    }

public:
    explicit Reader(Api api = {}) : api(api) {}
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader() { close(); }
    bool ready() const { return handle != nullptr; }
    // Device thread only. A successful reopen may reuse the same handle.
    uint64_t generation() const { return session; }
    int close() {
        if (!handle) return 0;
        const int rc = api.release(handle, number);
        api.close(handle);
        handle = nullptr;
        number = -1;
        pair = {};
        return rc;
    }

    Result start(libusb_device* selected, int interface_number) {
        if (ready()) return Result::InUse;
        if (!selected || interface_number < 0 || interface_number > 255) return Result::InvalidArgument;
        libusb_device_descriptor d{};
        int rc = api.describe(selected, &d);
        if (rc == LIBUSB_ERROR_NO_DEVICE) return Result::Detached;
        if (rc || d.bDescriptorType != LIBUSB_DT_DEVICE || d.bLength != LIBUSB_DT_DEVICE_SIZE ||
            !d.bNumConfigurations) return Result::Descriptor;
        if (d.idVendor != 0x057e || d.idProduct != 0x0337) return Result::Unsupported;
        libusb_config_descriptor* cfg = nullptr;
        rc = api.config(selected, &cfg);
        if (rc == LIBUSB_ERROR_NO_DEVICE) return Result::Detached;
        if (rc || !cfg) return Result::Descriptor;
        detail::Endpoints ep;
        const bool valid = detail::layout(*cfg, interface_number, ep);
        api.free_config(cfg);
        if (!valid) return Result::Descriptor;

        libusb_device_handle* h = nullptr;
        rc = api.open(selected, &h);
        if (rc || !h) return rc == LIBUSB_ERROR_NO_DEVICE ? Result::Detached : Result::Open;
        rc = api.claim(h, interface_number);
        if (rc) {
            api.close(h); // never release somebody else's claim
            if (rc == LIBUSB_ERROR_NO_DEVICE) return Result::Detached;
            return rc == LIBUSB_ERROR_BUSY ? Result::InUse : Result::Claim;
        }
        handle = h;
        number = interface_number;
        pair = ep;
        unsigned char command = 0x13;
        int count = 0;
        rc = api.transfer(handle, pair.out, &command, 1, &count, 50);
        if (rc || count != 1) return failed(Result::Start, rc);
        ++session;
        return Result::Ok;
    }

    // One bounded read, one coherent four-port snapshot. A clean timeout
    // keeps ownership and means no sample. Every failure clears the output.
    Result read(const Calibration& cal, Snapshot& out, unsigned timeout_ms = 2) {
        out = {};
        if (!ready()) return Result::Closed;
        if (!timeout_ms || timeout_ms > 50) return Result::InvalidArgument;
        unsigned char data[37]{};
        int count = 0;
        int rc = api.transfer(handle, pair.in, data, sizeof data, &count, timeout_ms);
        if (rc == LIBUSB_ERROR_TIMEOUT && !count) return Result::Timeout;
        if (rc) return failed(Result::Transfer, rc);
        if (count != int(sizeof data)) return failed(Result::Length, 0);
        if (data[0] != 0x21) return failed(Result::Report, 0);
        Snapshot next;
        for (unsigned p = 0; p < next.pads.size(); ++p) {
            next.status[p] = decode_adapter(data, sizeof data, p, cal[p], next.pads[p]);
            if (next.status[p] == AdapterStatus::Invalid) return Result::Calibration;
        }
        out = next;
        return Result::Ok;
    }
};
} // namespace host::gc_usb
