/* The screen's clock, display lists, graphics buffers and controllers, then a small game loop that uses them
   while the test goes back in time. SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16; typedef unsigned long long u64; typedef long long s64;
#define TICKS 62156250LL
extern void OSReport(const char *f, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
API(void, GX2Init, u32 *); API(void, GX2SetEventCallback, u32, void (*)(u32, void *), void *); API(void, GX2WaitForVsync, void); API(void, GX2SwapScanBuffers, void); API(void, GX2WaitForFreeScanBuffer, u32);
API(void, GX2GetSwapStatus, u32 *, u32 *, s64 *, s64 *); API(void, GX2SetSwapInterval, u32); API(u32, GX2GetSwapInterval, void); API(void, GX2Flush, void); API(int, GX2DrawDone, void); API(u64, GX2GetLastSubmittedTimeStamp, void);
API(int, GX2WaitTimeStamp, u64); API(void, GX2SubmitUserTimeStamp, u64 *, u64, u32, u32); API(void, GX2CalcTVSize, u32, u32, u32, u32 *, u32 *); API(void, GX2CalcDRCSize, u32, u32, u32, u32 *, u32 *);
API(void, GX2SetTVBuffer, void *, u32, u32, u32, u32); API(void, GX2SetDRCBuffer, void *, u32, u32, u32, u32); API(void, GX2GetCurrentScanBuffer, u32, u32 *); API(void, GX2SetDRCConnectCallback, u32, void (*)(u32, int));
API(void, GX2BeginDisplayListEx, void *, u32, int); API(u32, GX2EndDisplayList, void *); API(void, GX2CallDisplayList, void *, u32); API(void, GX2SetBlendControl, u32, u32, u32, u32, int, u32, u32, u32);
API(void, GX2InitBlendControlReg, u32 *, u32, u32, u32, u32, int, u32, u32, u32); API(void, GX2SetBlendControlReg, u32 *); API(void, GX2SetViewport, float, float, float, float, float, float); API(void, GX2SetAlphaTest, int, u32, float);
API(void, GX2SetDepthStencilControl, int, int, u32, int, int, u32, u32, u32, u32, u32, u32, u32, u32); API(void, GX2SetVertexUniformReg, u32, u32, void *); API(void, GX2SetVertexUniformBlock, u32, u32, void *);
API(void, GX2SetAttribBuffer, u32, u32, u32, void *); API(void, GX2DrawEx, u32, u32, u32, u32); API(void, GX2DrawIndexedEx, u32, u32, u32, void *, u32, u32); API(void, GX2ClearBuffersEx, void *, void *, float, float, float, float, float, u8, u32);
API(u32, GX2CalcFetchShaderSizeEx, u32, u32, u32); API(void, GX2InitFetchShaderEx, u32 *, void *, u32, u32 *, u32, u32); API(void, GX2SetFetchShader, u32 *);
API(int, GX2RCreateBuffer, u32 *); API(void *, GX2RLockBufferEx, u32 *, u32); API(void, GX2RUnlockBufferEx, u32 *, u32); API(void, GX2RDestroyBufferEx, u32 *, u32); API(int, GX2RCreateBufferUserMemory, u32 *, void *, u32); API(u32, GX2RGetBufferAllocationSize, u32 *);
API(int, VPADRead, u32, u32 *, u32, int *); API(void, KPADInitEx, void *, u32); API(int, KPADReadEx, u32, u32 *, u32, int *); API(void *, KPADSetConnectCallback, u32, void (*)(int, int)); API(int, WPADProbe, u32, u32 *); API(int, WPADGetInfoAsync, u32, void *, void (*)(int, int)); API(void, KPADSetBtnRepeat, u32, float, float);
API(int, HPADInit, void); API(int, HPADRead, u32, u32 *, u32); API(void *, HPADSetConnectCallback, u32, void (*)(int, int)); API(void *, HPADSetGgggConnectCallback, u32, void (*)(int, int)); API(void *, HPADSetSamplingCallback, u32, void (*)(int));
API(void, ProcUIInitEx, u32 (*)(void *), void *); API(int, ProcUIInForeground, void); API(int, ProcUIProcessMessages, int); API(void, ProcUIRegisterCallback, u32, u32 (*)(void *), void *, u32); API(void, ProcUIShutdown, void);
API(u32, MEMGetTotalFreeSizeForExpHeap, void *); API(void *, MEMGetBaseHeapHandle, int); API(s64, OSGetTime, void); API(void, OSSleepTicks, s64); API(void *, memset, void *, int, u32); API(void, exit, int);

volatile u32 pads[2], quit;
static u32 bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; OSReport("BAD line %d: %s\n", __LINE__, #x); } } while (0)
static u32 vsyncs, flips, tops, bottoms, drc; static u8 list[4096] __attribute__((aligned(64))), list2[4096] __attribute__((aligned(64)));
static void on_event(u32 kind, void *user) { CHECK(user == list + kind); if (kind == 2) ++vsyncs; else if (kind == 3) ++flips; else if (kind == 0) ++tops; else ++bottoms; }
static void on_drc(u32 slot, int on) { drc = drc * 10 + 1 + slot * 2 + on; }
static float whole(u32 bits) { union { u32 u; float f; } v; v.u = bits; return v.f; }

static void screen_part(void) {
  u32 i, a, b, one, scale; s64 t, f, v; u64 stamp = 0, at; static u32 color[0x9C / 4], next[0x9C / 4];
  for (i = 0; i < 4; ++i) GX2SetEventCallback(i, on_event, list + i);
  GX2Init(0); GX2WaitForVsync(); t = OSGetTime(); a = vsyncs; for (i = 0; i < 60; ++i) GX2WaitForVsync(); t = OSGetTime() - t;
  CHECK(t > TICKS * 1000 / 1000 && t < TICKS * 1002 / 1000); CHECK(vsyncs == a + 60 && flips == 0 && GX2GetSwapInterval() == 1);      /* 59.94 a second */
  GX2WaitForVsync(); GX2SwapScanBuffers(); GX2GetSwapStatus(&a, &b, &f, &v); CHECK(a == 1 && b == 0 && f == 0 && v != 0); GX2WaitForVsync(); GX2GetSwapStatus(&a, &b, &f, &v); CHECK(a == 1 && b == 1 && f == v && flips == 1);
  t = OSGetTime(); for (i = 0; i < 65; ++i) GX2SwapScanBuffers(); t = OSGetTime() - t; GX2GetSwapStatus(&a, &b, &f, &v); CHECK(a - b == 5 && t > TICKS * 58 / 60 && t < TICKS * 62 / 60);   /* never more than 5 ahead */
  GX2WaitForFreeScanBuffer(1); GX2GetSwapStatus(&a, &b, 0, 0); CHECK(a == b && a == 66);
  GX2SetSwapInterval(2); t = OSGetTime(); for (i = 0; i < 10; ++i) { GX2SwapScanBuffers(); GX2WaitForFreeScanBuffer(1); } t = OSGetTime() - t; CHECK(t > TICKS * 18 / 60 && t < TICKS * 21 / 60); GX2SetSwapInterval(1);
  at = GX2GetLastSubmittedTimeStamp(); GX2Flush(); CHECK(GX2GetLastSubmittedTimeStamp() == at + 1 && GX2WaitTimeStamp(at + 1) && GX2DrawDone());
  GX2SubmitUserTimeStamp(&stamp, 0x123456789ABCDEFULL, 1, 1); CHECK(stamp == 0x123456789ABCDEFULL); GX2SubmitUserTimeStamp(&stamp, 5, 0, 0); CHECK(stamp == 5); OSSleepTicks(1000); CHECK(bottoms == 1 && tops == 0);
  GX2CalcTVSize(5, 0x41A, 2, &a, &scale); one = a / 2; CHECK(a > 1920 * 1080 * 8 && a < 1920 * 1100 * 8 && scale == 0); GX2SetTVBuffer((void *)0xF4001000, a, 5, 0x41A, 2);
  GX2GetCurrentScanBuffer(1, color); GX2SwapScanBuffers(); GX2GetCurrentScanBuffer(1, next); GX2SwapScanBuffers();
  CHECK(color[1] == 1920 && color[2] == 1080 && color[5] == 0x41A && color[15] == 1920 && color[0x88 / 4] && color[12] == 4); CHECK((color[9] == 0xF4001000) != (next[9] == 0xF4001000)); CHECK((color[9] ^ next[9]) && (color[9] > next[9] ? color[9] - next[9] : next[9] - color[9]) >= one - 4096);
  GX2CalcDRCSize(1, 0x1A, 2, &a, &scale); CHECK(a > 854 * 480 * 8 && a < 900 * 500 * 8); GX2SetDRCConnectCallback(0, on_drc); GX2SetDRCConnectCallback(1, on_drc); CHECK(drc == 23);
}
static void list_part(void) {
  u32 *w = (u32 *)list, n, i, regs[2], shader[8]; static u8 program[1024] __attribute__((aligned(256)));
  static u32 attributes[3][8] = {{0, 0, 0, 0x811, 0, 0, 0x00010205, 3}, {1, 0, 12, 0x20A, 0, 0, 0x00010203, 3}, {5, 2, 4, 0x80D, 1, 4, 0x00010405, 2}};
  memset(list, 0xCC, sizeof list);
  GX2BeginDisplayListEx(list, sizeof list, 1);
  GX2InitBlendControlReg(regs, 2, 4, 5, 0, 1, 1, 5, 3); GX2SetBlendControlReg(regs); GX2SetBlendControl(2, 4, 5, 0, 1, 1, 5, 3);
  GX2SetViewport(10, 20, 1280, 720, 0, 1); GX2SetAlphaTest(1, 6, 0.5f); GX2SetDepthStencilControl(1, 1, 3, 1, 1, 7, 2, 1, 3, 4, 5, 6, 7); GX2SetVertexUniformReg(16, 4, shader); GX2DrawEx(4, 36, 0, 1);
  n = GX2EndDisplayList(list); CHECK(n % 32 == 0 && n > 100 && n < 200 && *(u32 *)(list + n) == 0xCCCCCCCC);
  CHECK(w[0] == 0x5A004002 && w[3] == 0x5A004002 && w[1] == 2 && w[1] == w[4] && w[2] == w[5] && w[2] == regs[1] && w[2] == (4 | 5 << 8 | 1 << 16 | 3 << 21 | 5 << 24 | 1 << 29));
  CHECK(w[6] == 0x5A00F006 && whole(w[7]) == 640 && whole(w[8]) == 650 && whole(w[9]) == -360 && whole(w[10]) == 380 && whole(w[11]) == 0.5f && whole(w[12]) == 0.5f); CHECK(w[13] == 0x5A001002 && w[14] == 14 && whole(w[15]) == 0.5f);
  CHECK(w[17] == (1 | 1 << 1 | 1 << 2 | 3 << 4 | 1 << 7 | 7 << 8 | 3 << 11 | 2 << 14 | 1 << 17 | 4 << 20 | 7u << 23 | 5 << 26 | 6u << 29));
  GX2CallDisplayList(list, n);
  n = GX2CalcFetchShaderSizeEx(3, 0, 0); CHECK(n == 16 + 48); GX2InitFetchShaderEx(shader, program, 3, attributes[0], 0, 0); CHECK(shader[2] == n && shader[3] == (u32)program && shader[4] == 3 && shader[5] == 1 && shader[6] == 4);
  w = (u32 *)(program + 16); CHECK(w[0] == 0 && w[4] == 0x10000 && w[5] == 12 && w[8] == (0x50000 | 1 << 8 | 2) && w[10] == (1u << 31 | 2u << 28 | 0x80D) && w[11] == 0x00010405);
}
static void buffer_part(void) {
  u32 b[4] = {0x10 | 1 << 12 | 1 << 13, 12, 100, 0}, before = MEMGetTotalFreeSizeForExpHeap(MEMGetBaseHeapHandle(1)); static u8 mine[64]; u8 *p;
  CHECK(GX2RGetBufferAllocationSize(b) == 1216 && GX2RCreateBuffer(b) && b[3] && !(b[3] & 63) && b[0] >> 29 == 1); p = GX2RLockBufferEx(b, 0); CHECK(p == (u8 *)b[3]); memset(p, 1, 1200); GX2RUnlockBufferEx(b, 0);
  GX2RDestroyBufferEx(b, 0); CHECK(!b[3] && MEMGetTotalFreeSizeForExpHeap(MEMGetBaseHeapHandle(1)) == before); CHECK(GX2RCreateBufferUserMemory(b, mine, 64) && b[3] == (u32)mine && !(b[0] >> 29)); GX2RDestroyBufferEx(b, 0); CHECK(!b[3]);
}
static u32 connected[8], adapter, info_told, samples;
static void on_pro(int ch, int status) { connected[ch] = status == 0 ? 1 : 2; }
static void on_cube(int ch, int status) { connected[ch + 4] = status == 0 ? 1 : 2; }
static void on_adapter(int n, int on) { adapter = 1 + n * 2 + on; }
static void on_info(int ch, int status) { info_told = info_told * 16 + ch * 2 + (status == 0); }
static void on_sample(int n) { ++samples; }
static void pad_part(void) {                       /* the test holds: 0 GameCube, 1 Pro, 2 GamePad */
  u32 cube[16 * 6], pro[0xF0 / 4], pad[0xAC / 4], type, i; int e, n; s8 *axes = (s8 *)(cube + 3); u8 *t = (u8 *)(cube + 4), info[24];
  HPADInit(); CHECK(HPADRead(0, cube, 16) == 1); CHECK((cube[0] & 0xFFF) == (1 | 0x200 | 0x100) && cube[1] == cube[0] && !cube[2]); CHECK(axes[0] == 56 && axes[1] == -28 && axes[2] == 0 && axes[3] == 44 && t[0] == 75 && t[1] == 150 && !cube[5]);
  CHECK((cube[0] & 0xFF000) == (0x2000 | 0x80000)); CHECK(HPADRead(0, cube, 16) == 0); OSSleepTicks(TICKS / 150); CHECK(HPADRead(0, cube, 16) == 1 && (cube[0] & 1) && !cube[1]); CHECK(HPADRead(1, cube, 16) < 0 && HPADRead(3, cube, 16) < 0);
  CHECK(KPADReadEx(1, pro, 1, &e) == 0 && e == -5); KPADInitEx(0, 0); CHECK(KPADReadEx(1, pro, 1, &e) == 1 && e == 0); CHECK(((u8 *)pro)[0x5C] == 0x1F && ((u8 *)pro)[0x5F] == 0x16 && pro[0x60 / 4] == (0x40 | 0x1000 | 0x400000) && pro[0x64 / 4] == pro[0x60 / 4]); CHECK(whole(pro[0x74 / 4]) == -0.75f && whole(pro[0x6C / 4]) == 0.25f);
  CHECK(KPADReadEx(0, pro, 1, &e) == 0 && e == -2); CHECK(WPADProbe(1, &type) == 0 && type == 0x1F && WPADProbe(0, &type) == -1 && type == 0xFD);
  CHECK(VPADRead(0, pad, 1, &e) == 1 && e == 0 && pad[0] == (0x2000 | 0x20) && pad[1] == pad[0] && whole(pad[3]) == 0 && ((u8 *)pad)[0xA1] == 0xC0); CHECK(VPADRead(0, pad, 1, &e) == 0 && e == -1 && VPADRead(1, pad, 1, &e) == 0 && e == -2);
  KPADSetConnectCallback(1, on_pro); KPADSetConnectCallback(3, on_pro); HPADSetConnectCallback(0, on_cube); HPADSetGgggConnectCallback(0, on_adapter); HPADSetSamplingCallback(0, on_sample); WPADGetInfoAsync(1, info, on_info); WPADGetInfoAsync(2, info, on_info);
  OSSleepTicks(TICKS / 10); CHECK(connected[1] == 1 && connected[3] == 0 && connected[4] == 1 && adapter == 2 && info_told == 0x34); CHECK(samples >= 18 && samples <= 21);
  KPADSetBtnRepeat(1, 0.2f, 0.05f); OSSleepTicks(TICKS / 100); KPADReadEx(1, pro, 1, &e); CHECK(!(pro[0x60 / 4] >> 31)); n = 0; for (i = 0; i < 100; ++i) { OSSleepTicks(TICKS / 100); if (KPADReadEx(1, pro, 1, &e) == 1) n += pro[0x60 / 4] >> 31; } CHECK(n >= 15 && n <= 21);
}
static u32 left_at, left_order; static u32 leaving(void *p) { left_order = left_order * 10 + (u32)p; return 0; }
static void ui_part(void) { ProcUIInitEx(leaving, 0); CHECK(ProcUIInForeground() && ProcUIProcessMessages(1) == 0); ProcUIRegisterCallback(2, leaving, (void *)1, 5); ProcUIRegisterCallback(2, leaving, (void *)2, 50); ProcUIRegisterCallback(0, leaving, (void *)9, 0); ProcUIRegisterCallback(2, leaving, (void *)3, 5); }

static struct { float x, y, vx; u32 hits; } who[2]; static u32 frames, mixed; static float vertices[64][4];
int entry(int argc, char **argv) {
  u32 cube[16 * 6], pro[0xF0 / 4], i, n; int e;
  screen_part(); list_part(); buffer_part(); pad_part(); ui_part();
  OSReport("%d checks, %d bad\n", checks, bad);
  while (!quit) {                                 /* a game: read, move, build the list, show, wait */
    n = HPADRead(0, cube, 16); if ((int)n > 0) { who[0].vx += ((s8 *)(cube + 3))[0] * 0.01f; if (cube[1] & 1) who[0].hits++; mixed = mixed * 31 + cube[0] + cube[2] * 7; }
    n = KPADReadEx(1, pro, 1, &e); if (n) { who[1].vx += whole(pro[0x6C / 4]) * 0.3f; if (pro[0x64 / 4]) who[1].hits += pro[0x64 / 4]; }
    for (i = 0; i < 2; ++i) { who[i].x += who[i].vx; who[i].vx *= 0.93f; if (who[i].x > 100 || who[i].x < -100) who[i].x *= -0.5f; }
    for (i = 0; i < 64; ++i) vertices[i][i & 3] = vertices[i][i + 1 & 3] * 0.5f + who[i & 1].x;
    GX2BeginDisplayListEx(list2, sizeof list2, 1); GX2SetViewport(who[0].x, who[1].x, 1280, 720, 0, 1); GX2SetVertexUniformReg(0, 32, vertices); GX2SetAttribBuffer(0, sizeof vertices, 16, vertices); GX2DrawEx(4, 60 + (who[0].hits & 3), 0, 1); n = GX2EndDisplayList(list2);
    GX2ClearBuffersEx(list, list2, 0, 0, who[0].x, 1, 1, 0, 3); GX2CallDisplayList(list2, n); GX2SwapScanBuffers(); if (frames & 1) GX2WaitForVsync(); else GX2WaitForFreeScanBuffer(1); ++frames; mixed += vsyncs + flips * 3 + samples;
  }
  ProcUIShutdown(); if (left_order != 213) { ++bad; OSReport("BAD order of leaving %d\n", left_order); }
  exit(bad ? 1 : 7);
  return 0;
}
