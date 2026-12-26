/* A small game for the frame-by-frame driver: two players, a worker thread, pictures, and three ways to stop.
   It uses the left stick and the buttons, and never looks at player 2's right stick.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16;
extern void OSReport(const char *f, ...);
#define API(r, n, ...) extern r n(__VA_ARGS__)
API(void, GX2Init, u32 *); API(void, GX2WaitForVsync, void); API(void, GX2SwapScanBuffers, void); API(void, GX2SetAlphaTest, int, u32, float);
API(int, VPADRead, u32, u32 *, u32, int *); API(void, KPADInitEx, void *, u32); API(int, KPADReadEx, u32, u32 *, u32, int *); API(int, HPADInit, void); API(int, HPADRead, u32, u32 *, u32);
API(int, OSCreateThread, void *, int (*)(int, void *), int, void *, void *, u32, int, u32); API(int, OSResumeThread, void *);
API(void, OSInitSemaphore, void *, int); API(int, OSWaitSemaphore, void *); API(int, OSSignalSemaphore, void *); API(void, exit, int);
API(void, AXInit, void); API(u32 *, AXAcquireVoice, u32, void *, u32); API(void, AXSetVoiceOffsets, u32 *, void *); API(void, AXSetVoiceVe, u32 *, void *); API(int, AXSetVoiceDeviceMix, u32 *, u32, u32, void *); API(void, AXSetVoiceSrcType, u32 *, u32); API(int, AXSetVoiceSrcRatio, u32 *, float); API(void, AXSetVoiceState, u32 *, u32);

static struct { float x, vx; u32 hits; } who[2];
static u32 work[1024], turns, table;
static u32 thread[0x800 / 4] __attribute__((aligned(16))), start_sem[8], done_sem[8], never[8];
static u8 stack[16384] __attribute__((aligned(16)));
static int worker(int argc, void *argv) {
  u32 i;
  for (;;) { OSWaitSemaphore(start_sem); ++turns; for (i = 0; i < 1024; ++i) work[i] = work[i] * 1664525u + turns + (u32)(who[i & 1].x * 64.0f); OSSignalSemaphore(done_sem); }
}
int entry(int argc, char **argv) {
  static short wave[960]; static u16 mix[6][4][2], ve[2] = {0x8000, 0}; static struct { u16 format, loop; u32 at[3]; void *data; } sound = {0xA, 1, {0, 959, 0}, wave}; u32 *voice;
  static u32 cube[16 * 6], pro[0xF0 / 4], pad[0xAC / 4]; int e, i;
  GX2Init(0); HPADInit(); KPADInitEx(0, 0); OSInitSemaphore(start_sem, 0); OSInitSemaphore(done_sem, 0); OSInitSemaphore(never, 0);
  OSCreateThread(thread, worker, 0, 0, stack + sizeof stack, sizeof stack, 17, 4); OSResumeThread(thread);
  table = VPADRead(0, pad, 1, &e) == 1 && e == 0;           /* the GamePad is always there */
  OSReport("GamePad %s\n", table ? "found" : "MISSING");
  for (i = 0; i < 960; ++i) wave[i] = i * 7919; AXInit(); voice = AXAcquireVoice(9, 0, 0); mix[0][0][0] = mix[1][0][0] = 0x4000;
  AXSetVoiceVe(voice, ve); AXSetVoiceDeviceMix(voice, 0, 0, mix); AXSetVoiceOffsets(voice, &sound); AXSetVoiceSrcType(voice, 1); AXSetVoiceState(voice, 1);
  for (;;) {
    AXSetVoiceSrcRatio(voice, 1.0f + who[0].x * 0.005f);
    if (HPADRead(0, cube, 16) > 0) { who[0].vx += ((s8 *)(cube + 3))[0] * 0.01f; who[0].hits += cube[1] & 1; }
    if (KPADReadEx(1, pro, 1, &e) == 1) { union { u32 u; float f; } v; v.u = pro[0x6C / 4]; who[1].vx += v.f * 0.3f; who[1].hits += (pro[0x64 / 4] & 0x40) != 0; }
    if (cube[0] & 0x100) { if (cube[0] & 1) exit(5); OSWaitSemaphore(never); }     /* Start: stop for good. With A: end */
    OSSignalSemaphore(start_sem); OSWaitSemaphore(done_sem);
    for (i = 0; i < 2; ++i) { who[i].x += who[i].vx; who[i].vx *= 0.97f; if (who[i].x > 90 || who[i].x < -90) who[i].x *= -0.5f; }
    GX2SetAlphaTest(1, 6, who[0].x + who[1].x); GX2SwapScanBuffers(); GX2WaitForVsync();
  }
}
