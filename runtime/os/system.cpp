// Messages, loading libraries, information about the console, and ending. SPDX-License-Identifier: GPL-3.0-or-later
#include "os.h"
#include <bit>
#include <cstdio>
#include <cstdlib>

namespace os {
#define OS(name) static void name(Context& c, uint8_t*)
void (*print)(const char*, size_t);
static void say(const std::string& s) { if (print) print(s.data(), s.size()); }

// ---- printf ----
// Whole numbers come from r3-r10, floats from f1-f8, the rest from the caller's stack. A 64-bit number
// starts at an odd register. va_list: bytes used of each, then the stack part, then the saved registers.
struct Args {
  Context& c; uint32_t list; int g, f; uint32_t stack;
  Args(Context& c, int first) : c(c), list(0), g(first), f(0), stack(c.r[1] + 8) {}
  Args(Context& c, uint32_t l) : c(c), list(l), g((int)ppc::ld8(c, ppc::g_memory, l)), f((int)ppc::ld8(c, ppc::g_memory, l + 1)), stack(rd32(l + 4)) {}
  uint32_t reg(int n) { return list ? rd32(rd32(list + 8) + n * 4) : c.r[3 + n]; }
  uint32_t word() { if (g < 8) return reg(g++); stack += 4; return rd32(stack - 4); }
  uint64_t wide() {
    g += g & 1;
    if (g < 8) { g += 2; return (uint64_t)reg(g - 2) << 32 | reg(g - 1); }
    stack = ((stack + 7) & ~7u) + 8;
    return rd64(stack - 8);
  }
  double real() {
    if (f < 8) { ++f; return list ? std::bit_cast<double>(rd64(rd32(list + 8) + 32 + (f - 1) * 8)) : c.f[f].ps0; }
    stack = ((stack + 7) & ~7u) + 8;
    return std::bit_cast<double>(rd64(stack - 8));
  }
};
static std::string print_list(Args a, uint32_t fmt) {
  const std::string f = text(a.c, fmt);
  std::string out; char piece[512];
  for (size_t i = 0; i < f.size(); ++i) {
    if (f[i] != '%') { out += f[i]; continue; }
    const size_t from = i++;
    std::string spec = "%"; int precision = -1, longs = 0, width = 0;
    while (i < f.size() && std::strchr("-+ #0", f[i])) spec += f[i++];
    auto number = [&](int limit) {
      int v = 0;
      if (i < f.size() && f[i] == '*') { v = (int)a.word(); ++i; }
      else while (i < f.size() && f[i] >= '0' && f[i] <= '9') { if (v < 100000) v = v * 10 + f[i] - '0'; ++i; }
      return v > limit ? limit : v < -limit ? -limit : v;
    };
    if ((width = number(256))) spec += std::to_string(width);
    if (i < f.size() && f[i] == '.') { ++i; precision = number(4096); if (precision >= 0) spec += "." + std::to_string(precision > 200 ? 200 : precision); }
    while (i < f.size() && std::strchr("hlLjzt", f[i])) { longs += f[i] == 'l' ? 1 : f[i] == 'j' ? 2 : f[i] == 'h' ? -1 : 0; ++i; }
    if (i >= f.size()) { out += f.substr(from); break; }
    const char k = f[i]; int n = 0;
    switch (k) {
      case 'd': case 'i': {
        const long long v = longs >= 2 ? (long long)a.wide() : longs == -1 ? (int16_t)a.word() : longs <= -2 ? (int8_t)a.word() : (int32_t)a.word();
        n = std::snprintf(piece, sizeof piece, (spec + "lld").c_str(), v); break;
      }
      case 'u': case 'x': case 'X': case 'o': {
        const unsigned long long v = longs >= 2 ? a.wide() : longs == -1 ? (uint16_t)a.word() : longs <= -2 ? (uint8_t)a.word() : a.word();
        n = std::snprintf(piece, sizeof piece, (spec + "ll" + k).c_str(), v); break;
      }
      case 'c': n = std::snprintf(piece, sizeof piece, (spec + "c").c_str(), (int)a.word()); break;
      case 'p': n = std::snprintf(piece, sizeof piece, "%08X", a.word()); break;
      case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': n = std::snprintf(piece, sizeof piece, (spec + k).c_str(), a.real()); break;
      case 's': {                                        // read no further than the precision: it may not end in zero
        const uint32_t at = a.word(); std::string s;
        if (!at) s = "(null)";
        else for (uint32_t p = at; precision < 0 ? p - at < 4096 : p - at < (uint32_t)precision; ++p) { const char ch = (char)ppc::ld8(a.c, ppc::g_memory, p); if (!ch) break; s += ch; }
        if (precision >= 0 && s.size() > (size_t)precision) s.resize(precision);
        const size_t w = (size_t)std::abs(width);
        const bool left = width < 0 || spec.find('-') != std::string::npos;
        if (s.size() < w) s.insert(left ? s.size() : 0, w - s.size(), ' ');
        out += s; continue;
      }
      case '%': out += '%'; continue;
      default: out += f.substr(from, i - from + 1); continue;
    }
    if (n > 0) out.append(piece, (size_t)n < sizeof piece ? (size_t)n : sizeof piece - 1);
  }
  return out;
}
std::string format(Context& c, uint32_t fmt, int first) { return print_list(Args(c, first), fmt); }
std::string format_list(Context& c, uint32_t fmt, uint32_t list) { return print_list(Args(c, list), fmt); }

OS(OSReport) { say(format(c, arg(c, 0), 1)); }
OS(OSVReport) { say(format_list(c, arg(c, 0), arg(c, 1))); }
OS(COSWarn) { say("[warning " + std::to_string((int)arg(c, 0)) + "] " + format(c, arg(c, 1), 2)); }
OS(OSConsoleWrite) {
  const uint32_t n = arg(c, 1); const uint8_t* p = ppc::span(arg(c, 0), n, false);
  if (p && print) print(reinterpret_cast<const char*>(p), n);
}
OS(OSPanic) {
  { std::string s = "The game stopped itself: " + text(c, arg(c, 0)) + ":" + std::to_string(arg(c, 1)) + ": " + format(c, arg(c, 2), 3);
    std::fprintf(stderr, "%s\n", s.c_str()); }
  stop(c, "OSPanic");
}

// ---- libraries: none can be loaded yet, which the console reports as "not found" ----
OS(OSDynLoad_SetAllocator) { wr32(DYNLOAD_ALLOC, arg(c, 0)); wr32(DYNLOAD_ALLOC + 4, arg(c, 1)); ret(c, 0); }
OS(OSDynLoad_GetAllocator) { const uint32_t a = arg(c, 0), f = arg(c, 1); wr32(a, rd32(DYNLOAD_ALLOC)); wr32(f, rd32(DYNLOAD_ALLOC + 4)); ret(c, 0); }
OS(OSDynLoad_Acquire) { if (const uint32_t out = arg(c, 1)) wr32(out, 0); ret(c, 0xFFFCFFE9); }
OS(OSDynLoad_FindExport) {
  if (arg(c, 0) == ~0u) stop(c, "a name looked up in the game itself");
  wr32(arg(c, 3), 0); ret(c, ~0u);
}
OS(OSDynLoad_Release) { (void)c; }

// ---- information ----
OS(OSGetSystemInfo) { ret(c, SYSTEM_INFO); }
OS(OSIsDebuggerPresent) { ret(c, 0); }
OS(OSEnableHomeButtonMenu) { ret(c, 1); }
OS(nothing) { (void)c; }

// ---- ending ----
OS(_Exit) { const uint32_t code = arg(c, 0); wr32(ENDED, 1); wr32(ENDED + 4, code); for (;;) sched::wait(0); }
OS(exit) {
  const uint32_t code = arg(c, 0), a = variable("__atexit_cleanup"), s = variable("__stdio_cleanup");
  if (const uint32_t f = a ? rd32(a) : 0) call_guest(c, f, code);
  if (const uint32_t f = s ? rd32(s) : 0) call_guest(c, f);
  c.r[3] = code; _Exit(c, ppc::g_memory);
}
bool finished(uint32_t* code) { if (!rd32(ENDED)) return false; if (code) *code = rd32(ENDED + 4); return true; }

void init_system(Context& c) {
  const uint32_t info[8] = {248625000, 248625000u * 5, rd32(BASE_TIME), rd32(BASE_TIME + 4), 0x80000, 0x200000, 0x80000, 5};
  for (int i = 0; i < 8; ++i) wr32(SYSTEM_INFO + i * 4, info[i]);
  if (const uint32_t v = variable("__gh_FOPEN_MAX")) ppc::st16(c, ppc::g_memory, v, 100);
  if (const uint32_t v = variable("environ")) wr32(v, v + 16);                       // an empty list
  if (const uint32_t v = variable("_iob")) for (uint32_t i = 0; i < 3; ++i) wr32(v + i * 16 + 12, i << 18 | (i ? 2 : 1));
}

#define E(n) {#n, n}
static const Entry list[] = {E(OSReport), E(OSVReport), E(COSWarn), E(OSConsoleWrite), E(OSPanic), E(OSDynLoad_SetAllocator), E(OSDynLoad_GetAllocator), E(OSDynLoad_Acquire),
  E(OSDynLoad_FindExport), E(OSDynLoad_Release), E(OSGetSystemInfo), E(OSIsDebuggerPresent), {"OSIsDebuggerInitialized", OSIsDebuggerPresent}, E(OSEnableHomeButtonMenu),
  {"OSMemoryBarrier", nothing}, {"OSCoherencyBarrier", nothing}, {"OSEnforceInorderIO", nothing}, E(_Exit), E(exit)};
const Module system_module = {"coreinit", list, sizeof list / sizeof *list};
}  // namespace os
