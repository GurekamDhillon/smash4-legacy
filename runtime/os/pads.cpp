// Controllers: GamePad (vpad), Pro Controller (padscore) and GameCube adapter (nn_hpad). And proc_ui, which
// tells the game whether it is on the screen: it always is. SPDX-License-Identifier: GPL-3.0-or-later
#include "os.h"
#include <algorithm>
#include <bit>

namespace os {
#define OS(name) static void name(Context& c, uint8_t*)
// PAD_STATE: what the host set, 8 of 0x20. Then what each kind of reader saw last, 3 x 8 of 0x20:
// {buttons, sample number + 1, time of the next repeat (64 bits), connected as last told, repeat delay, repeat step}
constexpr uint32_t PADS = PAD_STATE, SEEN = PAD_STATE + 0x100, STEP = 0x20;
constexpr uint32_t CONNECT = PAD_STATE + 0x400, SAMPLE = PAD_STATE + 0x480, ADAPTER = PAD_STATE + 0x4E0;   // callbacks: 3 x 8 of each, then the adapter's 2
constexpr uint32_t LATER = PAD_STATE + 0x500, MAX_LATER = 32, KPAD_READY = PAD_STATE + 0x700, ACTIVE = PAD_STATE + 0x704;   // calls to make soon: {function, a, b}
constexpr uint32_t UI_CALLS = PAD_STATE + 0x800, MAX_UI = 64, UI_READY = PAD_STATE + 0xFF0;   // {kind, function, value, order}
constexpr uint64_t SAMPLE_TICKS = sched::TICKS_PER_SECOND / 200;         // controllers report 200 times a second
enum Reader : uint32_t { GAMEPAD = 0, PRO = 1, CUBE = 2 };
static uint32_t u(float v) { return std::bit_cast<uint32_t>(v); }
static float f(uint32_t v) { return std::bit_cast<float>(v); }

void set_pad(int n, const Pad& p) {
  if (n < 0 || n >= MAX_PADS) return;
  const uint32_t at = PADS + (uint32_t)n * STEP;
  // A missing Cube may never be read. Forget its held mask and sample number
  // on removal so a replacement gets a fresh edge, even in the same tick.
  // Leave the connect callback's last notification and other channels alone.
  if (p.kind != PadKind::GameCube && rd32(at) == uint32_t(PadKind::GameCube))
    wr64(SEEN + (CUBE * 8 + (uint32_t)n) * STEP, 0);
  auto axis = [](float v, float lo) { return u(v >= lo ? std::min(v, 1.0f) : v < lo ? lo : 0.0f); };      // not a number: 0
  const uint32_t v[8] = {(uint32_t)p.kind, p.buttons, axis(p.left_x, -1), axis(p.left_y, -1), axis(p.right_x, -1), axis(p.right_y, -1), axis(p.left_trigger, 0), axis(p.right_trigger, 0)};
  for (int i = 0; i < 8; ++i) wr32(at + i * 4, v[i]);
}
static uint32_t pad_of(uint32_t reader, uint32_t channel) {              // 0: no such controller there
  if (channel >= MAX_PADS) return 0;
  if (reader != GAMEPAD) return rd32(PADS + channel * STEP) == reader + 1 ? PADS + channel * STEP : 0;
  if (channel == 0) for (uint32_t i = 0; i < MAX_PADS; ++i) if (rd32(PADS + i * STEP) == 1) return PADS + i * STEP;
  return 0;
}
// Our buttons, in the order of PadButton, as each kind of controller names them
static const uint32_t names[3][17] = {
  {0x8000, 0x4000, 0x2000, 0x1000, 0x20, 0x10, 0x80, 0x40, 8, 4, 2, 0x200, 0x100, 0x800, 0x400, 0x40000, 0x20000},
  {0x10, 0x40, 8, 0x20, 0x2000, 0x200, 0x80, 4, 0x400, 0x1000, 0x800, 1, 0x4000, 2, 0x8000, 0x20000, 0x10000},
  {1, 2, 4, 8, 0x800, 0x400, 0, 0x200, 0x100, 0, 0, 0x80, 0x40, 0x10, 0x20, 0, 0}};
// A stick far enough to one side also counts as a button: left stick left, right, up, down, then the right stick
static const uint32_t sides[3][8] = {{0x40000000, 0x20000000, 0x10000000, 0x08000000, 0x04000000, 0x02000000, 0x01000000, 0x00800000},
  {0x40000, 0x80000, 0x200000, 0x100000, 0x400000, 0x800000, 0x2000000, 0x1000000}, {0x1000, 0x2000, 0x8000, 0x4000, 0x10000, 0x20000, 0x80000, 0x40000}};
static uint32_t held(uint32_t reader, uint32_t pad) {
  const uint32_t b = rd32(pad + 4); uint32_t r = 0;
  for (int i = 0; i < 17; ++i) if (b >> i & 1) r |= names[reader][i];
  for (int s = 0; s < 2; ++s) {
    const float x = f(rd32(pad + 8 + s * 8)), y = f(rd32(pad + 12 + s * 8));
    if (x < -0.5f) r |= sides[reader][s * 4]; if (x > 0.5f) r |= sides[reader][s * 4 + 1]; if (y > 0.5f) r |= sides[reader][s * 4 + 2]; if (y < -0.5f) r |= sides[reader][s * 4 + 3];
  }
  return r;
}
struct Edge { uint32_t hold, pressed, released; bool fresh; };
static Edge look(uint32_t reader, uint32_t channel, uint32_t pad) {      // one new sample at most every 5 ms, as on the console
  const uint32_t s = SEEN + (reader * 8 + channel) * STEP, number = (uint32_t)(sched::now() / SAMPLE_TICKS) + 1;
  Edge e{0, 0, 0, rd32(s + 4) != number};
  if (!e.fresh) return e;
  const uint32_t before = rd32(s);
  e.hold = held(reader, pad); e.pressed = e.hold & ~before; e.released = before & ~e.hold;
  wr32(s, e.hold); wr32(s + 4, number);
  if (const uint32_t step = rd32(s + 0x18); reader != CUBE && e.hold) {
    if (e.pressed) wr64(s + 8, sched::now() + rd32(s + 0x14));
    else if (sched::now() >= rd64(s + 8)) { const uint64_t next = rd64(s + 8) + step; wr64(s + 8, next > sched::now() ? next : sched::now() + step); e.hold |= 0x80000000; }
  }
  return e;
}
static void repeat(Context& c, uint32_t reader) {
  const uint32_t ch = arg(c, 0), s = SEEN + (reader * 8 + ch) * STEP;
  if (ch >= 8) return;
  auto ticks = [](double v) { return v > 0 && v < 60 ? (uint32_t)(v * (double)sched::TICKS_PER_SECOND) : 0; };
  wr32(s + 0x14, ticks(c.f[1].ps0)); wr32(s + 0x18, ticks(c.f[2].ps0));
  wr64(s + 8, sched::now() + rd32(s + 0x14));          // a button already held waits the full delay too
}

// ---- callbacks run on a thread of ours ----
static void later(Context& c, uint32_t fn, uint32_t a, uint32_t b) {
  if (!fn) return;
  for (uint32_t i = 0; i < MAX_LATER; ++i) if (const uint32_t at = LATER + i * 12; !rd32(at)) { wr32(at, fn); wr32(at + 4, a); wr32(at + 8, b); sched::wake(PAD_THREAD + 2); return; }
  stop(c, "too many controller callbacks waiting");
}
OS(pad_loop) {
  for (;;) {
    for (uint32_t i = 0; i < MAX_LATER;) {               // first come, first called: the list closes up behind it
      const uint32_t fn = rd32(LATER), a = rd32(LATER + 4), b = rd32(LATER + 8);
      if (!fn) break;
      for (i = 0; i < (MAX_LATER - 1) * 3; ++i) wr32(LATER + i * 4, rd32(LATER + 12 + i * 4));
      wr32(LATER + (MAX_LATER - 1) * 12, 0);
      call_guest(c, fn, a, b); i = 0;
    }
    if (rd32(LATER)) continue;
    if (!rd32(ACTIVE)) { sched::wait(PAD_THREAD + 2); continue; }        // nobody asked to be told anything yet
    if (sched::wait(PAD_THREAD + 2, SAMPLE_TICKS - sched::now() % SAMPLE_TICKS)) continue;
    bool any_cube = false;
    for (uint32_t r = PRO; r <= CUBE; ++r) for (uint32_t ch = 0; ch < 8; ++ch) {
      const uint32_t k = r * 8 + ch, on = pad_of(r, ch) != 0, told = SEEN + k * STEP + 0x10;
      any_cube |= r == CUBE && on;
      if (rd32(told) != on + 1 && (on || rd32(told))) { const uint32_t fn = rd32(CONNECT + k * 4); if (fn) { wr32(told, on + 1); call_guest(c, fn, ch, on ? 0 : ~0u); } }
      if (r == PRO && on) if (const uint32_t fn = rd32(SAMPLE + k * 4)) call_guest(c, fn, ch);
    }
    if (any_cube) if (const uint32_t fn = rd32(SAMPLE + CUBE * 32)) call_guest(c, fn, 0);
  }
}
static void set_callback(Context& c, uint32_t at) { const uint32_t old = rd32(at); wr32(at, arg(c, 1)); wr32(ACTIVE, 1); sched::wake(PAD_THREAD + 2); ret(c, old); }
static void channel_callback(Context& c, uint32_t base, uint32_t reader) { if (arg(c, 0) < 8) set_callback(c, base + (reader * 8 + arg(c, 0)) * 4); else ret(c, 0); }

// ---- GamePad ----
OS(VPADInit) { (void)c; }
OS(VPADRead) {
  const uint32_t ch = arg(c, 0), to = arg(c, 1), count = arg(c, 2), error = arg(c, 3), p = pad_of(GAMEPAD, ch);
  auto done = [&](uint32_t n, int e) { if (error) wr32(error, (uint32_t)e); ret(c, n); };
  // With no GamePad on the PC, the game still sees one that nobody touches: it cannot be missing on a console
  if (ch != 0) { done(0, -2); return; }
  if (!count) { done(0, -1); return; }
  const uint32_t idle = SEEN + 7 * STEP, number = (uint32_t)(sched::now() / SAMPLE_TICKS) + 1;
  Edge e{0, 0, 0, rd32(idle + 4) != number};
  if (p) e = look(GAMEPAD, 0, p); else wr32(idle + 4, number);
  if (!e.fresh) { done(0, -1); return; }
  fill(c, to, 0, 0xAC);
  wr32(to, e.hold); wr32(to + 4, e.pressed); wr32(to + 8, e.released);
  if (p) for (int i = 0; i < 4; ++i) wr32(to + 0xC + i * 4, rd32(p + 8 + i * 4));
  wr32(to + 0x1C + 8, u(-1.0f)); wr32(to + 0x28, u(1.0f)); wr32(to + 0x34, u(1.0f));        // lying still: gravity down, not turned
  for (int i = 0; i < 3; ++i) { ppc::st16(c, ppc::g_memory, to + 0x52 + 6 + i * 8, 3); wr32(to + 0x6C + i * 16, u(1.0f)); }   // no touch; pointing straight ahead
  ppc::st8(c, ppc::g_memory, to + 0xA1, 0xC0);           // battery full
  done(1, 0);
}
OS(VPADSetBtnRepeat) { repeat(c, GAMEPAD); }
OS(VPADControlMotor) { ret(c, 0); }
OS(VPADGetLcdMode) { if (arg(c, 0) < 2) wr32(arg(c, 1), 0xFF); ret(c, 0); }
OS(VPADGetTVMenuStatus) { ret(c, 0); }
OS(VPADGetTPCalibratedPoint) { copy(c, arg(c, 1), arg(c, 2), 8); }       // nobody can touch it yet
OS(nothing) { (void)c; }
OS(nothing_ok) { ret(c, 0); }

// ---- Pro Controller ----
OS(KPADInit) { (void)c; wr32(KPAD_READY, 1); }
OS(KPADReadEx) {
  const uint32_t ch = arg(c, 0), to = arg(c, 1), count = arg(c, 2), error = arg(c, 3), p = pad_of(PRO, ch);
  auto done = [&](uint32_t n, int e) { if (error) wr32(error, (uint32_t)e); ret(c, n); };
  if (!rd32(KPAD_READY)) { done(0, -5); return; }
  if (!p || ch >= 7) { done(0, -2); return; }
  if (!count) { done(0, -1); return; }
  const Edge e = look(PRO, ch, p);
  if (!e.fresh) { done(0, -1); return; }
  fill(c, to, 0, 0xF0);
  wr32(to + 0x5C, 0x1F000016);                           // a Pro Controller, no error
  wr32(to + 0x60, e.hold); wr32(to + 0x64, e.pressed); wr32(to + 0x68, e.released);
  for (int i = 0; i < 4; ++i) wr32(to + 0x6C + i * 4, rd32(p + 8 + i * 4));
  wr32(to + 0x80, 1);                                    // on a cable
  done(1, 0);
}
OS(KPADSetMaxControllers) { ret(c, arg(c, 0) == 4 || arg(c, 0) == 7 ? 0 : (uint32_t)-4); }
OS(KPADSetBtnRepeat) { repeat(c, PRO); }
OS(KPADSetConnectCallback) { channel_callback(c, CONNECT, PRO); }
OS(KPADSetSamplingCallback) { channel_callback(c, SAMPLE, PRO); }
OS(WPADProbe) { const bool on = arg(c, 0) < 7 && pad_of(PRO, arg(c, 0)); if (arg(c, 1)) wr32(arg(c, 1), on ? 0x1F : 0xFD); ret(c, on ? 0 : ~0u); }
OS(WPADGetInfoAsync) {                                   // sensor, speaker, accessory, low battery, nearly empty, battery, light
  const uint32_t ch = arg(c, 0), to = arg(c, 1); const bool on = ch < 7 && pad_of(PRO, ch);
  if (on) { fill(c, to, 0, 24); ppc::st8(c, ppc::g_memory, to + 20, 4); }
  later(c, arg(c, 2), ch, on ? 0 : ~0u);
  ret(c, on ? 0 : ~0u);
}
OS(WPADControlSpeaker) { later(c, arg(c, 2), arg(c, 0), ~0u); ret(c, ~0u); }              // no Wii Remote, so no speaker
OS(no_remote) { ret(c, ~0u); }
OS(WPADCanSendStreamData) { ret(c, 0); }
OS(WBCSetupCalibration) { ret(c, 0); }                   // no Balance Board, calibration did not start

// Wii Remote speaker codec. The speaker itself stays disconnected. Wut's
// WENCParams is an opaque 32-byte record. Keep our continuation state in
// the guest so that restoring a frame also restores the encoder.
OS(WENCGetEncodeData) {
  const uint32_t state = arg(c, 0), mode = arg(c, 1), samples = arg(c, 2), count = arg(c, 3), out = arg(c, 4);
  if (!state || mode > 1 || !samples || !out || !count || state > 0xFFFFFFE0u ||
      samples + uint64_t(count) * 2 > 0x100000000ull || out + (uint64_t(count) + 1) / 2 > 0x100000000ull) {
    ret(c, 0); return;
  }
  int predictor = 0, step = 127;
  if (mode) {
    predictor = (int32_t)rd32(state); step = (int32_t)rd32(state + 4);
    if (predictor < -32768 || predictor > 32767 || step < 127 || step > 24576) { ret(c, 0); return; }
  }
  // Yamaha ADPCM. Quantize against the current step, then make the same
  // prediction the remote decoder will. The earlier sample occupies the high nibble.
  constexpr int scale[] = {230, 230, 230, 230, 307, 409, 512, 614};
  uint8_t pair = 0;
  for (uint32_t i = 0; i < count; ++i) {
    const int delta = (int16_t)ppc::ld16(c, ppc::g_memory, samples + i * 2) - predictor;
    const int level = std::min(7, (delta < 0 ? -delta : delta) * 4 / step);
    const int advance = (level * 2 + 1) * step / 8;
    predictor = std::clamp(predictor + (delta < 0 ? -advance : advance), -32768, 32767);
    step = std::clamp(step * scale[level] / 256, 127, 24576);
    const uint8_t code = uint8_t(level | (delta < 0 ? 8 : 0));
    if (i & 1) pair |= code; else pair = uint8_t(code << 4);
    if ((i & 1) || i + 1 == count) ppc::st8(c, ppc::g_memory, out + i / 2, pair);
  }
  wr32(state, (uint32_t)predictor); wr32(state + 4, (uint32_t)step);
  if (!mode) fill(c, state + 8, 0, 24);
  ret(c, count);
}

// ---- GameCube adapter ----
OS(HPADRead) {
  const uint32_t ch = arg(c, 0), to = arg(c, 1), p = pad_of(CUBE, ch);
  if (!p) { fill(c, to, 0, 24); wr32(to + 20, ~0u); ret(c, ~0u); return; }
  const Edge e = look(CUBE, ch, p);
  if (!e.fresh) { ret(c, 0); return; }
  fill(c, to, 0, 24);
  wr32(to, e.hold); wr32(to + 4, e.pressed); wr32(to + 8, e.released);
  auto whole = [](float v) { return (uint32_t)(int)(v < 0 ? v - 0.5f : v + 0.5f) & 0xFF; };
  for (int i = 0; i < 4; ++i) ppc::st8(c, ppc::g_memory, to + 12 + i, whole(f(rd32(p + 8 + i * 4)) * (i < 2 ? 56.0f : 44.0f)));
  for (int i = 0; i < 2; ++i) ppc::st8(c, ppc::g_memory, to + 16 + i, whole(f(rd32(p + 24 + i * 4)) * 150.0f));
  ret(c, 1);
}
OS(HPADSetConnectCallback) { channel_callback(c, CONNECT, CUBE); }
OS(HPADSetSamplingCallback) { if (arg(c, 0) < 2) set_callback(c, SAMPLE + (CUBE * 8 + arg(c, 0)) * 4); }
OS(HPADSetGgggConnectCallback) {                         // the first adapter is always plugged in
  const uint32_t n = arg(c, 0), fn = arg(c, 1);
  if (n < 2) set_callback(c, ADAPTER + n * 4);
  if (n == 0) later(c, fn, 0, 1);
}

// ---- proc_ui ----
OS(ProcUIInitEx) { (void)c; wr32(UI_READY, 1); }
OS(ProcUIInForeground) { ret(c, 1); }
OS(ProcUIProcessMessages) { ret(c, 0); }
static void ui_callback(Context& c) {
  const uint32_t kind = arg(c, 0), order = kind ? 0 - arg(c, 3) : arg(c, 3);
  if (kind > 5) return;
  uint32_t i = 0;
  while (i < MAX_UI && rd32(UI_CALLS + i * 16 + 4) && (int32_t)rd32(UI_CALLS + i * 16 + 12) <= (int32_t)order) ++i;
  if (rd32(UI_CALLS + (MAX_UI - 1) * 16 + 4) || i == MAX_UI) stop(c, "too many proc_ui callbacks");
  for (uint32_t k = (MAX_UI - 1) * 4; k-- > i * 4;) wr32(UI_CALLS + k * 4 + 16, rd32(UI_CALLS + k * 4));
  const uint32_t v[4] = {kind, arg(c, 1), arg(c, 2), order};
  for (int k = 0; k < 4; ++k) wr32(UI_CALLS + i * 16 + k * 4, v[k]);
}
OS(ProcUIRegisterCallback) { ui_callback(c); }
OS(ProcUIShutdown) {                                     // the "exit" callbacks. On the console each runs on its own core; here on the caller's
  (void)c;
  if (!rd32(UI_READY)) return;
  wr32(UI_READY, 0);
  for (uint32_t i = 0; i < MAX_UI; ++i) if (const uint32_t at = UI_CALLS + i * 16, fn = rd32(at + 4); fn && rd32(at) == 2) call_guest(c, fn, rd32(at + 8));
  fill(c, UI_CALLS, 0, MAX_UI * 16);
}

void init_pads(Context& c) {
  fill(c, PAD_STATE, 0, 0x1000);
  if (!make_thread(c, PAD_THREAD, native(pad_loop), 0, 0, STACKS + 9 * STACK_STEP, 0x10000, -1, 4)) stop(c, "no room for the controllers' thread");
  sched::resume(PAD_THREAD);
}

#define E(n) {#n, n}
static const Entry vpad[] = {E(VPADInit), E(VPADRead), E(VPADSetBtnRepeat), E(VPADControlMotor), {"VPADStopMotor", nothing}, {"VPADEnableStickCrossClamp", nothing}, {"VPADSetAccParam", nothing},
  E(VPADGetLcdMode), E(VPADGetTVMenuStatus), E(VPADGetTPCalibratedPoint)};
static const Entry padscore[] = {E(KPADInit), {"KPADInitEx", KPADInit}, E(KPADReadEx), E(KPADSetMaxControllers), E(KPADSetBtnRepeat), E(KPADSetConnectCallback), E(KPADSetSamplingCallback), E(WPADProbe),
  E(WBCSetupCalibration), E(WENCGetEncodeData),
  E(WPADGetInfoAsync), E(WPADControlSpeaker), {"WPADSendStreamData", no_remote}, E(WPADCanSendStreamData), {"WPADInit", nothing}, {"WPADDisconnect", nothing}, {"WPADControlMotor", nothing},
  {"WPADEnableURCC", nothing}, {"WPADRegisterAllocator", nothing}, {"WPADSetExtensionCallback", nothing_ok}, {"KPADDisableDPD", nothing}, {"KPADEnableStickCrossClamp", nothing}, {"KPADReset", nothing},
  {"KPADSetAccParam", nothing}, {"KPADSetControlDpdCallback", nothing}, {"KPADSetControlMplsCallback", nothing}, {"KPADSetDistParam", nothing}, {"KPADSetFSStickClamp", nothing}, {"KPADSetHoriParam", nothing}, {"KPADSetPosParam", nothing}};
static const Entry hpad[] = {{"HPADInit", nothing_ok}, E(HPADRead), {"HPADControlMotor", nothing_ok}, E(HPADSetConnectCallback), E(HPADSetSamplingCallback), E(HPADSetGgggConnectCallback)};
static const Entry proc_ui[] = {E(ProcUIInitEx), E(ProcUIInForeground), E(ProcUIProcessMessages), {"ProcUISubProcessMessages", ProcUIProcessMessages}, E(ProcUIRegisterCallback),
  {"ProcUIRegisterCallbackCore", ProcUIRegisterCallback}, E(ProcUIShutdown), {"ProcUIDrawDoneRelease", nothing}};
const Module vpad_module = {"vpad", vpad, sizeof vpad / sizeof *vpad};
const Module padscore_module = {"padscore", padscore, sizeof padscore / sizeof *padscore};
const Module hpad_module = {"nn_hpad", hpad, sizeof hpad / sizeof *hpad};
const Module proc_ui_module = {"proc_ui", proc_ui, sizeof proc_ui / sizeof *proc_ui};
}  // namespace os
