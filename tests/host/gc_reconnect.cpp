// SPDX-License-Identifier: GPL-3.0-or-later
// Memory-only transport. Deliberately reuse the same opaque handle on reopen.
#include "../../host/gc_inputs.h"
#include "../../runtime/driver/play_gc.h"
#include <atomic>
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

struct Bus {
    std::atomic<bool> detached{false};
    std::atomic<int> reads{0};
    int released=0, closed=0, freed=0, exited=0;
    libusb_device* device=reinterpret_cast<libusb_device*>(this);
};

struct Local : Fake {
    Bus& bus;
    int init(libusb_context** context) { *context=reinterpret_cast<libusb_context*>(&bus); return 0; }
    void exit(libusb_context*) { ++bus.exited; }
    intptr_t devices(libusb_context*, libusb_device*** out) { *out=&bus.device; return 1; }
    void free_list(libusb_device**, int unref) { CHECK(unref==1); ++bus.freed; }
    int release(libusb_device_handle*,int port) { CHECK(port==0); ++bus.released; return 0; }
    void close(libusb_device_handle*) { ++bus.closed; }
    int transfer(libusb_device_handle* h,unsigned char ep,unsigned char* data,int n,int* got,unsigned ms) {
        if (n==37) {
            CHECK(ms==2);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (bus.detached) { *got=0; return LIBUSB_ERROR_NO_DEVICE; }
            if (++bus.reads==1) { *got=0; return LIBUSB_ERROR_TIMEOUT; }
        }
        return Fake::transfer(h,ep,data,n,got,ms);
    }
};

void worker(const play::CubeConfig& cfg, bool unplug) {
    using namespace std::chrono_literals;
    bool timeout=false;
    Bus bus;
    {
        play::CubePlayer<Local> player(Local{{timeout},bus});
        CHECK(player.start(cfg) && !player.start(cfg));
        CHECK(!player.poll(false,nullptr).player[0].buttons && !bus.reads);
        play::InputTiming::Frame t;
        const auto end=std::chrono::steady_clock::now()+3s;
        for (;;) {
            auto pair=player.poll(true,&t);
            if (pair.player[0].buttons==os::PAD_B) {
                CHECK(pair.player[1].buttons==os::PAD_A && t.reads[0] && t.reads[1]);
                CHECK(t.reads[0]->at==t.reads[1]->at);
                break;
            }
            CHECK(!player.fault() && std::chrono::steady_clock::now()<end);
            std::this_thread::sleep_for(1ms);
        }
        CHECK(bus.reads>=2);
        CHECK(!player.poll(false,&t).player[0].buttons && !t.reads[0]);
        if (unplug) {
            bus.detached=true;
            auto resumed=player.poll(true,&t);
            CHECK(!resumed.player[0].buttons && !t.reads[0]);
            while (!player.fault() && std::chrono::steady_clock::now()<end)
                std::this_thread::sleep_for(1ms);
            CHECK(player.fault() && !player.poll(true,&t).player[1].buttons);
        }
        CHECK(player.finish()!=unplug);
    }
    CHECK(bus.released==1 && bus.closed==1 && bus.freed==1 && bus.exited==1);
}
}

void port_check(const play::CubeConfig& cfg, Snapshot packet) {
    using namespace std::chrono_literals;
    using Clock=std::chrono::steady_clock;
    play::CubeBuffer buffer;
    play::CubeCheck check;
    play::CubeSample sample;
    auto now=Clock::time_point{}+2s;
    auto send=[&](const Snapshot& data) {
        now+=1ms;
        buffer.publish(cfg,data,now);
    };
    auto step=[&](bool focus=true) {
        const auto pads=buffer.take(focus,now,nullptr,&sample);
        check.record(sample,pads);
    };
    auto& a=check.seats[0];
    auto& b=check.seats[1];
    auto& pad=packet.pads[cfg.ports[0]];
    pad.left_x=pad.right_y=-1.f;
    pad.left_y=pad.right_x=pad.left_trigger=1.f;
    pad.right_trigger=0.f;
    send(packet);
    step();
    step();
    CHECK(check.simultaneous==1 && a.samples==1 && b.samples==1);
    CHECK(a.low==0x29 && a.high==0x16);
    pad.left_x=pad.right_y=pad.right_trigger=1.f;
    pad.left_y=pad.right_x=-1.f;
    pad.left_trigger=0.f;
    send(packet);
    step();
    CHECK(a.low==63 && a.high==63 && b.high!=63);
    auto missing=packet;
    missing.status[cfg.ports[0]]=host::AdapterStatus::Disconnected;
    auto up=packet;
    up.pads[cfg.ports[0]].buttons=0;
    send(missing);
    send(packet);
    step();
    CHECK(a.removed && !a.returned && a.samples==2 && b.samples==3);
    step();
    CHECK(a.samples==3 && !a.returned && check.simultaneous==2);
    send(up);
    step();
    CHECK(!a.returned);
    step(false);
    step();
    send(packet);
    step();
    CHECK(!a.returned && !a.removed && a.samples==5);
    send(missing);
    step();
    send(up);
    step();
    now+=21ms;
    send(packet);
    step();
    step();
    CHECK(!a.returned && !b.returned);
    send(missing);
    step();
    send(missing);
    step();
    send(up);
    step();
    CHECK(a.released && !a.returned);
    send(packet);
    step();
    CHECK(a.returned && !b.returned && check.simultaneous==5);

    // An expired neutral report cannot bridge a pending P2 reconnect.
    missing=packet;
    missing.status[cfg.ports[1]]=host::AdapterStatus::Disconnected;
    up=packet;
    up.pads[cfg.ports[1]].buttons=0;
    send(missing);
    step();
    send(up);
    step();
    CHECK(b.released && !b.returned);
    const auto before=b.samples;
    now+=21ms;
    step();
    CHECK(!sample.current && !b.removed && b.samples==before);
    send(packet);
    step();
    CHECK(!b.returned && b.samples==before+1);
    send(missing);
    step();
    send(up);
    step();
    send(packet);
    step();
    CHECK(b.returned && b.samples==before+3 && check.simultaneous==7);
}

// The two local players must sample one coherent packet. Test exactly the
// values handed to driver::step, without a USB context or a window.
void local_pads() {
    using namespace std::chrono_literals;
    using Clock=std::chrono::steady_clock;
    const std::string row=" 128 128 128 128 0 2 80 90 70 60 90 80 60 75 150 155\n";
    auto parse=[](const std::string& text){
        std::istringstream input(text);
        return play::cube_config(input);
    };
    const std::string pair="4"+row+"1"+row;
    const auto cfg=parse(pair);
    CHECK(cfg && cfg->ports[0]==3 && cfg->ports[1]==0);
    for (const auto& bad : {"1"+row, "2"+row+"2"+row, "0"+row+"1"+row, "5"+row+"3"+row,
                            pair+"oops", pair+"2"+row, "11"+row+"2"+row, "1"+row+"2 128\n"})
        CHECK(!parse(bad));
    for (const auto* bad : {"0","255","-1","88.1","88X","65536"})
        CHECK(!parse(std::string(pair).replace(pair.find("80"),2,bad)));

    worker(*cfg,false);
    worker(*cfg,true);
    play::CubeBuffer buffer;
    play::InputTiming::Frame measured;
    const auto now=Clock::time_point{} + 2s;
    auto take=[&](int us,bool focused=true) {
        return buffer.take(focused,now+std::chrono::microseconds(us),&measured);
    };
    bool timeout=false;
    Fake api{timeout};
    auto* selected=reinterpret_cast<libusb_device*>(&timeout);
    libusb_device* devices[]={selected,selected};
    CHECK(!play::unique_cube(api,devices,0));
    CHECK(play::unique_cube(api,devices,1)==selected);
    CHECK(!play::unique_cube(api,devices,2));
    Reader<Fake> reader(api);
    CHECK(reader.start(selected,0)==Result::Ok);
    Snapshot snapshot;
    CHECK(reader.read(cfg->calibration,snapshot)==Result::Ok);
    port_check(*cfg,snapshot);
    CHECK(take(0).player[0].kind==os::PadKind::None);
    buffer.publish(*cfg,snapshot,now);
    auto first=take(10);
    CHECK(first.player[0].buttons==os::PAD_B && first.player[1].buttons==os::PAD_A);
    for (const auto& r : measured.reads) CHECK(r && r->cube && !r->keyboard && r->at==now);
    play::InputTiming timing(1);
    timing.record(measured,now+1ms,now+2ms);
    CHECK(timing.groups[0][2].begin.size()==1 && timing.groups[1][2].begin[0]==1.f);
    CHECK(timing.groups[0][0].begin.empty() && timing.groups[0][1].begin.empty());

    CHECK(take(20).player[0].buttons==os::PAD_B);
    CHECK(!measured.reads[0] && !measured.reads[1]);
    auto missing=snapshot;
    missing.status[3]=host::AdapterStatus::Disconnected;
    buffer.publish(*cfg,missing,now+1ms);
    buffer.publish(*cfg,snapshot,now+2ms);
    auto gap=take(3000);
    CHECK(gap.player[0].kind==os::PadKind::None && !measured.reads[0]);
    CHECK(gap.player[1].buttons==os::PAD_A && measured.reads[1]->at==now+2ms);
    CHECK(take(4000).player[0].buttons==os::PAD_B);
    CHECK(measured.reads[0] && !measured.reads[1]);
    CHECK(take(22000).player[0].buttons==os::PAD_B);
    CHECK(take(22001).player[0].kind==os::PadKind::None);
    CHECK(!measured.reads[0] && !measured.reads[1]);
    buffer.publish(*cfg,snapshot,now+25ms);
    CHECK(take(26000).player[0].buttons==os::PAD_B);
    buffer.publish(*cfg,snapshot,now+50ms);
    CHECK(take(51000).player[1].kind==os::PadKind::None);
    CHECK(take(52000).player[1].buttons==os::PAD_A);
    auto away=take(53000,false);
    for (auto p : away.player) CHECK(p.kind==os::PadKind::GameCube && !p.buttons);
    CHECK(!measured.reads[0] && !measured.reads[1]);
    auto resuming=take(54000);
    CHECK(!resuming.player[0].buttons && resuming.player[0].kind==os::PadKind::GameCube);
    CHECK(!measured.reads[0] && !measured.reads[1]);
    buffer.publish(*cfg,snapshot,now+55ms);
    CHECK(take(56000).player[0].buttons==os::PAD_B);
    take(56500,false);
    CHECK(take(56700).player[1].kind==os::PadKind::GameCube);
    CHECK(take(76701).player[1].kind==os::PadKind::None);
    buffer.clear();
    CHECK(take(77000).player[1].kind==os::PadKind::None);
}

int main() {
    local_pads();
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
