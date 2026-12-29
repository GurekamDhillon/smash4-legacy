/* Voices, the 3 ms clock, mixing, callbacks and snd_user, then a game loop that keeps making sound while the test
   goes back in time. SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16; typedef short s16; typedef unsigned long long u64; typedef long long s64;
#define TICKS 62156250LL
#define MS(n) (TICKS * (n) / 1000)
extern void OSReport(const char *f, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
API(void, AXInit, void); API(void, AXQuit, void); API(int, AXIsInit, void); API(u32 *, AXAcquireVoice, u32, void (*)(u32 *), u32); API(u32 *, AXAcquireVoiceEx, u32, void (*)(u32 *, u32, u32), u32); API(void, AXFreeVoice, u32 *);
API(int, AXUserBegin, void); API(int, AXUserEnd, void); API(int, AXUserIsProtected, void); API(int, AXVoiceBegin, u32 *); API(int, AXVoiceEnd, u32 *); API(void, AXSetVoiceState, u32 *, u32); API(int, AXIsVoiceRunning, u32 *);
API(void, AXSetVoiceOffsets, u32 *, void *); API(void, AXGetVoiceOffsets, u32 *, void *); API(void, AXSetVoiceSrcType, u32 *, u32); API(int, AXSetVoiceSrcRatio, u32 *, float); API(void, AXSetVoiceVe, u32 *, void *); API(void, AXSetVoiceType, u32 *, u16);
API(int, AXSetVoiceDeviceMix, u32 *, u32, u32, void *); API(void, AXSetVoiceAdpcm, u32 *, void *); API(void, AXSetVoiceAdpcmLoop, u32 *, void *); API(int, AXGetVoiceLoopCount, u32 *); API(void, AXSetVoiceLoop, u32 *, u16);
API(void, AXSetVoiceLoopOffsetEx, u32 *, u32, void *); API(void, AXSetVoiceEndOffsetEx, u32 *, u32, void *); API(u32, AXGetVoiceCurrentOffsetEx, u32 *, void *); API(void, AXSetVoiceLpf, u32 *, void *); API(void, AXComputeLpfCoefs, u32, u16 *, u16 *);
API(void, AXSetVoiceBiquad, u32 *, void *); API(void *, AXRegisterFrameCallback, void (*)(void)); API(int, AXRegisterAppFrameCallback, void (*)(void)); API(int, AXDeregisterAppFrameCallback, void (*)(void));
API(int, AXRegisterDeviceFinalMixCallback, u32, void (*)(void *)); API(int, AXGetDeviceFinalMixCallback, u32, void *); API(int, AXRegisterAuxCallback, u32, u32, u32, void (*)(int **, void *, u32 *), void *); API(int, AXGetAuxCallback, u32, u32, u32, void *, void *);
API(int, AXSetAuxReturnVolume, u32, u32, u32, u16); API(int, AXSetDeviceVolume, u32, u32, u16); API(int, AXGetDeviceMode, u32, u32 *); API(int, AXDecodeAdpcmData, void *, void *, int, s16 *); API(void, AXSetVoicePriority, u32 *, u32);
API(void, MIXInit, void); API(void, MIXAssignChannel, u32 *); API(void, MIXReleaseChannel, u32 *); API(void, MIXInitInputControl, u32 *, s16, u32); API(void, MIXSetInput, u32 *, s16); API(void, MIXInitDeviceControl, u32 *, u32, u32, void *, u32);
API(void, MIXUpdateSettings, void); API(void, MIXSetDeviceFader, u32 *, u32, u32, s16); API(void, MIXSetDeviceAux, u32 *, u32, u32, u32, s16); API(void, MIXSetSoundMode, u32);
API(s64, OSGetTime, void); API(void, OSSleepTicks, s64); API(void *, memset, void *, int, u32); API(void *, memcpy, void *, const void *, u32); API(void, exit, int);

volatile u32 pads[2], quit;
static u32 bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; if (bad < 20) OSReport("BAD line %d: %s\n", __LINE__, #x); } } while (0)
struct Offsets { u16 format, loop; u32 loop_at, end, at; const void *data; };
static s16 wave[4800], decoded[600]; static u8 packed[512] __attribute__((aligned(64)));
static int last_tv[6][144], last_pad[4][144]; static u32 finals, frames, apps, in_callback, aux_calls, aux_bad; static int aux_sum;
struct Final { int **data; u16 in, samples, devices, out; };
static void on_final_tv(void *p) { struct Final *f = p; int ch, i; ++finals; CHECK(f->in == 6 && f->samples == 144 && f->devices == 1 && f->out == 6); for (ch = 0; ch < 6; ++ch) for (i = 0; i < 144; ++i) last_tv[ch][i] = f->data[ch][i]; }
static void on_final_pad(void *p) { struct Final *f = p; int ch, i; CHECK(f->in == 4 && f->samples == 144); for (ch = 0; ch < 4; ++ch) for (i = 0; i < 144; ++i) last_pad[ch][i] = f->data[ch][i]; }
static void on_frame(void) { ++frames; in_callback = AXUserBegin(); }
static void on_app(void) { ++apps; }
static void on_aux(int **data, void *user, u32 *info) { int i; ++aux_calls; if (info[0] != 6 || info[1] != 96 || user != (void *)&aux_sum) ++aux_bad; aux_sum = data[0][50]; for (i = 0; i < 96; ++i) { data[1][i] = data[0][i] / 2; data[0][i] = 0; } }
static u32 *dropped; static u32 drop_user, drops; static void on_drop(u32 *v) { dropped = v; ++drops; } static void on_drop_ex(u32 *v, u32 user, u32 why) { dropped = v; drop_user = user; ++drops; }
static u16 mix[6][4][2];
static void only(u32 ch, u32 bus, u16 vol) { memset(mix, 0, sizeof mix); mix[ch][bus][0] = vol; }
static u32 *voice(u32 format, const void *data, u32 end, int loop, u32 loop_at) {
  struct Offsets o; u16 ve[2] = {0x8000, 0}; u32 *v = AXAcquireVoice(20, 0, 0);
  o.format = format; o.loop = loop; o.loop_at = loop_at; o.end = end; o.at = 0; o.data = data;
  AXVoiceBegin(v); AXSetVoiceType(v, 0); AXSetVoiceVe(v, ve); AXSetVoiceSrcType(v, 0); only(0, 0, 0x8000); AXSetVoiceDeviceMix(v, 0, 0, mix); AXSetVoiceOffsets(v, &o); AXVoiceEnd(v);
  return v;
}
static void frame_start(void) { u32 n = frames; while (frames == n) OSSleepTicks(1000); OSSleepTicks(MS(1)); }       /* one millisecond after a sound frame */
static int near(int a, int b, int by) { return a - b <= by && b - a <= by; }

static void play(u32 *v) { frame_start(); AXSetVoiceState(v, 1); }
static void clock_part(void) {
  s64 t; u32 i, *v, n; struct Offsets o; void *f; u32 mode = 9;
  CHECK(!AXIsInit()); AXInit(); AXInit(); CHECK(AXIsInit()); CHECK(AXRegisterFrameCallback(on_frame) == 0 && AXRegisterFrameCallback(on_frame) == (void *)on_frame);
  CHECK(AXRegisterAppFrameCallback(on_app) == 0 && AXRegisterAppFrameCallback(0) < 0 && AXDeregisterAppFrameCallback(on_final_pad) < 0); CHECK(AXGetDeviceMode(0, &mode) == 0 && mode == 0);
  CHECK(AXRegisterDeviceFinalMixCallback(0, on_final_tv) == 0 && AXRegisterDeviceFinalMixCallback(1, on_final_pad) == 0 && AXRegisterDeviceFinalMixCallback(2, on_final_pad) == -1); CHECK(AXGetDeviceFinalMixCallback(0, &f) == 0 && f == (void *)on_final_tv);
  frame_start(); n = frames; i = apps; t = OSGetTime(); OSSleepTicks(MS(300)); CHECK(frames - n == 100 && apps - i == 100 && finals >= 100); CHECK((int)in_callback == -2); frame_start(); n = frames; OSSleepTicks(MS(6000)); CHECK(frames - n == 2000);
  CHECK(AXDeregisterAppFrameCallback(on_app) == 0 && AXDeregisterAppFrameCallback(on_app) == -16);
  for (i = 0; i < 4800; ++i) wave[i] = (s16)(i * 7919 % 20001 - 10000);
  /* a voice of 3200 samples at 32000 a second lasts 100 ms: 33.3 sound frames */
  v = voice(0xA, wave, 3199, 0, 0); CHECK(v && v[7] == 20 && !AXIsVoiceRunning(v)); play(v); CHECK(AXIsVoiceRunning(v) && v[1] == 1);
  AXGetVoiceOffsets(v, &o); CHECK(o.at == 0 && o.end == 3199 && o.data == wave && o.format == 0xA); frame_start(); OSSleepTicks(MS(3)); AXGetVoiceOffsets(v, &o); CHECK(o.at == 96);
  OSSleepTicks(MS(30)); AXGetVoiceOffsets(v, &o); CHECK(o.at == 96 * 11 && AXGetVoiceCurrentOffsetEx(v, wave) == 96 * 11 && AXGetVoiceCurrentOffsetEx(v, wave + 100) == 96 * 11 - 100);
  OSSleepTicks(MS(63)); CHECK(AXIsVoiceRunning(v)); OSSleepTicks(MS(9)); CHECK(!AXIsVoiceRunning(v) && v[1] == 0); AXFreeVoice(v); AXFreeVoice(v);
}
static void idle_part(void) {
  u32 *v = voice(0xA, wave, 4799, 1, 0), *w;
  play(v); frame_start(); frame_start();
  CHECK(AXIsVoiceRunning(v) && near(last_tv[0][1], wave[96], 1));
  AXFreeVoice(v); frame_start(); frame_start();
  CHECK(!last_tv[0][1]);
  /* Hold the reused slot before its first mix. Stale playback would leak here. */
  w = voice(0xA, wave, 4799, 1, 0); CHECK(w == v);
  CHECK(AXVoiceBegin(w) == 1); AXSetVoiceState(w, 1); frame_start(); frame_start();
  CHECK(!last_tv[0][1]);
  CHECK(AXVoiceEnd(w) == 0); frame_start(); frame_start();
  CHECK(AXIsVoiceRunning(w) && near(last_tv[0][1], wave[96], 1));
  AXFreeVoice(w); frame_start(); frame_start(); CHECK(!last_tv[0][1]);
}
static void mix_part(void) {
  u32 i, ok, *v; const s16 *w = wave + 96 * 2; u16 ve[2]; struct Offsets o; s16 half;
  v = voice(0xA, wave, 4799, 0, 0); only(1, 0, 0x4000); AXSetVoiceDeviceMix(v, 0, 0, mix); play(v); frame_start(); OSSleepTicks(MS(6));     /* the third frame: samples 192 to 287 */
  for (i = 0, ok = 0; i < 48; ++i) { ok += near(last_tv[1][i * 3 + 1], w[i * 2] / 2, 1); ok += near(last_tv[1][i * 3 + 2], (w[i * 2 + 1] * 2 + w[i * 2]) / 6, 1); ok += near(last_tv[1][i * 3], (w[i * 2 - 1] * 2 + w[i * 2]) / 6, 1); }
  CHECK(ok == 144); for (i = 0, ok = 0; i < 144; ++i) ok += !last_tv[0][i] && !last_tv[2][i] && !last_pad[0][i]; CHECK(ok == 144);
  CHECK(AXSetVoiceDeviceMix(v, 1, 0, mix) == 0 && AXSetVoiceDeviceMix(v, 1, 2, mix) == -2 && AXSetVoiceDeviceMix(v, 3, 0, mix) == -1 && AXSetVoiceDeviceMix(v, 0, 0, 0) == -3 && AXSetVoiceDeviceMix(0, 0, 0, mix) == -4);
  frame_start(); OSSleepTicks(MS(3)); for (i = 0, ok = 0; i < 144; ++i) ok += last_pad[1][i] == last_tv[1][i]; CHECK(ok == 144);
  AXSetDeviceVolume(0, 0, 0x4000); frame_start(); OSSleepTicks(MS(3)); for (i = 0, ok = 0; i < 144; ++i) ok += near(last_tv[1][i] * 2, last_pad[1][i], 2); CHECK(ok == 144); AXSetDeviceVolume(0, 0, 0x8000);
  /* the volume falls by 0x8000 / 960 a sample: silent after 10 frames */
  ve[0] = 0x7F80; ve[1] = (u16)-34; AXSetVoiceVe(v, ve); frame_start(); OSSleepTicks(MS(27)); CHECK(near(last_tv[1][143], 0, 60) && near(last_tv[1][140], 0, 60)); for (i = 0, ok = 0; i < 48; ++i) ok += !near(last_tv[1][i], 0, 60); CHECK(ok > 30); AXFreeVoice(v);
  /* half speed: every second value lies between two samples */
  v = voice(0xA, wave, 4799, 0, 0); AXSetVoiceSrcType(v, 1); AXSetVoiceSrcRatio(v, 0.5f); play(v); frame_start(); OSSleepTicks(MS(30)); AXGetVoiceOffsets(v, &o); CHECK(o.at == 48 * 11 || o.at == 48 * 10);
  AXSetVoiceSrcRatio(v, 2.0f); frame_start(); i = AXGetVoiceCurrentOffsetEx(v, wave); OSSleepTicks(MS(30)); CHECK(AXGetVoiceCurrentOffsetEx(v, wave) - i == 1920); AXFreeVoice(v);
  /* loops */
  v = voice(0xA, wave, 99, 1, 50); play(v); frame_start(); OSSleepTicks(MS(30)); CHECK(AXIsVoiceRunning(v) && AXGetVoiceLoopCount(v) == (96 * 10 - 50) / 50); i = AXGetVoiceCurrentOffsetEx(v, wave); CHECK(i >= 50 && i <= 99);
  AXSetVoiceEndOffsetEx(v, 1099, wave); AXSetVoiceLoopOffsetEx(v, 1000, wave); OSSleepTicks(MS(36)); i = AXGetVoiceCurrentOffsetEx(v, wave); CHECK(i >= 1000 && i <= 1099); AXSetVoiceLoop(v, 0); OSSleepTicks(MS(9)); CHECK(!AXIsVoiceRunning(v)); AXFreeVoice(v);
  /* 8-bit samples */
  { static s8 bytes[400]; for (i = 0; i < 400; ++i) bytes[i] = (s8)(i * 37); v = voice(0x19, bytes, 399, 0, 0); play(v); frame_start(); OSSleepTicks(MS(3)); for (i = 0, ok = 0; i < 48; ++i) ok += near(last_tv[0][i * 3 + 1], bytes[96 + i * 2] * 256, 1); CHECK(ok == 48); AXFreeVoice(v); }
  half = 0; (void)half;
}
static void adpcm_part(void) {
  static struct { u32 samples, nibbles, rate; u16 loop, format; u32 loop_at, end, at; s16 coef[16]; u16 gain, scale; s16 y1, y2; u16 lscale; s16 ly1, ly2; u16 channels, pad[10]; } d;
  struct { s16 coef[16]; u16 gain, scale; s16 y1, y2; } a; u16 loop[3]; u32 i, ok, *v, seed = 1; int y1 = 0, y2 = 0, k; static s16 mine[448];
  for (i = 0; i < 16; ++i) d.coef[i] = (s16)(i & 1 ? -(int)(i * 60) : (int)(1000 + i * 40));
  for (i = 0; i < 256; ++i) { seed = seed * 1664525u + 1013904223u; packed[i] = i % 8 ? seed >> 24 : (u8)((i / 8 % 8) << 4 | (i / 8 % 9)); }
  for (i = 0; i < 448; ++i) {                      /* our own decoder, from the format's definition */
    const u8 *b = packed + i / 14 * 8; int h = b[0], c1 = d.coef[(h >> 4) * 2], c2 = d.coef[(h >> 4) * 2 + 1], n = b[1 + i % 14 / 2]; n = i % 14 & 1 ? n & 15 : n >> 4; if (n > 7) n -= 16;
    k = (n * (1 << (h & 15)) * 2048 + 1024 + c1 * y1 + c2 * y2) >> 11; k = k > 32767 ? 32767 : k < -32768 ? -32768 : k; y2 = y1; y1 = k; mine[i] = k; }
  d.samples = 448; d.nibbles = 512; d.end = 511; d.at = 0; d.scale = packed[0]; memset(decoded, 0, sizeof decoded);
  CHECK(AXDecodeAdpcmData(packed, &d, 448, decoded) == 448); for (i = 0, ok = 0; i < 448; ++i) ok += decoded[i] == mine[i]; CHECK(ok == 448); d.nibbles = 500; CHECK(AXDecodeAdpcmData(packed, &d, 448, decoded) == 0);
  v = voice(0, packed, 511, 1, 2); memcpy(a.coef, d.coef, 32); a.gain = 0; a.scale = packed[0]; a.y1 = a.y2 = 0; AXSetVoiceAdpcm(v, &a); loop[0] = packed[0]; loop[1] = loop[2] = 0; AXSetVoiceAdpcmLoop(v, loop); play(v);
  frame_start(); OSSleepTicks(MS(6)); for (i = 0, ok = 0; i < 48; ++i) ok += near(last_tv[0][i * 3 + 1], mine[192 + i * 2], 1); CHECK(ok == 48);
  OSSleepTicks(MS(9)); CHECK(AXGetVoiceLoopCount(v) == 1); for (i = 0, ok = 0; i < 48; ++i) { u32 n = 96 * 5 - 448 + i * 2; ok += near(last_tv[0][i * 3 + 1], mine[n], 1); } CHECK(ok == 48); AXFreeVoice(v);
}
static void effect_part(void) {
  u32 *v, i, ok; void *f, *u; u16 a, b, lpf[4]; s16 bq[10] = {2, 0, 0, 0, 0, 8192, 8192, 0, 0, 0}; static s16 flat[2400]; for (i = 0; i < 2400; ++i) flat[i] = 8000;
  CHECK(AXRegisterAuxCallback(0, 0, 1, on_aux, &aux_sum) == 0 && AXRegisterAuxCallback(0, 0, 3, on_aux, 0) == -5 && AXRegisterAuxCallback(1, 5, 0, on_aux, 0) == -2 && AXGetAuxCallback(0, 0, 1, &f, &u) == 0 && f == (void *)on_aux && u == &aux_sum);
  v = voice(0xA, flat, 2399, 1, 0); only(0, 2, 0x8000); AXSetVoiceDeviceMix(v, 0, 0, mix); play(v); frame_start(); OSSleepTicks(MS(9)); CHECK(aux_calls > 2 && !aux_bad && aux_sum == 8000);
  for (i = 0, ok = 0; i < 144; ++i) ok += near(last_tv[1][i], 4000, 1) && !last_tv[0][i]; CHECK(ok == 144); AXSetAuxReturnVolume(0, 0, 1, 0x4000); frame_start(); OSSleepTicks(MS(3)); CHECK(near(last_tv[1][100], 2000, 1)); AXRegisterAuxCallback(0, 0, 1, 0, 0); AXSetAuxReturnVolume(0, 0, 1, 0x8000);
  only(0, 0, 0x8000); AXSetVoiceDeviceMix(v, 0, 0, mix); AXComputeLpfCoefs(1000, &a, &b); CHECK(a + b == 0x7FFF && b > 0x6800 && b < 0x6B00); AXComputeLpfCoefs(16000, &a, &b); CHECK(a + b == 0x7FFF && b < 0x1700 && b > 0x1500);
  lpf[0] = 1; lpf[1] = 0; lpf[2] = a; lpf[3] = b; AXSetVoiceLpf(v, lpf); frame_start(); OSSleepTicks(MS(30)); CHECK(near(last_tv[0][100], 8000, 40)); lpf[0] = 0; AXSetVoiceLpf(v, lpf);     /* constant sound passes */
  AXSetVoiceBiquad(v, bq); frame_start(); OSSleepTicks(MS(6)); CHECK(near(last_tv[0][100], 8000, 2)); AXFreeVoice(v);
}
static void hold_part(void) {
  u32 *v, *w, i, got = 0, *all[96]; struct Offsets o;
  CHECK(AXUserEnd() == -3 && !AXUserIsProtected()); CHECK(AXUserBegin() == 1 && AXUserBegin() == 2 && AXUserIsProtected() && AXUserEnd() == 1 && AXUserEnd() == 0 && !AXUserIsProtected());
  v = voice(0xA, wave, 4799, 0, 0); CHECK(AXVoiceEnd(v) == -3 && AXVoiceBegin(v) == 1 && AXVoiceBegin(v) == 2 && AXVoiceEnd(v) == 1 && AXVoiceEnd(v) == 0);
  AXUserBegin(); AXSetVoiceState(v, 1); OSSleepTicks(MS(9)); AXGetVoiceOffsets(v, &o); CHECK(o.at == 0); AXUserEnd(); frame_start(); OSSleepTicks(MS(3)); AXGetVoiceOffsets(v, &o); CHECK(o.at == 96 * 1 || o.at == 96 * 2);      /* held voices do not start */
  AXFreeVoice(v); for (i = 0; i < 96; ++i) { all[i] = i == 40 ? AXAcquireVoiceEx(3, on_drop_ex, 77) : AXAcquireVoice(5, on_drop, 0); got += all[i] != 0; } CHECK(got == 96 && !AXAcquireVoice(3, 0, 0));
  v = AXAcquireVoice(4, 0, 0); CHECK(v == all[40] && dropped == v && drop_user == 77 && drops == 1); w = AXAcquireVoice(6, 0, 0); CHECK(w == v && drops == 1);     /* the least important first */
  v = AXAcquireVoice(6, 0, 0); CHECK(v == all[0] && drops == 2 && dropped == v); AXSetVoicePriority(all[1], 31); v = AXAcquireVoice(6, 0, 0); CHECK(v == all[2]); for (i = 0; i < 96; ++i) AXFreeVoice(all[i]);
}
static void table_part(void) {
  u32 *v = voice(0xA, wave, 4799, 1, 0); static s16 flat[960]; u32 i; s16 control[7] = {-960, -960, -960, 64, 127, 0, 0}; int one, two;
  for (i = 0; i < 960; ++i) flat[i] = 10000; AXFreeVoice(v); v = voice(0xA, flat, 959, 1, 0); MIXInit(); MIXSetSoundMode(1); MIXAssignChannel(v); MIXInitInputControl(v, 0, 0); MIXInitDeviceControl(v, 0, 0, control, 0); play(v);
#define SETTLE() for (i = 0; i < 4; ++i) { MIXUpdateSettings(); frame_start(); }
  SETTLE(); one = last_tv[0][143]; two = last_tv[1][143]; CHECK(near(one, 7079, 30) && near(two, 7079, 30));      /* middle: 3 dB less on each side */
  MIXSetInput(v, -60); SETTLE(); CHECK(near(last_tv[0][143], one / 2, 30)); MIXSetDeviceFader(v, 0, 0, -200); SETTLE(); CHECK(near(last_tv[0][143], one / 20, 8)); MIXSetDeviceFader(v, 0, 0, 0); MIXSetInput(v, 0);
  control[3] = 0; MIXInitDeviceControl(v, 0, 0, control, 0); SETTLE(); CHECK(near(last_tv[0][143], 10000, 100) && near(last_tv[1][143], 0, 2)); control[3] = 127; MIXInitDeviceControl(v, 0, 0, control, 0); MIXInitDeviceControl(v, 1, 0, control, 0); SETTLE();
  CHECK(near(last_tv[1][143], 10000, 100) && near(last_tv[0][143], 0, 2) && near(last_pad[1][143], 10000, 100)); AXRegisterAuxCallback(0, 0, 0, on_aux, &aux_sum); MIXSetDeviceAux(v, 0, 0, 0, 0); SETTLE(); SETTLE(); CHECK(near(last_tv[1][143], 10000, 100));
  MIXAssignChannel(v); MIXSetDeviceFader(v, 0, 0, -1); SETTLE(); SETTLE(); CHECK(aux_sum == 0);      /* a new channel sends nothing to the effects */
  MIXSetInput(v, -904); SETTLE(); CHECK(near(last_tv[1][143], 0, 2)); AXRegisterAuxCallback(0, 0, 0, 0, 0); MIXReleaseChannel(v); AXFreeVoice(v);
}
static u32 *music, *effects[8]; static u32 mixed, turns; int canvas[30000];
int entry(int argc, char **argv) {
  static u16 loop[3]; u32 i, next = 0; s16 control[7] = {-100, -960, -960, 64, 127, 0, 0}; u16 ve[2] = {0x8000, 0};
  clock_part(); idle_part(); mix_part(); adpcm_part(); effect_part(); hold_part(); table_part();
  AXQuit(); CHECK(!AXIsInit()); i = frames; OSSleepTicks(MS(9)); CHECK(i == frames); AXInit(); AXRegisterFrameCallback(on_frame); AXRegisterDeviceFinalMixCallback(0, on_final_tv); AXRegisterAuxCallback(0, 0, 0, on_aux, &aux_sum); frame_start(); CHECK(frames > i);
  OSReport("%d checks, %d bad\n", checks, bad);
  music = voice(0, packed, 511, 1, 2); AXSetVoiceState(music, 1); (void)loop;
  while (!quit) {                                  /* music, and effects when a player presses something */
    OSSleepTicks(TICKS / 60); ++turns;
    if (pads[0] >> 8 & 1) { u32 **e = &effects[next++ & 7]; struct Offsets o = {0xA, 0, 0, 0, 0, wave}; o.end = 300 + (pads[1] & 4095); if (*e) { MIXReleaseChannel(*e); AXFreeVoice(*e); }
      *e = AXAcquireVoice(10 + (pads[1] >> 12 & 7), 0, 0); if (*e) { AXUserBegin(); MIXAssignChannel(*e); control[3] = pads[1] >> 16 & 127; MIXInitInputControl(*e, -(int)(pads[0] & 63), 0); MIXInitDeviceControl(*e, 0, 0, control, 0); AXSetVoiceVe(*e, ve); AXSetVoiceOffsets(*e, &o); AXSetVoiceSrcType(*e, 1); AXSetVoiceSrcRatio(*e, 0.5f + (pads[0] & 255) * 0.01f); AXSetVoiceState(*e, 1); AXUserEnd(); } }
    for (i = 0; i < 8; ++i) if (effects[i]) mixed = mixed * 31 + AXIsVoiceRunning(effects[i]) + effects[i][1];
    MIXUpdateSettings(); mixed += last_tv[0][turns % 144] + finals; canvas[turns % 30000] = mixed;
  }
  AXQuit(); exit(bad ? 1 : 7);
  return 0;
}
