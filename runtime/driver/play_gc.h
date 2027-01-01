// SPDX-License-Identifier: GPL-3.0-or-later
// Opt-in, two fixed GameCube ports. No USB wait on the simulation thread.
#pragma once
#include "input_timing.h"
#include "../../host/gc_usb.h"
#include <charconv>
#include <cstdio>
#include <cstdint>
#include <condition_variable>
#include <istream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace play {
namespace usb = host::gc_usb;
struct CubeConfig {
  std::array<unsigned, driver::PLAYERS> ports{};
  usb::Calibration calibration{};
};

// Each line is a one-based port, six centers, four negative travels and six
// positive travels. Do not let an unconfigured port affect the chosen pair.
inline std::optional<CubeConfig> cube_config(std::istream& file) {
  CubeConfig result{};
  for (auto& c : result.calibration) {
    c.negative.fill(1);
    c.positive.fill(1);
  }
  for (int i = 0; i < driver::PLAYERS; ++i) {
    std::string line;
    if (!std::getline(file,line) || line.size() > 256) return {};
    std::istringstream fields(line);
    auto read = [&](auto& out, unsigned lo, unsigned hi) {
      std::string s;
      if (!(fields >> s)) return false;
      unsigned value = 0;
      auto end = s.data() + s.size();
      auto r = std::from_chars(s.data(),end,value);
      if (r.ec != std::errc{} || r.ptr != end || value < lo || value > hi) return false;
      out = uint8_t(value);
      return true;
    };
    auto& port = result.ports[i];
    if (!read(port,1,4)) return {};
    --port;
    if (i && port == result.ports[0]) return {};
    auto& c = result.calibration[port];
    for (auto& n : c.center) if (!read(n,0,255)) return {};
    for (unsigned j = 0; j < 4; ++j) if (!read(c.negative[j],1,c.center[j])) return {};
    for (unsigned j = 0; j < 6; ++j) if (!read(c.positive[j],1,255-c.center[j])) return {};
    if (!(fields >> std::ws).eof()) return {};
  }
  file >> std::ws;
  if (file.bad() || !file.eof()) return {};
  return result;
}

// Taken under the worker mutex with exactly the pads used by a step.
// Only actual port status changes count. A timeout or focus loss is a gap.
struct CubeSample {
  bool current = false, gap = false;
  std::array<bool,driver::PLAYERS> fresh{}, disconnected{};
};

struct CubeCheck {
  struct Seat {
    unsigned low{}, high{};
    bool seen = false, removed = false, released = false, returned = false;
    uint64_t samples{};
  };
  std::array<Seat,driver::PLAYERS> seats{};
  uint64_t simultaneous{};

  void record(const CubeSample& packet, const driver::Pads& pads) {
    bool both = packet.current;
    for (int i=0;i<driver::PLAYERS;++i) {
      auto& s = seats[i];
      const auto& p = pads.player[i];
      if (!packet.current || packet.gap) s.seen = s.removed = s.released = false;
      if (!packet.current) continue;
      if (packet.disconnected[i]) {
        if (s.seen && p.kind == os::PadKind::None) s.removed = true;
        s.seen = s.released = false;
      }
      if (!packet.fresh[i] || p.kind != os::PadKind::GameCube) {
        both = false;
        continue;
      }
      ++s.samples;
      const float values[]{p.left_x,p.left_y,p.right_x,p.right_y,p.left_trigger,p.right_trigger};
      for (unsigned k=0;k<6;++k) {
        if (values[k] == (k<4 ? -1.f : 0.f)) s.low |= 1u<<k;
        if (values[k] == 1.f) s.high |= 1u<<k;
      }
      // A held button across a quick replug cannot prove a new press.
      if (s.removed && !p.buttons) s.released = true;
      if (s.released && p.buttons) {
        s.returned = true;
        s.removed = s.released = false;
      }
      s.seen = true;
      both &= p.buttons != 0;
    }
    if (both) ++simultaneous;
  }

  void report(const CubeConfig& cfg) const {
    for (int i=0;i<driver::PLAYERS;++i) {
      const auto& s = seats[i];
      std::fprintf(stderr,"GC seat %d port %u fresh %llu low %02X high %02X reconnected %d\n",
                   i+1,cfg.ports[i]+1,(unsigned long long)s.samples,s.low,s.high,int(s.returned));
    }
    std::fprintf(stderr,"GC simultaneous button samples %llu\n",(unsigned long long)simultaneous);
  }
};

// Access under the worker mutex. A fast unplug/replug still has to reach
// the game as one release. No repeat press when a timeout has no new data.
class CubeBuffer {
  using Time = InputTiming::Time;
  driver::Pads latest{}, previous{};
  std::array<bool, driver::PLAYERS> release{};
  std::optional<Time> at{}, resume{};
  std::array<bool, driver::PLAYERS> fresh{};
  std::array<bool, driver::PLAYERS> disconnected{};
  bool gap = false;
  bool blurred = false;
  static constexpr auto lifetime = std::chrono::milliseconds(20);
public:
  void clear() {
    latest = {};
    at.reset();
    resume.reset();
    blurred = false;
    fresh = {};
    disconnected = {};
    gap = false;
  }
  void publish(const CubeConfig& cfg, const usb::Snapshot& data, Time now) {
    if (at && (now < *at || now-*at > lifetime)) gap = true;
    for (int i = 0; i < driver::PLAYERS; ++i) {
      const auto port = cfg.ports[i];
      const bool connected = data.status[port] == host::AdapterStatus::Connected;
      if (data.status[port] == host::AdapterStatus::Disconnected) disconnected[i] = true;
      if (previous.player[i].kind == os::PadKind::GameCube &&
          (!connected || (at && now-*at > lifetime))) release[i] = true;
      latest.player[i] = connected ? data.pads[port] : os::Pad{};
    }
    fresh.fill(true);
    blurred = false;
    resume.reset();
    at = now;
  }
  driver::Pads take(bool focused, Time now, InputTiming::Frame* timing, CubeSample* check = nullptr) {
    if (check) *check = {};
    if (timing) *timing = {};
    if (!focused) {
      clear();
      blurred = true;
    } else if (blurred && !resume) {
      resume = now;
    }
    // Keep the assigned seats neutral while the worker gets a new packet.
    // Never replay a button or a timing marker from before losing focus.
    if (!focused || (resume && now >= *resume && now-*resume <= lifetime)) {
      driver::Pads idle{};
      for (int i = 0; i < driver::PLAYERS; ++i) idle.player[i].kind = previous.player[i].kind;
      return idle;
    }
    if (!at || now < *at || now-*at > lifetime) clear();
    if (check) {
      check->current = at.has_value();
      check->gap = gap;
      check->disconnected = disconnected;
    }
    disconnected = {};
    gap = false;
    previous = latest;
    for (int i = 0; i < driver::PLAYERS; ++i) {
      if (release[i]) previous.player[i] = {};
      release[i] = false;
      if (previous.player[i].kind != os::PadKind::None && fresh[i]) {
        if (timing) timing->reads[i] = InputTiming::Read{*at,false,true};
        if (check) check->fresh[i] = true;
        fresh[i] = false;
      }
    }
    return previous;
  }
};

// Select exactly one compatible adapter. Do not guess between multiple
// adapters or switch to a different device after an unplug.
template<class Api> libusb_device* unique_cube(Api& api, libusb_device** list, intptr_t n) {
  libusb_device* selected = nullptr;
  for (intptr_t i = 0; i < n; ++i) {
    libusb_device_descriptor d{};
    if (api.describe(list[i], &d) || d.idVendor != 0x057e || d.idProduct != 0x0337) continue;
    if (selected) return nullptr;
    selected = list[i];
  }
  return selected;
}

struct CubeUsb : usb::Libusb {
  static constexpr auto init = &libusb_init;
  static constexpr auto exit = &libusb_exit;
  static constexpr auto devices = &libusb_get_device_list;
  static constexpr auto free_list = &libusb_free_device_list;
};

template<class Api = CubeUsb>
class CubePlayer {
  Api api;
  libusb_context* context = nullptr;
  usb::Reader<Api> reader;
  std::mutex mutex;
  std::condition_variable wake;
  std::thread thread;
  bool stop = false, active = false, failed = false;
  uint64_t epoch = 0;
  CubeBuffer buffer;
  void capture(CubeConfig cfg) {
    std::unique_lock lock(mutex);
    while (!stop) {
      wake.wait(lock,[&]{return stop || active;});
      if (stop) break;
      const auto pass = epoch;
      lock.unlock();
      usb::Snapshot raw;
      const auto rc = reader.read(cfg.calibration,raw,2);
      const auto stamp = std::chrono::steady_clock::now();
      lock.lock();
      if (rc == usb::Result::Timeout) continue;
      if (rc != usb::Result::Ok) {
        buffer.clear();
        failed = true;
        return;
      }
      if (active && pass == epoch) buffer.publish(cfg,raw,stamp);
    }
  }
public:
  explicit CubePlayer(Api api = {}) : api(api), reader(api) {}
  CubePlayer(const CubePlayer&) = delete;
  CubePlayer& operator=(const CubePlayer&) = delete;
  ~CubePlayer() { finish(); }
  bool fault() {
    std::lock_guard lock(mutex);
    return failed;
  }
  bool finish() {
    if (thread.joinable()) {
      { std::lock_guard lock(mutex); stop = true; }
      wake.notify_one();
      thread.join();
    }
    if (reader.close()) failed = true;
    if (context) { api.exit(context); context = nullptr; }
    return !failed;
  }
  bool start(const CubeConfig& cfg) {
    if (context || stop || failed || cfg.ports[0] >= 4 || cfg.ports[1] >= 4 || cfg.ports[0] == cfg.ports[1]) return false;
    libusb_context* local = nullptr;
    if (api.init(&local) || !local) return false;
    context = local;
    libusb_device** list = nullptr;
    const auto n = api.devices(context,&list);
    if (n < 0 || !list) return false;
    auto* chosen = unique_cube(api,list,n);
    const auto result = reader.start(chosen,0);
    api.free_list(list,1);
    if (result != usb::Result::Ok) return false;
    thread = std::thread([this,cfg]{ capture(cfg); });
    return true;
  }
  driver::Pads poll(bool focused, InputTiming::Frame* timing, CubeSample* check = nullptr) {
    std::lock_guard lock(mutex);
    if (active != focused) {
      ++epoch;
      active = focused;
      if (active) wake.notify_one();
    }
    return buffer.take(focused,std::chrono::steady_clock::now(),timing,check);
  }
};
} // namespace play
