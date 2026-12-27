// The window, the controllers and the speakers of the program people play with. Windows only for now. Elsewhere it is a
// window nobody sees, so that tests can run everything around it.
// Include it after everything of the engine: Windows gives a meaning to many short names.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "driver.h"
#include "../sound/output.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#ifdef _WIN32
#include "../../host/windows_devices.h"
#include <mmsystem.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "winmm.lib")
#endif

namespace play {
using Clock = std::chrono::steady_clock;

#ifdef _WIN32
class Window {
public:
  bool closing = false, resized = false;
  uint32_t width = 1280, height = 720;
  bool open() {
    SetProcessDPIAware();
    timeBeginPeriod(1);                                  // so that waiting for the next frame is precise
    WNDCLASSW c{};
    c.lpfnWndProc = message; c.hInstance = GetModuleHandleW(nullptr); c.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW); c.lpszClassName = L"Smash4Legacy";
    c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    if (!RegisterClassW(&c)) return false;
    RECT r{0, 0, (LONG)width, (LONG)height};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    window_ = CreateWindowExW(0, c.lpszClassName, L"Smash 4", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, c.hInstance, this);
    if (window_) ShowWindow(window_, SW_SHOW);
    return window_ != nullptr;
  }
  ~Window() { if (window_) DestroyWindow(window_); timeEndPeriod(1); }
  void* program() const { return GetModuleHandleW(nullptr); }
  void* handle() const { return window_; }
  void pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
  void title(const std::string& text) { SetWindowTextW(window_, std::wstring(text.begin(), text.end()).c_str()); }   // plain letters only
  // The first two controllers play. Without one, the keyboard is player 1. Only while the window is in front.
  driver::Pads pads() {
    driver::Pads out;
    int players = 0;
    if (GetForegroundWindow() != window_) { out.player[0].kind = os::PadKind::Pro; return out; }
    const auto now = Clock::now();
    for (unsigned port = 0; port < XUSER_MAX_COUNT && players < driver::PLAYERS; ++port) {
      if (now < again_[port]) continue;                  // asking for a controller that is not there takes long
      os::Pad p;
      if (host::windows::read_pad(port, p) == ERROR_SUCCESS) out.player[players++] = p;
      else again_[port] = now + std::chrono::seconds(2);
    }
    if (!players) out.player[0] = keyboard();
    return out;
  }

private:
  HWND window_ = nullptr;
  bool full_ = false;
  WINDOWPLACEMENT before_{sizeof(WINDOWPLACEMENT)};
  Clock::time_point again_[XUSER_MAX_COUNT]{};
  static os::Pad keyboard() {
    auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    os::Pad p;
    p.kind = os::PadKind::Pro;
    constexpr struct { int key; uint32_t button; } map[] = {
        {'J', os::PAD_A}, {'K', os::PAD_B}, {'I', os::PAD_X}, {'U', os::PAD_Y}, {'L', os::PAD_R}, {'Q', os::PAD_L}, {'O', os::PAD_ZR}, {'E', os::PAD_ZL},
        {VK_RETURN, os::PAD_PLUS}, {VK_BACK, os::PAD_MINUS}, {'T', os::PAD_UP}, {'G', os::PAD_DOWN}, {'F', os::PAD_LEFT}, {'H', os::PAD_RIGHT}};
    if (!down(VK_MENU)) for (auto [key, button] : map) if (down(key)) p.buttons |= button;
    p.left_x = float(down('D')) - float(down('A')); p.left_y = float(down('W')) - float(down('S'));
    if (p.left_x != 0 && p.left_y != 0) { p.left_x *= .7071f; p.left_y *= .7071f; }
    p.right_x = float(down(VK_RIGHT)) - float(down(VK_LEFT)); p.right_y = float(down(VK_UP)) - float(down(VK_DOWN));
    return p;
  }
  void whole_screen() {
    MONITORINFO m{sizeof m};
    if (!full_ && GetWindowPlacement(window_, &before_) && GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY), &m)) {
      SetWindowLongW(window_, GWL_STYLE, WS_POPUP | WS_VISIBLE);
      SetWindowPos(window_, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left, m.rcMonitor.bottom - m.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
      full_ = true;
    } else if (full_) {
      SetWindowLongW(window_, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
      SetWindowPlacement(window_, &before_);
      SetWindowPos(window_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
      full_ = false;
    }
  }
  static LRESULT CALLBACK message(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)b)->lpCreateParams);
    auto* self = (Window*)GetWindowLongPtrW(w, GWLP_USERDATA);
    switch (m) {
      case WM_CLOSE: if (self) self->closing = true; return 0;
      case WM_SIZE: if (self) { self->width = LOWORD(b); self->height = HIWORD(b); self->resized = true; } return 0;
      case WM_ERASEBKGND: return 1;
      case WM_SYSKEYDOWN: if (self && a == VK_RETURN && !(b & (1 << 30))) { self->whole_screen(); return 0; } break;
      case WM_SYSCHAR: if (a == VK_RETURN) return 0; break;       // no beep for Alt+Enter
      case WM_SYSCOMMAND: if ((a & 0xFFF0) == SC_KEYMENU || (a & 0xFFF0) == SC_SCREENSAVE || (a & 0xFFF0) == SC_MONITORPOWER) return 0; break;
    }
    return DefWindowProcW(w, m, a, b);
  }
};
#else
class Window {
public:
  bool closing = false, resized = false;
  uint32_t width = 1280, height = 720;
  bool open() { return true; }
  void* program() const { return nullptr; }
  void* handle() const { return nullptr; }
  void pump() {}
  void title(const std::string&) {}
  driver::Pads pads() { driver::Pads p; p.player[0].kind = os::PadKind::Pro; return p; }
};
#endif

// The game hands over sound while it runs; another thread feeds it to the speakers. See host/README.md.
class Speakers {
public:
#ifdef _WIN32
  Speakers() {
    int16_t silence[2 * sound::PAIRS]{};
    for (int i = 0; i < 16; ++i) queue_.submit(sound::TV, silence);     // 48 ms to start with
    stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    thread_ = std::thread([this] {
      host::windows::Output out;
      HRESULT r = out.start(queue_);
      if (FAILED(r)) { std::fprintf(stderr, "no sound: error %08lX\n", (unsigned long)r); return; }
      HANDLE wake[] = {stop_, out.event()};
      while (WaitForMultipleObjects(2, wake, FALSE, 2000) == WAIT_OBJECT_0 + 1)
        if (FAILED(r = out.refill(queue_))) { std::fprintf(stderr, "the sound stopped: error %08lX\n", (unsigned long)r); break; }
    });
  }
  ~Speakers() { if (stop_) SetEvent(stop_); if (thread_.joinable()) thread_.join(); if (stop_) CloseHandle(stop_); }
  void take(sound::Device d, const int16_t* pairs) { queue_.submit(d, pairs); }
  uint64_t dropped() const { return queue_.dropped(); }
  uint64_t silenced() const { return queue_.silenced(); }

private:
  host::PcmPipe<> queue_;
  HANDLE stop_ = nullptr;
  std::thread thread_;
#else
  void take(sound::Device, const int16_t*) {}
  uint64_t dropped() const { return 0; }
  uint64_t silenced() const { return 0; }
#endif
};

// Sleeps most of the way and watches the clock for the rest.
inline void wait_until(Clock::time_point t) {
  const auto almost = t - std::chrono::microseconds(1500);
  if (Clock::now() < almost) std::this_thread::sleep_until(almost);
  while (Clock::now() < t) std::this_thread::yield();
}
}  // namespace play
