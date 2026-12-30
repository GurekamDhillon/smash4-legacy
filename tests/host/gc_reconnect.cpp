// SPDX-License-Identifier: GPL-3.0-or-later
// Memory-only transport. Deliberately reuse the same opaque handle on reopen.
#include "../../host/gc_inputs.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using namespace host::gc_usb;
using launcher::io::Phase;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x); std::exit(1); } } while (0)

struct Fake {
    bool& timeout;
    int describe(libusb_device*, libusb_device_descriptor* d) {
        d->bDescriptorType=LIBUSB_DT_DEVICE; d->bLength=LIBUSB_DT_DEVICE_SIZE;
        d->idVendor=0x057e; d->idProduct=0x0337; d->bNumConfigurations=1;
        return 0;
    }
    int config(libusb_device*, libusb_config_descriptor** out) {
        static libusb_endpoint_descriptor endpoints[2]{};
        for (int i : {0,1}) {
            auto& ep=endpoints[i];
            ep.bDescriptorType=LIBUSB_DT_ENDPOINT; ep.bLength=LIBUSB_DT_ENDPOINT_SIZE;
            ep.bmAttributes=LIBUSB_TRANSFER_TYPE_INTERRUPT; ep.bInterval=1;
            ep.bEndpointAddress=i?0x81:0x02; ep.wMaxPacketSize=37;
        }
        static libusb_interface_descriptor alt{};
        alt.bDescriptorType=LIBUSB_DT_INTERFACE; alt.bLength=LIBUSB_DT_INTERFACE_SIZE;
        alt.bInterfaceClass=LIBUSB_CLASS_HID; alt.bNumEndpoints=2; alt.endpoint=endpoints;
        static libusb_interface iface{&alt,1};
        static libusb_config_descriptor cfg{};
        cfg.bDescriptorType=LIBUSB_DT_CONFIG; cfg.bLength=LIBUSB_DT_CONFIG_SIZE;
        cfg.wTotalLength=32; cfg.bNumInterfaces=1; cfg.bConfigurationValue=1; cfg.interface=&iface;
        *out=&cfg;
        return 0;
    }
    void free_config(libusb_config_descriptor*) {}
    int open(libusb_device* d, libusb_device_handle** h) {
        *h=reinterpret_cast<libusb_device_handle*>(d);
        return 0;
    }
    int claim(libusb_device_handle*,int) { return 0; }
    int release(libusb_device_handle*,int) { return 0; }
    void close(libusb_device_handle*) {}
    int transfer(libusb_device_handle*,unsigned char,unsigned char* data,int n,int* got,unsigned) {
        if (n==1) { *got=1; return 0; }
        CHECK(n==37);
        if (timeout) { *got=0; return LIBUSB_ERROR_TIMEOUT; }
        *got=n;
        data[0]=0x21;
        for (int port : {0,3}) {
            auto* p=data+1+9*port;
            p[0]=0x10; p[1]=port?2:1;
            std::memset(p+3,128,4);
        }
        return 0;
    }
};
}

int main() {
    constexpr host::AdapterCalibration cal{{128,128,128,128,0,0},{100,100,100,100},{100,100,100,100,100,100}};
    constexpr Calibration all{cal,cal,cal,cal};
    bool timeout=false;
    Reader<Fake> reader(Fake{timeout});
    auto* selected=reinterpret_cast<libusb_device*>(&timeout);
    Inputs<Fake> inputs(reader,[]{return uint64_t(100);});
    auto* first=inputs.bind(0,3,5000);
    auto* second=inputs.bind(1,0,5000);
    CHECK(first && second);
    launcher::io::Sampler a(*first), b(*second);
    auto poll=[&](int n,Phase phase,bool neutral){
        os::Pad p{},q{};
        CHECK(a.poll(n,phase,p) && b.poll(n,phase,q));
        if (neutral) CHECK(p.kind==os::PadKind::None && q.kind==os::PadKind::None && !p.buttons && !q.buttons);
        else CHECK(p.buttons==os::PAD_B && q.buttons==os::PAD_A);
    };
    CHECK(reader.start(selected,0)==Result::Ok);
    CHECK(inputs.capture(all)==Result::Ok);
    poll(0,Phase::Commit,false);
    CHECK(reader.start(selected,0)==Result::InUse);
    CHECK(inputs.capture(all)==Result::Ok);
    poll(1,Phase::Commit,false);
    // No intervening failed capture and no gap visible in the device clock.
    for (int n : {2,4}) {
        CHECK(!reader.close() && reader.start(selected,0)==Result::Ok);
        timeout=n==4;
        CHECK(inputs.capture(all)==(timeout?Result::Timeout:Result::Ok));
        poll(n,Phase::Early,true);
        timeout=false;
        CHECK(inputs.capture(all)==Result::Ok);
        poll(n,Phase::Revised,true);
        poll(n,Phase::Commit,true);
        poll(n+1,Phase::Commit,false);
    }
    std::puts("PASS injected GC close/reopen, same-handle reuse, first timeout and repeated reports");
}
