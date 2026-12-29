// The console's sound library, snd_core ("AX"): 96 voices, mixed every 3 ms of counted time.
//
// The mix itself is part of the game's state, because the game gets the samples back: its own effects run on them.
// So it always happens, also when frames are played again, and gives the same bits on every computer.
// Voices, buffers and callbacks all live in guest memory at SOUND_STATE. The larger structures there are in the
// host's byte order: the game never reads those. Behavior as in Cemu; the code is ours.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../sound/output.h"
#include "os.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace sound { void (*sink)(Device, const int16_t*); }
namespace os {
#define OS(name) static void name(Context& c, uint8_t*)
constexpr int VOICES = 96, SAMPLES = 96, OUT = sound::PAIRS, TV_CHANNELS = 6, PAD_CHANNELS = 4, BUSES = 4, AUX = 3;
constexpr uint32_t PRIORITIES = 32;

// What a voice does. `Set` is what the game asked for, `Play` what the mixer uses. Changes pass from one to the other
// at the start of a 3 ms frame, each kind with its own bit, and not while a thread holds the voice.
struct Mix { uint16_t vol; int16_t delta; };
struct Voice {
  uint16_t filter, type, state, remote;                  // filter 0: low-pass, 1: linear, 2: no change of speed
  uint16_t format, loop;
  uint32_t ratio;                                        // speed, 16.16
  uint64_t loop_at, end_at, at;                          // whole addresses, counted in samples of the format
  int16_t coef[16]; uint16_t gain, scale; int16_t y1, y2;
  uint16_t loop_scale; int16_t loop_y1, loop_y2;
  uint16_t frac; int16_t past[4];
  uint16_t ve; int16_t ve_delta;
  uint16_t lpf_on; int16_t lpf_y, lpf_a, lpf_b;
  uint16_t bq_on; int16_t bq_x1, bq_x2, bq_y1, bq_y2, bq_b0, bq_b1, bq_b2, bq_a1, bq_a2;
  Mix tv[TV_CHANNELS][BUSES], pad[2][PAD_CHANNELS][BUSES], wii[4][BUSES];
  uint16_t unused;
  uint32_t loops;
};
enum : uint32_t { S_FILTER = 1, S_MIX = 0x12, S_STATE = 4, S_TYPE = 8, S_VE = 0x100, S_OFFSETS = 0x400, S_LOOP = 0x800, S_LOOP_AT = 0x1000, S_END_AT = 0x2000, S_AT = 0x4000,
  S_ADPCM = 0x8000, S_SRC = 0x10000, S_RATIO = 0x20000, S_ADPCM_LOOP = 0x40000, S_LPF = 0x80000, S_LPF_COEF = 0x100000, S_BIQUAD = 0x200000, S_BIQUAD_COEF = 0x400000, S_REMOTE = 0x800000 };
// The structure the game sees, 0x58 bytes a voice
enum : uint32_t { V_INDEX = 0, V_STATE = 4, V_MIXER = 0xC, V_PRIORITY = 0x1C, V_CALL = 0x20, V_USER = 0x24, V_SYNC = 0x28, V_OFFSETS = 0x34, V_CALL_EX = 0x48, V_REASON = 0x4C, V_SIZE = 0x58 };
enum : uint32_t { PCM8 = 0x19, PCM16 = 0xA, ADPCM = 0 };

constexpr uint32_t READY = SOUND_STATE, BUSY = SOUND_STATE + 4, STOP = SOUND_STATE + 8, PERIOD = SOUND_STATE + 0x10, NEXT_ORDER = SOUND_STATE + 0x18, AUX_NOW = SOUND_STATE + 0x20,
  DEFAULT_MIXER = SOUND_STATE + 0x24, FREE_COUNT = SOUND_STATE + 0x28, ON_FRAME = SOUND_STATE + 0x2C, MASTER = SOUND_STATE + 0x30, HOLDERS = SOUND_STATE + 0x38,
  FINAL_CALLS = SOUND_STATE + 0x40, AUX_CALLS = SOUND_STATE + 0x50, AUX_RETURN = SOUND_STATE + 0xC0, HISTORY = SOUND_STATE + 0xD0, ON_APP = SOUND_STATE + 0x100, APP_CALLS = 64,
  FREE_LIST = SOUND_STATE + 0x200, HOLDER_LIST = SOUND_STATE + 0x400, VOICE_HOLDERS = SOUND_STATE + 0x700, ORDER = SOUND_STATE + 0xA00, ARGUMENTS = SOUND_STATE + 0xE00,
  VISIBLE = SOUND_STATE + 0x1000, SET = SOUND_STATE + 0x4000, PLAY = SOUND_STATE + 0x14000, MIX_TV = SOUND_STATE + 0x24000, MIX_PAD = SOUND_STATE + 0x28000,
  AUX_TV = SOUND_STATE + 0x30000, AUX_PAD = SOUND_STATE + 0x36000, OUT_TV = SOUND_STATE + 0x3E000, OUT_PAD = SOUND_STATE + 0x3F000;
constexpr uint32_t AUX_TV_STEP = SAMPLES * TV_CHANNELS * 4, AUX_PAD_STEP = SAMPLES * PAD_CHANNELS * 4;
static_assert(sizeof(Voice) % 4 == 0 && VISIBLE + VOICES * V_SIZE <= SET && VOICES * sizeof(Voice) <= PLAY - SET);
static_assert(AUX_TV_STEP * AUX * 2 <= AUX_PAD - AUX_TV && AUX_PAD_STEP * AUX * 2 * 2 <= OUT_TV - AUX_PAD && OUT * TV_CHANNELS * 4 <= OUT_PAD - OUT_TV);
static_assert(SAMPLES * TV_CHANNELS * BUSES * 4 <= MIX_PAD - MIX_TV && SAMPLES * PAD_CHANNELS * BUSES * 2 * 4 <= AUX_TV - MIX_PAD);

template <typename T> static T* at(uint32_t ea, uint32_t n = 1) { return reinterpret_cast<T*>(ppc::span(ea, n * (uint32_t)sizeof(T), true)); }
template <typename T> static const T* read_at(uint32_t ea, uint32_t n) { return reinterpret_cast<const T*>(ppc::span(ea, n * (uint32_t)sizeof(T), false)); }
static Voice& set_of(uint32_t i) { return *at<Voice>(SET + i * (uint32_t)sizeof(Voice)); }
static Voice& play_of(uint32_t i) { return *at<Voice>(PLAY + i * (uint32_t)sizeof(Voice)); }
static uint32_t index_of(Context& c, uint32_t v) { const uint32_t i = (v - VISIBLE) / V_SIZE; if (v < VISIBLE || i >= VOICES || VISIBLE + i * V_SIZE != v) stop(c, "a voice that does not exist"); return i; }
static uint16_t r16(Context& c, uint32_t a) { return (uint16_t)ppc::ld16(c, ppc::g_memory, a); }
static void w16(Context& c, uint32_t a, uint32_t v) { ppc::st16(c, ppc::g_memory, a, v); }
static uint16_t half(Context& c, int n) { return (uint16_t)arg(c, n); }
static uint32_t me() { return sched::self().handle; }
static uint32_t negative(int v) { return (uint32_t)-v; }

// ---- who holds what ----
static bool held(uint32_t i) { return rd32(VOICE_HOLDERS + i * 8) != 0; }
static void touched(uint32_t v, uint32_t i, uint32_t what) {
  wr32(v + V_SYNC, rd32(v + V_SYNC) | what);
  if (rd32(HOLDERS) && !rd32(BUSY) && !held(i)) wr32(VOICE_HOLDERS + i * 8, me());      // until AXUserEnd
}
static int holder_index(uint32_t t) { for (uint32_t i = 0; i < rd32(HOLDERS); ++i) if (rd32(HOLDER_LIST + i * 8) == t) return (int)i; return -1; }
OS(AXUserIsProtected) { ret(c, rd32(HOLDERS) != 0); }
OS(AXUserBegin) {
  if (rd32(BUSY)) { ret(c, negative(2)); return; }
  int i = holder_index(me());
  if (i < 0) { const uint32_t n = rd32(HOLDERS); if (n >= VOICES) { ret(c, negative(4)); return; } i = (int)n; wr32(HOLDER_LIST + n * 8, me()); wr32(HOLDER_LIST + n * 8 + 4, 0); wr32(HOLDERS, n + 1); }
  const uint32_t at_ = HOLDER_LIST + (uint32_t)i * 8 + 4, n = rd32(at_) + 1;
  wr32(at_, n); ret(c, n);
}
OS(AXUserEnd) {
  if (rd32(BUSY)) { ret(c, negative(2)); return; }
  const int i = holder_index(me());
  if (i < 0) { ret(c, negative(3)); return; }
  const uint32_t at_ = HOLDER_LIST + (uint32_t)i * 8, n = rd32(at_ + 4) - 1;
  wr32(at_ + 4, n);
  if (!n) {
    for (uint32_t k = (uint32_t)i + 1; k < rd32(HOLDERS); ++k) wr64(HOLDER_LIST + (k - 1) * 8, rd64(HOLDER_LIST + k * 8));
    wr32(HOLDERS, rd32(HOLDERS) - 1);
    for (uint32_t v = 0; v < VOICES; ++v) if (rd32(VOICE_HOLDERS + v * 8) == me() && !rd32(VOICE_HOLDERS + v * 8 + 4)) wr32(VOICE_HOLDERS + v * 8, 0);
  }
  ret(c, n);
}
OS(AXVoiceBegin) {
  const uint32_t v = arg(c, 0);
  if (!v) { ret(c, negative(1)); return; }
  const uint32_t h = VOICE_HOLDERS + index_of(c, v) * 8;
  if (rd32(BUSY)) { ret(c, negative(2)); return; }
  if (rd32(h) && rd32(h) != me()) { ret(c, negative(1)); return; }
  wr32(h, me()); wr32(h + 4, rd32(h + 4) + 1); ret(c, rd32(h + 4));
}
OS(AXVoiceEnd) {
  const uint32_t v = arg(c, 0);
  if (!v) { ret(c, negative(1)); return; }
  const uint32_t h = VOICE_HOLDERS + index_of(c, v) * 8;
  if (rd32(BUSY)) { ret(c, negative(2)); return; }
  if (rd32(h) != me()) { ret(c, negative(rd32(h) ? 1 : 3)); return; }
  if (rd32(h + 4)) wr32(h + 4, rd32(h + 4) - 1);
  if (!rd32(h + 4) && holder_index(me()) < 0) wr32(h, 0);
  ret(c, rd32(h + 4));
}
OS(AXVoiceIsProtected) { const uint32_t h = rd32(VOICE_HOLDERS + index_of(c, arg(c, 0)) * 8); ret(c, rd32(BUSY) ? h != 0 : h != me()); }   // as Cemu: "not held by you"

// ---- getting and giving back voices ----
static void clear_voice(uint32_t v, uint32_t i) {
  Voice& s = set_of(i);
  wr32(v + V_STATE, 0); wr32(v + V_SYNC, S_STATE | S_SRC | S_LPF | S_BIQUAD | S_REMOTE | S_FILTER | S_MIX);
  s.state = 0; s.remote = 0; s.bq_on = 0; s.lpf_on = 0; s.frac = 0; s.filter = 0; s.loops = 0;
  std::memset(s.past, 0, sizeof s.past); std::memset(s.tv, 0, sizeof s.tv); std::memset(s.pad, 0, sizeof s.pad); std::memset(s.wii, 0, sizeof s.wii);
  play_of(i).loops = 0;
  wr32(v + V_MIXER, rd32(DEFAULT_MIXER));
}
static void queue_voice(uint32_t v, uint32_t i, uint32_t priority) { wr32(v + V_PRIORITY, priority); wr64(ORDER + i * 8, rd64(NEXT_ORDER)); wr64(NEXT_ORDER, rd64(NEXT_ORDER) + 1); }
static uint32_t oldest(uint32_t priority) {
  uint32_t best = VOICES;
  for (uint32_t i = 0; i < VOICES; ++i) if (rd32(VISIBLE + i * V_SIZE + V_PRIORITY) == priority && (best == VOICES || rd64(ORDER + i * 8) < rd64(ORDER + best * 8))) best = i;
  return best;
}
static uint32_t acquire(Context& c, uint32_t priority, uint32_t call, uint32_t call_ex, uint32_t user) {
  if (!priority || priority >= PRIORITIES) stop(c, "AXAcquireVoice: a priority that does not exist");
  uint32_t i = VOICES;
  if (const uint32_t n = rd32(FREE_COUNT)) { wr32(FREE_COUNT, n - 1); i = rd32(FREE_LIST + (n - 1) * 4); }
  else {                                                 // take one from the least important, and tell its owner
    for (uint32_t p = 1; p < priority && i == VOICES; ++p) i = oldest(p);
    if (i == VOICES) return 0;
    const uint32_t v = VISIBLE + i * V_SIZE;
    queue_voice(v, i, priority);                         // first, so the callback cannot make us take it twice
    if (const uint32_t f = rd32(v + V_CALL)) call_guest(c, f, v);
    wr32(v + V_REASON, 0);
    if (const uint32_t f = rd32(v + V_CALL_EX)) call_guest(c, f, v, rd32(v + V_USER), 0);
    wr64(VOICE_HOLDERS + i * 8, 0);
  }
  const uint32_t v = VISIBLE + i * V_SIZE;
  queue_voice(v, i, priority);
  wr32(v + V_CALL, call); wr32(v + V_CALL_EX, call_ex); wr32(v + V_USER, user);
  clear_voice(v, i);
  return v;
}
OS(AXAcquireVoice) { const uint32_t p = arg(c, 0), f = arg(c, 1), u = arg(c, 2); ret(c, acquire(c, p, f, 0, u)); }
OS(AXAcquireVoiceEx) { const uint32_t p = arg(c, 0), f = arg(c, 1), u = arg(c, 2); ret(c, acquire(c, p, 0, f, u)); }
OS(AXFreeVoice) {
  const uint32_t v = arg(c, 0), i = index_of(c, v);
  if (!rd32(v + V_PRIORITY)) return;
  wr64(VOICE_HOLDERS + i * 8, 0);
  clear_voice(v, i);
  wr32(v + V_PRIORITY, 0); wr32(v + V_CALL, 0); wr32(v + V_CALL_EX, 0);
  const uint32_t n = rd32(FREE_COUNT); wr32(FREE_LIST + n * 4, i); wr32(FREE_COUNT, n + 1);
}

// ---- settings of a voice ----
#define VOICE(name) \
  static void name##_(Context& c, uint32_t v, uint32_t i, Voice& s); \
  OS(name) { const uint32_t v = arg(c, 0), i = index_of(c, v); name##_(c, v, i, set_of(i)); } \
  static void name##_([[maybe_unused]] Context& c, [[maybe_unused]] uint32_t v, [[maybe_unused]] uint32_t i, [[maybe_unused]] Voice& s)
VOICE(AXSetVoiceState) { const uint32_t n = arg(c, 1); if (rd32(v + V_STATE) == n) return; wr32(v + V_STATE, n); s.state = (uint16_t)n; touched(v, i, S_STATE); }
VOICE(AXIsVoiceRunning) { ret(c, s.state == 1); }
VOICE(AXSetVoiceType) { s.type = half(c, 1); touched(v, i, S_TYPE); }
VOICE(AXSetVoiceMixerSelect) { const uint32_t old = rd32(v + V_MIXER); wr32(v + V_MIXER, arg(c, 1)); ret(c, old); }
VOICE(AXSetVoicePriority) { const uint32_t p = arg(c, 1); if (!p || p >= PRIORITIES) stop(c, "AXSetVoicePriority: a priority that does not exist"); if (rd32(v + V_PRIORITY)) queue_voice(v, i, p); }
VOICE(AXSetVoiceSrcType) { static const uint16_t kind[5] = {2, 1, 0, 0, 0}; if (arg(c, 1) > 4) stop(c, "AXSetVoiceSrcType: an unknown filter"); s.filter = kind[arg(c, 1)]; touched(v, i, S_FILTER); }
VOICE(AXSetVoiceSrcRatio) {
  const double r = c.f[1].ps0 * 65536.0;
  const uint32_t n = r > 0 ? r < 0x80000 ? (uint32_t)r : 0x80000 : 0;
  if (n != s.ratio) { s.ratio = n; touched(v, i, S_RATIO); }
  ret(c, 0);
}
VOICE(AXSetVoiceSrc) {
  const uint32_t p = arg(c, 1);
  s.ratio = (uint32_t)r16(c, p) << 16 | r16(c, p + 2); s.frac = r16(c, p + 4);
  for (uint32_t k = 0; k < 4; ++k) s.past[k] = (int16_t)r16(c, p + 6 + k * 2);
  wr32(v + V_SYNC, rd32(v + V_SYNC) & ~(uint32_t)S_RATIO); touched(v, i, S_SRC);
}
VOICE(AXSetVoiceAdpcm) {
  const uint32_t p = arg(c, 1);
  for (uint32_t k = 0; k < 16; ++k) s.coef[k] = (int16_t)r16(c, p + k * 2);
  s.gain = r16(c, p + 32); s.scale = r16(c, p + 34); s.y1 = (int16_t)r16(c, p + 36); s.y2 = (int16_t)r16(c, p + 38); touched(v, i, S_ADPCM);
}
VOICE(AXSetVoiceAdpcmLoop) {
  const uint32_t p = arg(c, 1);
  s.loop_scale = r16(c, p);
  if (!s.type) { s.loop_y1 = (int16_t)r16(c, p + 2); s.loop_y2 = (int16_t)r16(c, p + 4); }      // a stream keeps the last samples instead
  touched(v, i, S_ADPCM_LOOP);
}
VOICE(AXSetVoiceVe) { const uint32_t p = arg(c, 1); s.ve = r16(c, p); s.ve_delta = (int16_t)r16(c, p + 2); touched(v, i, S_VE); }
VOICE(AXSetVoiceLpf) { const uint32_t p = arg(c, 1); s.lpf_on = r16(c, p); s.lpf_y = (int16_t)r16(c, p + 2); s.lpf_a = (int16_t)r16(c, p + 4); s.lpf_b = (int16_t)r16(c, p + 6); touched(v, i, S_LPF); }
VOICE(AXSetVoiceLpfCoefs) { s.lpf_a = (int16_t)half(c, 1); s.lpf_b = (int16_t)half(c, 2); touched(v, i, S_LPF_COEF); }
VOICE(AXSetVoiceBiquad) {
  const uint32_t p = arg(c, 1);
  s.bq_on = r16(c, p);
  int16_t* const to[9] = {&s.bq_x1, &s.bq_x2, &s.bq_y1, &s.bq_y2, &s.bq_b0, &s.bq_b1, &s.bq_b2, &s.bq_a1, &s.bq_a2};
  for (uint32_t k = 0; k < 9; ++k) *to[k] = (int16_t)r16(c, p + 2 + k * 2);
  touched(v, i, S_BIQUAD);
}
VOICE(AXSetVoiceBiquadCoefs) { s.bq_b0 = (int16_t)half(c, 1); s.bq_b1 = (int16_t)half(c, 2); s.bq_b2 = (int16_t)half(c, 3); s.bq_a1 = (int16_t)half(c, 4); s.bq_a2 = (int16_t)half(c, 5); touched(v, i, S_BIQUAD_COEF); }
VOICE(AXSetVoiceRmtOn) { s.remote = half(c, 1); touched(v, i, S_REMOTE); }                       // there are no Wii Remotes to hear it
VOICE(AXSetVoiceRmtIIR) {}
VOICE(AXSetVoiceRmtIIRCoefs) {}

static uint32_t bad_device(uint32_t device, uint32_t which) { return device > 2 ? negative(1) : which >= (device == 0 ? 1u : device == 1 ? 2u : 4u) ? negative(2) : 0; }
OS(AXSetVoiceDeviceMix) {
  const uint32_t v = arg(c, 0), device = arg(c, 1), which = arg(c, 2), p = arg(c, 3);
  if (!v || !p) { ret(c, negative(v ? 3 : 4)); return; }
  if (const uint32_t e = bad_device(device, which)) { ret(c, e); return; }
  const uint32_t i = index_of(c, v);
  Voice& s = set_of(i);
  Mix* to = device == 0 ? s.tv[0] : device == 1 ? s.pad[which][0] : s.wii[which];
  const uint32_t n = (device == 0 ? TV_CHANNELS : device == 1 ? PAD_CHANNELS : 1) * BUSES;
  for (uint32_t k = 0; k < n; ++k) to[k] = {r16(c, p + k * 4), (int16_t)r16(c, p + k * 4 + 2)};
  touched(v, i, S_MIX);
  ret(c, 0);
}

// Offsets. The game counts from its sample data; the mixer keeps whole addresses, so the game may move the data's base
static uint64_t whole(uint32_t format, uint32_t base, uint32_t offset) { return (format == ADPCM ? (uint64_t)base * 2 : format == PCM16 ? base / 2 : base) + offset; }
static bool known(uint32_t format) { return format == ADPCM || format == PCM16 || format == PCM8; }
VOICE(AXSetVoiceOffsets) {
  const uint32_t p = arg(c, 1), format = r16(c, p), base = rd32(p + 16);
  if (!base) return;
  if (!known(format)) stop(c, "AXSetVoiceOffsets: an unknown sample format");
  copy(c, v + V_OFFSETS, p, 20);
  s.format = (uint16_t)format; s.loop = r16(c, p + 2);
  s.loop_at = whole(format, base, rd32(p + 4)); s.end_at = whole(format, base, rd32(p + 8)); s.at = whole(format, base, rd32(p + 12));
  if (format != ADPCM) { std::memset(s.coef, 0, sizeof s.coef); s.scale = 0; s.y1 = s.y2 = 0; s.gain = format == PCM8 ? 0x100 : 0x800; touched(v, i, S_ADPCM); }
  wr32(v + V_SYNC, rd32(v + V_SYNC) & ~(uint32_t)(S_LOOP | S_LOOP_AT | S_END_AT | S_AT));
  touched(v, i, S_OFFSETS);
}
static void offsets_to(Context& c, uint32_t v, const Voice& s, uint32_t p) {
  if (p != v + V_OFFSETS) copy(c, p, v + V_OFFSETS, 20);
  const uint32_t format = r16(c, p), base = rd32(p + 16);
  const uint64_t zero = whole(format, base, 0);
  wr32(p + 4, (uint32_t)(s.loop_at - zero)); wr32(p + 8, (uint32_t)(s.end_at - zero)); wr32(p + 12, (uint32_t)(s.at - zero));
}
VOICE(AXGetVoiceOffsets) { offsets_to(c, v, s, arg(c, 1)); }
VOICE(AXSetVoiceSamplesAddr) { wr32(v + V_OFFSETS + 16, arg(c, 1)); offsets_to(c, v, s, v + V_OFFSETS); }
VOICE(AXSetVoiceLoopOffsetEx) { wr32(v + V_OFFSETS + 16, arg(c, 2)); offsets_to(c, v, s, v + V_OFFSETS); wr32(v + V_OFFSETS + 4, arg(c, 1)); s.loop_at = whole(s.format, arg(c, 2), arg(c, 1)); touched(v, i, S_LOOP_AT); }
VOICE(AXSetVoiceEndOffsetEx) { wr32(v + V_OFFSETS + 16, arg(c, 2)); offsets_to(c, v, s, v + V_OFFSETS); wr32(v + V_OFFSETS + 8, arg(c, 1)); s.end_at = whole(s.format, arg(c, 2), arg(c, 1)); touched(v, i, S_END_AT); }
VOICE(AXGetVoiceCurrentOffsetEx) { wr32(v + V_OFFSETS + 16, arg(c, 1)); offsets_to(c, v, s, v + V_OFFSETS); ret(c, rd32(v + V_OFFSETS + 12)); }
VOICE(AXSetVoiceLoop) { s.loop = half(c, 1); w16(c, v + V_OFFSETS + 2, s.loop); touched(v, i, S_LOOP); }
OS(AXGetVoiceLoopCount) { const uint32_t v = arg(c, 0); ret(c, v ? set_of(index_of(c, v)).loops : 0); }

// ---- samples ----
static uint8_t byte_at(uint64_t a) { if (a < ppc::RAM_SIZE) return ppc::g_memory[a]; const uint8_t* p = a >> 32 ? nullptr : ppc::region((uint32_t)a, 1, false); return p ? *p : 0; }
static int16_t clamp16(int64_t v) { return (int16_t)std::clamp<int64_t>(v, -32768, 32767); }
static int16_t adpcm_step(const int16_t* coef, uint32_t scale, int nibble, int16_t& y1, int16_t& y2) {
  const uint32_t k = (scale >> 4 & 7) * 2;
  const int16_t v = clamp16(((int64_t)coef[k] * y1 + (int64_t)coef[k + 1] * y2 + (int64_t)nibble * (1 << (scale & 15)) * 2048 + 1024) >> 11);
  y2 = y1; y1 = v;
  return v;
}
static int nibble_at(uint64_t n) { const uint8_t b = byte_at(n / 2); return (int8_t)(n & 1 ? b << 4 : b & 0xF0) >> 4; }
static int16_t next_sample(Voice& p) {
  if (p.state != 1) return 0;
  int16_t v;
  uint64_t end = p.end_at;
  if (p.format == ADPCM) {
    if ((end & 15) <= 1) end += 2;                       // 16 half bytes: two of settings, 14 samples. The chip counts them from address 0, so data starts at a multiple of 8
    if (!(p.at & 15)) { p.scale = byte_at(p.at / 2); p.at += 2; }
    v = adpcm_step(p.coef, p.scale, nibble_at(p.at), p.y1, p.y2);
  } else if (p.format == PCM16) v = (int16_t)(byte_at(p.at * 2) << 8 | byte_at(p.at * 2 + 1));
  else v = (int16_t)(byte_at(p.at) << 8);
  if (p.at != end) { ++p.at; return v; }
  if (!p.loop) { p.state = 0; return v; }
  p.at = p.loop_at; ++p.loops;
  if (p.format == ADPCM) { p.scale = p.loop_scale; if (!p.type) { p.y1 = p.loop_y1; p.y2 = p.loop_y2; } }
  return v;
}
// One frame of a voice, in 24 bits. The low-pass filters of the console are not known to us: linear, as in Cemu
static void decode(Voice& p, float* out) {
  if (p.filter == 2) { for (int i = 0; i < SAMPLES; ++i) out[i] = (float)(next_sample(p) * 256); return; }
  uint32_t frac = p.frac;
  for (int i = 0; i < SAMPLES; ++i) {
    for (frac += p.ratio; frac >= 0x10000; frac -= 0x10000) { p.past[3] = p.past[2]; p.past[2] = p.past[1]; p.past[1] = p.past[0]; p.past[0] = next_sample(p); }
    out[i] = (float)((((p.past[1] * (int32_t)(0x10000 - frac)) >> 7) + ((p.past[0] * (int32_t)frac) >> 7)) >> 1);
  }
  p.frac = (uint16_t)frac;
}
static int whole_part(float v) { return v >= 2147483000.0f ? 2147483000 : v > -2147483000.0f ? (int)v : v == v ? -2147483000 : 0; }
static void shape(Voice& p, float* s) {
  if (p.ve != 0x8000 || p.ve_delta) {
    float v = (float)p.ve / 32768.0f; const float d = (float)p.ve_delta / 32768.0f;
    for (int i = 0; i < SAMPLES; ++i) { v += d; s[i] *= v; }
    p.ve = (uint16_t)(p.ve + p.ve_delta * SAMPLES);
  }
  if (p.bq_on) {
    const float b0 = p.bq_b0 / 16384.0f, b1 = p.bq_b1 / 16384.0f, b2 = p.bq_b2 / 16384.0f, a1 = p.bq_a1 / 16384.0f, a2 = p.bq_a2 / 16384.0f;
    float x1 = p.bq_x1, x2 = p.bq_x2, y1 = p.bq_y1, y2 = p.bq_y2;
    for (int i = 0; i < SAMPLES; ++i) {
      const float x = s[i] / 256.0f, y = b0 * x + b1 * x1 + b2 * x2 + a1 * y1 + a2 * y2;
      s[i] = y * 256.0f; x2 = x1; x1 = x; y2 = y1; y1 = std::clamp(y, -32768.0f, 32767.0f);
    }
    p.bq_x1 = clamp16(whole_part(x1)); p.bq_x2 = clamp16(whole_part(x2)); p.bq_y1 = clamp16(whole_part(y1)); p.bq_y2 = clamp16(whole_part(y2));
  }
  if (p.lpf_on) {
    const float a = p.lpf_a / 32767.0f, b = p.lpf_b / 32767.0f;
    float y = (float)p.lpf_y * 256.0f;
    for (int i = 0; i < SAMPLES; ++i) s[i] = y = a * s[i] + b * y;
    p.lpf_y = clamp16(whole_part(y / 256.0f));
  }
}
static void add(const float* s, float* to, Mix& m) {
  if (!m.vol && !m.delta) return;
  float v = (float)m.vol / 32768.0f; const float d = (float)m.delta / 32768.0f;
  for (int i = 0; i < SAMPLES; ++i) { v += d; to[i] += s[i] * v; }
  m.vol = (uint16_t)(m.vol + m.delta * SAMPLES);
}

// ---- a frame ----
static void pass_on(uint32_t v, uint32_t i) {
  Voice &s = set_of(i), &p = play_of(i);
  const uint32_t f = rd32(v + V_SYNC);
  if (!(f & S_STATE)) { s.state = p.state; wr32(v + V_STATE, p.state); }      // first what the mixer did...
  if (!(f & (S_AT | S_OFFSETS))) s.at = p.at;
  if (!(f & S_VE)) s.ve = p.ve;
  if (!(f & S_ADPCM)) { s.scale = p.scale; s.y1 = p.y1; s.y2 = p.y2; }
  if (!(f & S_SRC)) { s.frac = p.frac; std::memcpy(s.past, p.past, sizeof s.past); }
  s.loops = p.loops;
  if (held(i)) return;
  if (f & S_FILTER) p.filter = s.filter;                                      // ...then what the game wants
  if (f & S_MIX) { std::memcpy(p.tv, s.tv, sizeof s.tv); std::memcpy(p.pad, s.pad, sizeof s.pad); std::memcpy(p.wii, s.wii, sizeof s.wii); }
  if (f & S_STATE) p.state = s.state;
  if (f & S_TYPE) p.type = s.type;
  if (f & S_VE) { p.ve = s.ve; p.ve_delta = s.ve_delta; }
  if (f & S_OFFSETS) p.format = s.format;
  if (f & (S_OFFSETS | S_LOOP)) p.loop = s.loop;
  if (f & (S_OFFSETS | S_LOOP_AT)) p.loop_at = s.loop_at;
  if (f & (S_OFFSETS | S_END_AT)) p.end_at = s.end_at;
  if (f & (S_OFFSETS | S_AT)) p.at = s.at;
  if (f & S_ADPCM) { std::memcpy(p.coef, s.coef, sizeof s.coef); p.gain = s.gain; p.scale = s.scale; p.y1 = s.y1; p.y2 = s.y2; }
  if (f & (S_SRC | S_RATIO)) p.ratio = s.ratio;
  if (f & S_SRC) { p.frac = s.frac; std::memcpy(p.past, s.past, sizeof s.past); }
  if (f & S_ADPCM_LOOP) { p.loop_scale = s.loop_scale; p.loop_y1 = s.loop_y1; p.loop_y2 = s.loop_y2; }
  if (f & (S_LPF | S_LPF_COEF)) { p.lpf_a = s.lpf_a; p.lpf_b = s.lpf_b; }
  if (f & S_LPF) { p.lpf_on = s.lpf_on; p.lpf_y = s.lpf_y; }
  if (f & (S_BIQUAD | S_BIQUAD_COEF)) { p.bq_b0 = s.bq_b0; p.bq_b1 = s.bq_b1; p.bq_b2 = s.bq_b2; p.bq_a1 = s.bq_a1; p.bq_a2 = s.bq_a2; }
  if (f & S_BIQUAD) { p.bq_on = s.bq_on; p.bq_x1 = s.bq_x1; p.bq_x2 = s.bq_x2; p.bq_y1 = s.bq_y1; p.bq_y2 = s.bq_y2; }
  if (f & S_REMOTE) p.remote = s.remote;
  wr32(v + V_SYNC, 0);
}
static void mix_voices() {
  float *tv = at<float>(MIX_TV, SAMPLES * TV_CHANNELS * BUSES), *pad = at<float>(MIX_PAD, SAMPLES * PAD_CHANNELS * BUSES * 2);
  std::memset(tv, 0, SAMPLES * TV_CHANNELS * BUSES * 4); std::memset(pad, 0, SAMPLES * PAD_CHANNELS * BUSES * 2 * 4);
  uint8_t order[VOICES]; int n = 0;
  // Writable spans dirty rollback pages. Idle slots only need a write on release.
  const Voice* playing = read_at<Voice>(PLAY, VOICES);
  const Voice* settings = read_at<Voice>(SET, VOICES);
  for (uint32_t i = 0; i < VOICES; ++i) {
    const uint32_t v = VISIBLE + i * V_SIZE;
    if (rd32(v + V_PRIORITY)) { pass_on(v, i); if (playing[i].state == 1) order[n++] = (uint8_t)i; }
    else {
      if (playing[i].state) play_of(i).state = 0;
      if (settings[i].state) set_of(i).state = 0;
    }
  }
  std::sort(order, order + n, [](uint8_t a, uint8_t b) {                       // most important first, then the oldest
    const uint32_t p = rd32(VISIBLE + a * V_SIZE + V_PRIORITY), q = rd32(VISIBLE + b * V_SIZE + V_PRIORITY);
    return p != q ? p > q : rd64(ORDER + a * 8) < rd64(ORDER + b * 8); });
  for (int k = 0; k < n; ++k) {
    Voice& p = play_of(order[k]);
    float s[SAMPLES];
    decode(p, s);
    shape(p, s);
    for (int ch = 0; ch < TV_CHANNELS; ++ch) for (int b = 0; b < BUSES; ++b) add(s, tv + (b * TV_CHANNELS + ch) * SAMPLES, p.tv[ch][b]);
    for (int d = 0; d < 2; ++d) for (int ch = 0; ch < PAD_CHANNELS; ++ch) for (int b = 0; b < BUSES; ++b) add(s, pad + ((d * BUSES + b) * PAD_CHANNELS + ch) * SAMPLES, p.pad[d][ch][b]);
  }
}
// Aux buses: the game's effects get the samples of the frame before
static uint32_t aux_call(uint32_t device, uint32_t which, uint32_t bus) { return AUX_CALLS + ((device == 0 ? 0 : 1 + which) * AUX + bus) * 8; }
static uint32_t aux_buffer(uint32_t device, uint32_t which, uint32_t bus, uint32_t side) {
  return device == 0 ? AUX_TV + (side * AUX + bus) * AUX_TV_STEP : AUX_PAD + ((which * 2 + side) * AUX + bus) * AUX_PAD_STEP;
}
static void effects(Context& c) {
  const uint32_t side = 1 - rd32(AUX_NOW);
  for (uint32_t k = 0; k < 3; ++k) for (uint32_t bus = 0; bus < AUX; ++bus) {
    const uint32_t device = k ? 1 : 0, which = k ? k - 1 : 0, f = rd32(aux_call(device, which, bus)), b = aux_buffer(device, which, bus, side), channels = device ? PAD_CHANNELS : TV_CHANNELS;
    if (!f) continue;
    for (uint32_t ch = 0; ch < channels; ++ch) wr32(ARGUMENTS + ch * 4, b + ch * SAMPLES * 4);
    wr32(ARGUMENTS + 0x20, channels); wr32(ARGUMENTS + 0x24, SAMPLES);
    call_guest(c, f, ARGUMENTS, rd32(aux_call(device, which, bus) + 4), ARGUMENTS + 0x20);
  }
}
static void to_aux(uint32_t device, uint32_t which, const float* mix, uint32_t channels) {   // whole numbers of 16 bits and a little more
  for (uint32_t bus = 0; bus < AUX; ++bus) {
    if (!rd32(aux_call(device, which, bus))) continue;
    uint32_t* to = at<uint32_t>(aux_buffer(device, which, bus, rd32(AUX_NOW)), channels * SAMPLES);
    const float* s = mix + (bus + 1) * channels * SAMPLES;
    for (uint32_t i = 0; i < channels * SAMPLES; ++i) to[i] = __builtin_bswap32((uint32_t)(whole_part(s[i]) >> 8));
  }
}
static void from_aux(uint32_t device, uint32_t which, float* mix, uint32_t channels) {
  for (uint32_t bus = 0; bus < AUX; ++bus) {
    if (!rd32(aux_call(device, which, bus))) continue;
    const uint32_t* s = read_at<uint32_t>(aux_buffer(device, which, bus, 1 - rd32(AUX_NOW)), channels * SAMPLES);
    const float v = (float)rd32(AUX_RETURN + (device ? 0 : bus) * 4) / 32768.0f;
    for (uint32_t i = 0; i < channels * SAMPLES; ++i) mix[i] += (float)(int32_t)__builtin_bswap32(s[i]) * 256.0f * (device ? 1.0f : v);
  }
}
// 96 samples become 144: straight lines between them
static void stretch(const float* s, uint32_t* to, uint32_t history, float volume) {
  float before = std::bit_cast<float>(rd32(history));
  for (int i = 0; i < SAMPLES; i += 2) {
    const float a = s[i] * volume, b = s[i + 1] * volume;
    const float v[3] = {before * 0.66666669f + a * 0.33333331f, a, b * 0.66666669f + a * 0.33333331f};
    for (int k = 0; k < 3; ++k) *to++ = __builtin_bswap32((uint32_t)(whole_part(v[k]) >> 8));
    before = b;
  }
  wr32(history, std::bit_cast<uint32_t>(before));
}
static void send_out(sound::Device device, uint32_t from) {
  if (!sound::sink) return;
  int16_t pairs[OUT * 2];
  const uint32_t* s = reinterpret_cast<const uint32_t*>(ppc::span(from, OUT * 8, false));
  for (int i = 0; i < OUT; ++i) for (int ch = 0; ch < 2; ++ch) pairs[i * 2 + ch] = clamp16((int32_t)__builtin_bswap32(s[ch * OUT + i]));
  sound::sink(device, pairs);
}
static void final_call(Context& c, uint32_t device, uint32_t channels, uint32_t devices, uint32_t from) {
  const uint32_t f = rd32(FINAL_CALLS + device * 4), p = ARGUMENTS + 0x40 + device * 0x40;
  if (!f) return;
  for (uint32_t ch = 0; ch < channels * devices; ++ch) wr32(p + 0x10 + ch * 4, from + ch * OUT * 4);
  wr32(p, p + 0x10); w16(c, p + 4, channels); w16(c, p + 6, OUT); w16(c, p + 8, devices); w16(c, p + 10, channels);
  call_guest(c, f, p);
}
static void sound_frame(Context& c) {
  wr32(BUSY, 1);
  mix_voices();
  effects(c);
  if (const uint32_t f = rd32(ON_FRAME)) call_guest(c, f);
  for (uint32_t i = 0; i < APP_CALLS; ++i) if (const uint32_t f = rd32(ON_APP + i * 4)) call_guest(c, f);
  float* tv = at<float>(MIX_TV, SAMPLES * TV_CHANNELS * BUSES);
  to_aux(0, 0, tv, TV_CHANNELS); from_aux(0, 0, tv, TV_CHANNELS);
  uint32_t* out = at<uint32_t>(OUT_TV, OUT * TV_CHANNELS);
  for (int ch = 0; ch < TV_CHANNELS; ++ch) stretch(tv + ch * SAMPLES, out + ch * OUT, HISTORY + (uint32_t)ch * 4, (float)rd32(MASTER) / 32768.0f);
  for (uint32_t d = 0; d < 2; ++d) {
    float* pad = at<float>(MIX_PAD + d * SAMPLES * PAD_CHANNELS * BUSES * 4, SAMPLES * PAD_CHANNELS * BUSES);
    to_aux(1, d, pad, PAD_CHANNELS); from_aux(1, d, pad, PAD_CHANNELS);
    if (d) continue;                                     // the second GamePad never existed
    uint32_t* o = at<uint32_t>(OUT_PAD, OUT * PAD_CHANNELS);
    for (int ch = 0; ch < PAD_CHANNELS; ++ch) stretch(pad + ch * SAMPLES, o + ch * OUT, HISTORY + (uint32_t)(TV_CHANNELS + ch) * 4, (float)rd32(MASTER + 4) / 32768.0f);
  }
  wr32(AUX_NOW, 1 - rd32(AUX_NOW));
  final_call(c, 0, TV_CHANNELS, 1, OUT_TV);
  final_call(c, 1, PAD_CHANNELS, 1, OUT_PAD);
  send_out(sound::TV, OUT_TV); send_out(sound::GAMEPAD, OUT_PAD);
  wr32(BUSY, 0);
}
static uint64_t period_time(uint64_t n) { return n * sched::TICKS_PER_SECOND * 3 / 1000; }
OS(sound_loop) {
  while (!rd32(STOP)) {
    const uint64_t n = rd64(PERIOD) + 1, now = sched::now();
    if (now < period_time(n)) { sched::wait(SOUND_THREAD + 2, period_time(n) - now); continue; }
    wr64(PERIOD, n);
    sound_frame(c);
  }
  ret(c, 0);
}

void register_sound_callbacks() { native(sound_loop); }

// ---- the library as a whole ----
OS(AXInit) {
  if (rd32(READY)) return;
  fill(c, SOUND_STATE, 0, SOUND_SIZE);
  for (uint32_t i = 0; i < VOICES; ++i) {
    const uint32_t v = VISIBLE + i * V_SIZE;
    wr32(v + V_INDEX, i); wr32(FREE_LIST + i * 4, i);
    set_of(i).ve = play_of(i).ve = 0x8000; set_of(i).ratio = play_of(i).ratio = 0x10000;
  }
  wr32(FREE_COUNT, VOICES); wr64(NEXT_ORDER, 1); wr32(DEFAULT_MIXER, 1); wr32(MASTER, 0x8000); wr32(MASTER + 4, 0x8000);
  for (uint32_t b = 0; b < AUX; ++b) wr32(AUX_RETURN + b * 4, 0x8000);
  wr64(PERIOD, sched::now() * 1000 / 3 / sched::TICKS_PER_SECOND);
  if (!make_thread(c, SOUND_THREAD, native(sound_loop), 0, 0, STACKS + 10 * STACK_STEP, 0x10000, -1, 0)) stop(c, "no room for the sound's thread");
  sched::resume(SOUND_THREAD);
  wr32(READY, 1);
}
OS(AXQuit) {
  (void)c;
  if (!rd32(READY)) return;
  if (me() == SOUND_THREAD) stop(c, "AXQuit from a sound callback");
  wr32(STOP, 1); sched::wake(SOUND_THREAD + 2);
  uint32_t v; sched::join(SOUND_THREAD, &v);
  wr32(READY, 0);
}
OS(AXIsInit) { ret(c, rd32(READY)); }
OS(AXRegisterFrameCallback) { const uint32_t old = rd32(ON_FRAME); wr32(ON_FRAME, arg(c, 0)); ret(c, old); }
static void app_call(Context& c, uint32_t find, uint32_t put, int none) {
  if (!arg(c, 0)) { ret(c, negative(17)); return; }
  for (uint32_t i = 0; i < APP_CALLS; ++i) if (rd32(ON_APP + i * 4) == find) { wr32(ON_APP + i * 4, put); ret(c, 0); return; }
  ret(c, negative(none));
}
OS(AXRegisterAppFrameCallback) { app_call(c, 0, arg(c, 0), 15); }
OS(AXDeregisterAppFrameCallback) { app_call(c, arg(c, 0), 0, 16); }
OS(AXRegisterDeviceFinalMixCallback) { if (arg(c, 0) > 1) { ret(c, negative(1)); return; } wr32(FINAL_CALLS + arg(c, 0) * 4, arg(c, 1)); ret(c, 0); }
OS(AXGetDeviceFinalMixCallback) { if (arg(c, 0) > 1) { ret(c, negative(1)); return; } wr32(arg(c, 1), rd32(FINAL_CALLS + arg(c, 0) * 4)); ret(c, 0); }
OS(AXRegisterAuxCallback) {
  const uint32_t device = arg(c, 0), which = arg(c, 1), bus = arg(c, 2), e = bad_device(device, which);
  if (e || bus >= AUX) { ret(c, e ? e : negative(5)); return; }
  if (device < 2) {
    const uint32_t k = aux_call(device, which, bus);
    if (!rd32(k)) for (uint32_t side = 0; side < 2; ++side) fill(c, aux_buffer(device, which, bus, side), 0, device ? AUX_PAD_STEP : AUX_TV_STEP);     // nothing old in it
    wr32(k, arg(c, 3)); wr32(k + 4, arg(c, 4));
  }
  ret(c, 0);
}
OS(AXGetAuxCallback) {
  const uint32_t device = arg(c, 0), which = arg(c, 1), bus = arg(c, 2), e = bad_device(device, which);
  if (e || bus >= AUX) { ret(c, e ? e : negative(5)); return; }
  const uint32_t k = aux_call(device, which, bus);
  wr32(arg(c, 3), device < 2 ? rd32(k) : 0); wr32(arg(c, 4), device < 2 ? rd32(k + 4) : 0); ret(c, 0);
}
OS(AXSetAuxReturnVolume) {
  const uint32_t device = arg(c, 0), bus = arg(c, 2), e = bad_device(device, arg(c, 1));
  if (e || bus >= AUX) { ret(c, e ? e : negative(5)); return; }
  if (!device) wr32(AUX_RETURN + bus * 4, half(c, 3));
  ret(c, 0);
}
OS(AXSetDeviceVolume) { const uint32_t device = arg(c, 0), e = bad_device(device, arg(c, 1)); if (!e && device < 2 && !arg(c, 1)) wr32(MASTER + device * 4, half(c, 2)); ret(c, e); }
OS(AXGetDeviceMode) { wr32(arg(c, 1), 0); ret(c, 0); }   // stereo
OS(AXGetDeviceUpsampleStage) { if (arg(c, 0) > 1) { ret(c, negative(1)); return; } wr32(arg(c, 1), 0); ret(c, 0); }   // before the final mix
OS(AXSetDefaultMixerSelect) { wr32(DEFAULT_MIXER, arg(c, 0)); }
OS(ax_zero) { ret(c, 0); }                               // no Wii Remotes, no virtual surround, no profile
OS(ax_nothing) { (void)c; }
// cos and square root with plain arithmetic, so every computer gets the same coefficients
static double cosine(double x) { double sum = 1, term = 1; for (int k = 1; k < 16; ++k) { term *= -x * x / ((2 * k - 1) * (2 * k)); sum += term; } return sum; }
OS(AXComputeLpfCoefs) {
  const uint32_t hz = std::min(arg(c, 0), 16000u);
  const double t = 2.0 - cosine((double)hz / 32000.0 * 6.283185307179586);
  const uint32_t b = (uint32_t)std::clamp((t - std::sqrt(t * t - 1.0)) * 32768.0, 0.0, 32767.0);
  w16(c, arg(c, 1), 0x7FFF - b); w16(c, arg(c, 2), b);
}
OS(AXDecodeAdpcmData) {                                  // data, its description, how many, where to: returns how many it wrote
  const uint32_t from = arg(c, 0), p = arg(c, 1), to = arg(c, 3); const int want = (int)arg(c, 2), have = (int)rd32(p);
  const uint32_t loops = r16(c, p + 0xC), loop_at = rd32(p + 0x10), end = rd32(p + 0x14); uint32_t at_ = rd32(p + 0x18);
  ret(c, 0);
  if (!from || !p || !to || want <= 0 || have <= 0 || loops > 1 || r16(c, p + 0xE) != ADPCM || loop_at > end || at_ > end) return;
  const uint32_t last = (uint32_t)have / 14 * 16 + (have % 14 ? (uint32_t)have % 14 + 2 : 0);
  if (rd32(p + 4) != last) return;
  int16_t coef[16]; for (uint32_t k = 0; k < 16; ++k) coef[k] = (int16_t)r16(c, p + 0x1C + k * 2);
  uint32_t scale = r16(c, p + 0x3E); int16_t y1 = (int16_t)r16(c, p + 0x40), y2 = (int16_t)r16(c, p + 0x42);
  int n = 0;
  while (n < want && at_ < last) {
    if (!(at_ & 15)) { scale = byte_at(from + at_ / 2); at_ += 2; }
    w16(c, to + (uint32_t)n++ * 2, (uint16_t)adpcm_step(coef, scale, nibble_at((uint64_t)from * 2 + at_), y1, y2));
    if (++at_ > end) { if (!loops) break; at_ = loop_at; scale = r16(c, p + 0x44); y1 = (int16_t)r16(c, p + 0x46); y2 = (int16_t)r16(c, p + 0x48); }
  }
  ret(c, (uint32_t)n);
}

#define E(n) {#n, n}
static const Entry list[] = {E(AXAcquireVoice), E(AXAcquireVoiceEx), E(AXComputeLpfCoefs), E(AXDecodeAdpcmData), E(AXDeregisterAppFrameCallback), E(AXFreeVoice), E(AXGetAuxCallback), E(AXGetDeviceFinalMixCallback),
  E(AXGetDeviceMode), E(AXGetDeviceUpsampleStage), {"AXGetSwapProfile", ax_zero}, E(AXGetVoiceCurrentOffsetEx), E(AXGetVoiceLoopCount), E(AXGetVoiceOffsets), E(AXInit), {"AXInitProfile", ax_nothing}, E(AXIsInit),
  E(AXIsVoiceRunning), E(AXQuit), E(AXRegisterAppFrameCallback), E(AXRegisterAuxCallback), E(AXRegisterDeviceFinalMixCallback), E(AXRegisterFrameCallback), {"AXRmtAdvancePtr", ax_zero}, {"AXRmtGetSamples", ax_zero},
  {"AXRmtGetSamplesLeft", ax_zero}, E(AXSetAuxReturnVolume), {"AXSetDRCVSMode", ax_zero}, E(AXSetDefaultMixerSelect), E(AXSetDeviceVolume), E(AXSetVoiceAdpcm), E(AXSetVoiceAdpcmLoop), E(AXSetVoiceBiquad),
  E(AXSetVoiceBiquadCoefs), E(AXSetVoiceDeviceMix), E(AXSetVoiceEndOffsetEx), E(AXSetVoiceLoop), E(AXSetVoiceLoopOffsetEx), E(AXSetVoiceLpf), E(AXSetVoiceLpfCoefs), E(AXSetVoiceMixerSelect), E(AXSetVoiceOffsets),
  E(AXSetVoicePriority), E(AXSetVoiceRmtIIR), E(AXSetVoiceRmtIIRCoefs), E(AXSetVoiceRmtOn), E(AXSetVoiceSamplesAddr), E(AXSetVoiceSrc), E(AXSetVoiceSrcRatio), E(AXSetVoiceSrcType), E(AXSetVoiceState), E(AXSetVoiceType),
  E(AXSetVoiceVe), E(AXUserBegin), E(AXUserEnd), E(AXUserIsProtected), E(AXVoiceBegin), E(AXVoiceEnd), E(AXVoiceIsProtected)};
const Module sound_module = {"snd_core", list, sizeof list / sizeof *list};

// ---- snd_user: volumes in tenths of a decibel, turned into the numbers above ----
// Per voice, all 32-bit: voice, mode, input, volume now, volume wanted; then for the TV and the two GamePads
// {mode, pan, span, fader, aux 1 to 3} and for each bus and channel {now, wanted}
constexpr uint32_t MIX_READY = MIXER_STATE, MIX_MONO = MIXER_STATE + 4, MIX_VOICES = MIXER_STATE + 0x10, M_DEVICE = 0x20, M_DEVICE_STEP = 0xE0, M_VOLUMES = 0x20, M_STEP = M_DEVICE + 3 * M_DEVICE_STEP;
static_assert(M_VOLUMES + BUSES * TV_CHANNELS * 8 == M_DEVICE_STEP && 0x10 + VOICES * M_STEP <= MIXER_SIZE);
constexpr uint32_t CHANGED = 0x40000000, MOVING = 0x80000000;
// 10 to the power x, in plain arithmetic
static double ten_to(double x) { const double y = x * 2.302585092994046; double sum = 1, term = 1; const double z = y / 64; for (int k = 1; k < 16; ++k) { term *= z / k; sum += term; } for (int i = 0; i < 6; ++i) sum *= sum; return sum; }
static uint32_t loudness(int tenths) { return tenths <= -904 ? 0 : tenths == 0 ? 0x7FFF : (uint32_t)(32768.0 * ten_to(std::min(tenths, 60) / 200.0)); }
static int pan_loss(int pan) {                           // equal power: the two sides together stay as loud
  if (pan >= 127) return -904;
  const double share = (127 - std::max(pan, 0)) / 127.0;
  int t = 0; while (ten_to((t - 0.5) / 100.0) > share) --t;                    // round(100 log10(share))
  return t;
}
static uint32_t mixer_of(Context& c, uint32_t v) { return MIX_VOICES + index_of(c, v) * M_STEP; }
static void begin_mix(Context& c, uint32_t v) { c.r[3] = v; AXVoiceBegin(c, ppc::g_memory); }
static void end_mix(Context& c, uint32_t v) { c.r[3] = v; AXVoiceEnd(c, ppc::g_memory); }
static void reset_device(uint32_t d) { for (uint32_t k = 0; k < M_DEVICE_STEP; k += 4) wr32(d + k, 0); wr32(d + 4, 64); wr32(d + 8, 127); for (uint32_t b = 0; b < AUX; ++b) wr32(d + 16 + b * 4, (uint32_t)-960); }
static void update_device(Context& c, uint32_t m, uint32_t k) {
  const uint32_t d = m + M_DEVICE + k * M_DEVICE_STEP, channels = k ? PAD_CHANNELS : TV_CHANNELS; uint32_t mode = rd32(d); bool moved = false;
  if (mode & MOVING) { for (uint32_t i = 0; i < BUSES * TV_CHANNELS; ++i) wr32(d + M_VOLUMES + i * 8, rd32(d + M_VOLUMES + i * 8 + 4)); mode &= ~MOVING; moved = true; }
  if (mode & CHANGED) {
    const int pan = (int)rd32(d + 4), fader = (int)rd32(d + 12), front = std::max(pan_loss(127 - (int)rd32(d + 8)), -120), mono = (int)rd32(MIX_MONO);
    const int side[2] = {mono ? 0 : pan_loss(pan), mono ? 0 : pan_loss(127 - pan)};
    for (uint32_t b = 0; b < BUSES; ++b) for (uint32_t ch = 0; ch < 2; ++ch) {
      const int extra = !b ? fader : (int)rd32(d + 12 + b * 4) + (mode >> (b - 1) & 1 ? 0 : fader);         // the bit: this aux does not follow the fader
      wr32(d + M_VOLUMES + (b * TV_CHANNELS + ch) * 8 + 4, loudness(front + side[ch] + extra));
    }
    mode = (mode & ~CHANGED) | MOVING; moved = true;
  }
  wr32(d, mode);
  if (!moved) return;
  const uint32_t p = ARGUMENTS + 0x100;                  // [channel][bus] {volume, change per sample}
  for (uint32_t ch = 0; ch < channels; ++ch) for (uint32_t b = 0; b < BUSES; ++b) {
    const uint32_t s = d + M_VOLUMES + (b * TV_CHANNELS + ch) * 8; const int now = (int)rd32(s), want = (int)rd32(s + 4);
    wr32(p + (ch * BUSES + b) * 4, (uint32_t)now << 16 | (uint16_t)((want - now) / SAMPLES));
  }
  c.r[3] = rd32(m); c.r[4] = k ? 1 : 0; c.r[5] = k ? k - 1 : 0; c.r[6] = p;
  AXSetVoiceDeviceMix(c, ppc::g_memory);
}
OS(MIXInit) { if (rd32(MIX_READY)) return; fill(c, MIXER_STATE, 0, MIXER_SIZE); wr32(MIX_READY, 1); }
OS(MIXQuit) { (void)c; wr32(MIX_READY, 0); }
OS(MIXSetSoundMode) { (void)c; wr32(MIX_MONO, arg(c, 0) == 0); }           // surround becomes stereo: that is all there is to hear it
OS(MIXAssignChannel) {
  const uint32_t v = arg(c, 0), m = mixer_of(c, v);
  begin_mix(c, v);
  for (uint32_t k = 0; k < M_DEVICE; k += 4) wr32(m + k, 0);
  wr32(m + 4, 0x10000000 | CHANGED); for (uint32_t k = 0; k < 3; ++k) reset_device(m + M_DEVICE + k * M_DEVICE_STEP);
  wr32(m, v);
  end_mix(c, v);
}
OS(MIXReleaseChannel) { const uint32_t v = arg(c, 0), m = mixer_of(c, v); begin_mix(c, v); wr32(m, 0); end_mix(c, v); }
OS(MIXInitInputControl) { const uint32_t v = arg(c, 0), in = arg(c, 1), mode = arg(c, 2), m = mixer_of(c, v); wr32(m + 4, (mode & 8) | 0x10000000); wr32(m + 8, (uint32_t)(int16_t)in); }
OS(MIXSetInput) { const uint32_t m = mixer_of(c, arg(c, 0)); wr32(m + 8, (uint32_t)(int16_t)arg(c, 1)); wr32(m + 4, rd32(m + 4) | 0x10000000); }
OS(MIXInitDeviceControl) {                               // voice, device, which, {aux 1 to 3, pan, span, fader, lfe}, mode
  const uint32_t v = arg(c, 0), device = arg(c, 1), which = arg(c, 2), p = arg(c, 3), mode = arg(c, 4), m = mixer_of(c, v);
  if (bad_device(device, which)) stop(c, "MIXInitDeviceControl: a device that does not exist");
  wr32(m, v);
  if (device == 2) return;                               // Wii Remotes
  begin_mix(c, v);
  const uint32_t k = device ? 1 + which : 0, d = m + M_DEVICE + k * M_DEVICE_STEP;
  reset_device(d);
  const auto s16 = [&](uint32_t n) { return (uint32_t)(int16_t)r16(c, p + n * 2); };
  for (uint32_t b = 0; b < AUX; ++b) wr32(d + 16 + b * 4, s16(b));
  wr32(d + 4, s16(3)); wr32(d + 8, s16(4)); wr32(d + 12, s16(5)); wr32(d, (mode & 15) | CHANGED);
  update_device(c, m, k);
  end_mix(c, v);
}
static uint32_t device_of(Context& c) {                  // 0: a Wii Remote, nothing to do
  const uint32_t device = arg(c, 1), which = arg(c, 2), m = mixer_of(c, arg(c, 0));
  if (bad_device(device, which)) stop(c, "snd_user: a device that does not exist");
  return device == 2 ? 0 : m + M_DEVICE + (device ? 1 + which : 0) * M_DEVICE_STEP;
}
static void change(uint32_t at_, uint32_t v, uint32_t d) { if (rd32(at_) == v) return; wr32(at_, v); wr32(d, rd32(d) | CHANGED); }
OS(MIXSetDeviceFader) { const uint32_t d = device_of(c); if (d) change(d + 12, (uint32_t)(int16_t)arg(c, 3), d); }
OS(MIXSetDeviceAux) { const uint32_t d = device_of(c), bus = arg(c, 3); if (bus >= AUX) stop(c, "MIXSetDeviceAux: a bus that does not exist"); if (d) change(d + 16 + bus * 4, (uint32_t)(int16_t)arg(c, 4), d); }
OS(MIXUpdateSettings) {
  if (!rd32(MIX_READY)) return;
  for (uint32_t i = 0; i < VOICES; ++i) {
    const uint32_t m = MIX_VOICES + i * M_STEP, v = rd32(m); uint32_t mode = rd32(m + 4);
    if (!v) continue;
    begin_mix(c, v);
    bool moved = false;
    if (mode & 0x20000000) { wr32(m + 12, rd32(m + 16)); mode &= ~0x20000000u; moved = true; }
    if (mode & 0x10000000) { wr32(m + 16, mode & 8 ? 0 : loudness((int)rd32(m + 8))); mode = (mode & ~0x10000000u) | 0x20000000; moved = true; }
    wr32(m + 4, mode);
    if (moved) {
      const int now = (int)rd32(m + 12), want = (int)rd32(m + 16);
      wr32(ARGUMENTS + 0x100, (uint32_t)now << 16 | (uint16_t)((want - now) / SAMPLES));
      c.r[3] = v; c.r[4] = ARGUMENTS + 0x100; AXSetVoiceVe(c, ppc::g_memory);
    }
    for (uint32_t k = 0; k < 3; ++k) update_device(c, m, k);
    end_mix(c, v);
  }
}
static const Entry user[] = {E(MIXAssignChannel), E(MIXInit), E(MIXInitDeviceControl), E(MIXInitInputControl), E(MIXQuit), E(MIXReleaseChannel), E(MIXSetDeviceAux), E(MIXSetDeviceFader), E(MIXSetInput), E(MIXSetSoundMode), E(MIXUpdateSettings)};
const Module mixer_module = {"snd_user", user, sizeof user / sizeof *user};
}  // namespace os
