/* Uses the console's system functions the way games do. The part up to "== console only" also runs on a real
   PowerPC Linux (in qemu), where printf and the calendar are the C library's: both must print the same.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long long u64; typedef long long s64;
typedef __builtin_va_list va_list;
#define TICKS 62156250LL
#ifdef LINUX
#include <stdio.h>
#include <time.h>
#define OSReport printf
#define OSVReport vprintf
static void OSTicksToCalendarTime(s64 t, int *o) {
  s64 s = t / TICKS, r = t % TICKS; time_t at; struct tm g;
  if (r < 0) { r += TICKS; --s; }
  at = s + 946684800; gmtime_r(&at, &g);
  o[0] = g.tm_sec; o[1] = g.tm_min; o[2] = g.tm_hour; o[3] = g.tm_mday; o[4] = g.tm_mon; o[5] = g.tm_year + 1900; o[6] = g.tm_wday; o[7] = g.tm_yday;
  o[8] = r * 1000000 / TICKS / 1000; o[9] = r * 1000000 / TICKS % 1000;
}
static s64 OSCalendarTimeToTicks(int *o) {
  struct tm g = {o[0], o[1], o[2], o[3], o[4], o[5] - 1900};
  return (s64)(timegm(&g) - 946684800) * TICKS + (o[8] * 1000 + o[9]) * TICKS / 1000000;
}
#else
extern void OSReport(const char *f, ...); extern void OSVReport(const char *f, va_list v);
extern void OSTicksToCalendarTime(s64 t, int *o); extern s64 OSCalendarTimeToTicks(int *o);
#endif
static void report(const char *f, ...) { va_list v; __builtin_va_start(v, f); OSVReport(f, v); __builtin_va_end(v); }
static void same_as_linux(void) {
  static const char text[] = "Mario"; int i, o[10]; u64 seed = 99;
  OSReport("%d %i %u %x %X %o %c %%\n", -5, 7, 4000000000u, 48879, 48879, 8, 'A');
  OSReport("[%5d] [%-5d] [%05d] [%+d] [% d] [%#x] [%.3d] [%8.3d]\n", 42, 42, 42, 42, 42, 255, 7, 7);
  OSReport("[%s] [%10s] [%-10s] [%.3s] [%*d] [%-*d] [%.*f]\n", text, text, text, text, 6, 9, 6, 9, 2, 3.14159);
  OSReport("%f %e %g %10.3f %-10.2f| %G %.0f %E\n", 1.5, 12345.678, 0.0001, -2.71828, 9.999, 1e20, 2.5, 1e-9);
  OSReport("%lld %llu %llx %d %lld\n", -1234567890123LL, 18446744073709551615ULL, 0x123456789ABCDEFULL, 3, 5LL);
  OSReport("%d %lld %d %lld %d %lld %d %f\n", 1, 2LL, 3, 4LL, 5, 6LL, 7, 8.25);
  OSReport("%d %d %d %d %d %d %d %d %d %d\n", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
  OSReport("%f %f %f %f %f %f %f %f %f %d %f %lld\n", 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10, 11.0, 12LL);
  OSReport("%hd %hu %hhd %hhu %ld %lu %zu\n", 70000, 70000, 300, 300, -9L, 9UL, sizeof(int));
  report("%s %d %f %lld %d %f\n", text, 1, 2.5, 3LL, 4, 5.5);
  report("%d %d %d %d %d %d %d %d %lld %f %f %f %f %f %f %f %f %f %s\n", 1, 2, 3, 4, 5, 6, 7, 8, 9LL, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, text);
  for (i = 0; i < 400; ++i) {
    s64 t; seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
    t = (s64)(seed >> 1) % (TICKS * 86400 * 365 * 60) - (i % 4 == 0 ? TICKS * 86400 * 365 * 30 : 0);
    OSTicksToCalendarTime(t, o);
    OSReport("%d-%d-%d %d:%d:%d.%d.%d %d %d ", o[5], o[4], o[3], o[2], o[1], o[0], o[8], o[9], o[6], o[7]);
    o[3] += i % 50; o[2] += i % 30; o[4] += i % 5;       /* dates that need carrying, as games make them */
    OSReport("%lld\n", OSCalendarTimeToTicks(o));
  }
}
#ifdef LINUX
int main(void) { same_as_linux(); return 0; }
#else
#define API(r, n, ...) extern r n(__VA_ARGS__)
API(int, OSCreateThread, void *, int (*)(int, void *), int, void *, void *, u32, int, u32); API(int, OSResumeThread, void *); API(void, OSExitThread, int);
API(int, OSJoinThread, void *, int *); API(int, OSIsThreadTerminated, void *); API(void *, OSGetCurrentThread, void); API(void *, OSGetDefaultThread, u32);
API(int, OSGetThreadPriority, void *); API(int, OSSetThreadPriority, void *, int); API(int, OSGetThreadAffinity, void *); API(int, OSSetThreadAffinity, void *, u32);
API(void *, OSGetThreadSpecific, u32); API(void, OSSetThreadSpecific, u32, void *); API(void, OSYieldThread, void); API(void, OSSleepTicks, s64);
API(int, OSGetCoreId, void); API(int, OSGetCoreCount, void); API(int, OSDisableInterrupts, void); API(int, OSRestoreInterrupts, int); API(void, OSDetachThread, void *);
API(void, OSInitMutex, void *); API(void, OSLockMutex, void *); API(int, OSTryLockMutex, void *); API(void, OSUnlockMutex, void *);
API(void, OSFastMutex_Init, void *, const char *); API(void, OSFastMutex_Lock, void *); API(void, OSFastMutex_Unlock, void *);
API(void, OSInitCond, void *); API(void, OSWaitCond, void *, void *); API(void, OSSignalCond, void *);
API(void, OSInitEvent, void *, int, int); API(void, OSSignalEvent, void *); API(void, OSResetEvent, void *); API(void, OSWaitEvent, void *); API(int, OSWaitEventWithTimeout, void *, s64);
API(void, OSInitSemaphore, void *, int); API(int, OSWaitSemaphore, void *); API(int, OSSignalSemaphore, void *);
API(void, OSInitMessageQueue, void *, void *, int); API(int, OSSendMessage, void *, void *, u32); API(int, OSReceiveMessage, void *, void *, u32);
API(void, OSInitSpinLock, void *); API(int, OSAcquireSpinLock, void *); API(int, OSReleaseSpinLock, void *);
API(u64, OSGetAtomic64, u64 *); API(u64, OSSetAtomic64, u64 *, u64); API(s64, OSAddAtomic64, u64 *, s64);
API(s64, OSGetTime, void); API(s64, OSGetSystemTime, void); API(u32, OSGetTick, void);
API(void, OSCreateAlarm, void *); API(int, OSSetAlarm, void *, s64, void (*)(void *, void *)); API(int, OSSetPeriodicAlarm, void *, s64, s64, void (*)(void *, void *));
API(int, OSCancelAlarm, void *); API(void, OSSetAlarmUserData, void *, void *); API(void *, OSGetAlarmUserData, void *);
API(void *, memcpy, void *, const void *, u32); API(void *, memmove, void *, const void *, u32); API(void *, memset, void *, int, u32); API(void *, OSBlockMove, void *, const void *, u32, int);
API(void *, OSBlockSet, void *, int, u32); API(void, DCZeroRange, void *, u32);
API(void *, MEMCreateExpHeapEx, void *, u32, u32); API(void *, MEMDestroyExpHeap, void *); API(void *, MEMAllocFromExpHeapEx, void *, u32, int); API(void, MEMFreeToExpHeap, void *, void *);
API(int, MEMSetAllocModeForExpHeap, void *, int); API(u32, MEMGetTotalFreeSizeForExpHeap, void *); API(u32, MEMGetAllocatableSizeForExpHeapEx, void *, int);
API(void *, MEMAllocFromFrmHeapEx, void *, u32, int); API(u32, MEMGetAllocatableSizeForFrmHeapEx, void *, int); API(void *, MEMGetBaseHeapHandle, int);
API(void *, MEMAllocFromAllocator, void *, u32); API(void, MEMFreeToAllocator, void *, void *); API(int, OSGetMemBound, int, u32 *, u32 *);
API(int, OSGetForegroundBucket, u32 *, u32 *); API(u8 *, LCAlloc, u32); API(void, LCDealloc, void *); API(u32, LCGetUnallocated, void); API(void, LCLoadDMABlocks, void *, void *, u32); API(void, LCStoreDMABlocks, void *, void *, u32);
API(void, __ghs_mtx_init, void *); API(void, __ghs_mtx_lock, void *); API(void, __ghs_mtx_unlock, void *); API(void, __ghs_mtx_dst, void *);
API(u32 *, __ghs_flock_ptr, void *); API(void, __ghs_flock_file, u32); API(void, __ghs_funlock_file, u32); API(void, __ghsLock, void); API(void, __ghsUnlock, void);
API(int, OSDynLoad_Acquire, const char *, u32 *); API(u32 *, OSGetSystemInfo, void); API(void, exit, int);
extern void *(*MEMAllocFromDefaultHeapEx)(u32, int); extern void *(*MEMAllocFromDefaultHeap)(u32); extern void (*MEMFreeToDefaultHeap)(void *);
extern u16 __gh_FOPEN_MAX; extern u32 _iob[100][4]; extern void (*__atexit_cleanup)(int); extern void (*__cpp_exception_init_ptr)(u32 *); extern void (*__cpp_exception_cleanup_ptr)(u32 *);

volatile u32 pads[2], quit;                              /* the test writes these */
static u32 bad, checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++bad; OSReport("BAD line %d: %s\n", __LINE__, #x); } } while (0)
static u32 seed = 7;
static u32 rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
#define THREAD(n) static u32 n[0x1C0]; static u8 n##_stack[16384]
#define MAKE(n, f, arg, ptr, prio, attr) OSCreateThread(n, f, arg, ptr, n##_stack + 16384, 16384, prio, attr)
THREAD(ta); THREAD(tb); THREAD(tc); THREAD(td);
static u32 preinit_heaps[3], cleaned, inits, cleans;
void __preinit_user(u32 *a, u32 *b, u32 *c) { preinit_heaps[0] = *a; preinit_heaps[1] = *b; preinit_heaps[2] = *c; }
static void on_exit(int code) { OSReport("cleanup %d\n", code); }
static void eh_init(u32 *p) { ++inits; *p = 0x1234; }
static void eh_clean(u32 *p) { if (*p == 0x1234) ++cleans; }

static void memory_part(void) {
  static u8 a[4200], b[4200]; int k, i;
  for (k = 0; k < 300; ++k) {
    u32 n = rnd() % 2000, from = rnd() % 2000, to = rnd() % 2000, v = rnd() & 255;
    for (i = 0; i < 4200; ++i) a[i] = b[i] = (u8)rnd();
    if (k % 3 == 0) { CHECK(memmove(a + to, a + from, n) == a + to); if (to < from) for (i = 0; i < (int)n; ++i) b[to + i] = b[from + i]; else for (i = n - 1; i >= 0; --i) b[to + i] = b[from + i]; }
    else if (k % 3 == 1) { memset(a + to, v, n); for (i = 0; i < (int)n; ++i) b[to + i] = v; }
    else { u32 z = (u32)(a + to), e = (z + n + 31) & ~31u; z &= ~31u; if (n && z >= (u32)a) { DCZeroRange(a + to, n); for (; z < e; ++z) b[z - (u32)a] = 0; } }
    for (i = 0; i < 4200 && a[i] == b[i]; ++i) {}
    CHECK(i == 4200);
  }
  OSBlockMove(a, b, 100, 1); OSBlockSet(a, 9, 4); CHECK(a[0] == 9 && a[3] == 9 && a[4] == b[4]);
}
static u8 heap_space[300000];
static void heap_part(int flags, int mode) {
  void *h = MEMCreateExpHeapEx(heap_space + 3, 299990, flags); u32 total = MEMGetTotalFreeSizeForExpHeap(h); static struct { u8 *p; u32 n; u8 v; } s[200]; u32 i, k, fails = 0;
  CHECK(h && total > 299000 && MEMGetAllocatableSizeForExpHeapEx(h, 4) == total);
  MEMSetAllocModeForExpHeap(h, mode);
  for (i = 0; i < 200; ++i) s[i].p = 0;
  for (k = 0; k < 20000; ++k) {
    i = rnd() % 200;
    if (s[i].p) {
      u32 j = 0; while (j < s[i].n && s[i].p[j] == s[i].v) j += 1 + (k & 7);
      if (j < s[i].n) { CHECK(!"block changed"); return; }
      MEMFreeToExpHeap(h, s[i].p); s[i].p = 0;
    } else {
      static const int aligns[] = {4, 8, 32, 64, 256, 4096, -4, -32, -256, -4096}; int al = aligns[rnd() % 10]; u32 n = rnd() % (k % 50 == 0 ? 60000 : 3000), j;
      u32 most = MEMGetAllocatableSizeForExpHeapEx(h, al);
      u8 *p = MEMAllocFromExpHeapEx(h, n, al);
      if (!p) { ++fails; if (most >= ((n + 3) & ~3u) && n) { CHECK(!"refused what fits"); return; } continue; }
      if ((u32)p & ((al < 0 ? -al : al) - 1) || p < heap_space || p + n > heap_space + 300000) { CHECK(!"bad address"); return; }
      if (flags & 1) for (j = 0; j < n; ++j) if (p[j]) { CHECK(!"not cleared"); return; }
      s[i].p = p; s[i].n = n; s[i].v = (u8)k; memset(p, (u8)k, n);
    }
  }
  for (i = 0; i < 200; ++i) if (s[i].p) MEMFreeToExpHeap(h, s[i].p);
  CHECK(MEMGetTotalFreeSizeForExpHeap(h) == total && MEMGetAllocatableSizeForExpHeapEx(h, 4) == total && fails > 10);
  MEMDestroyExpHeap(h);
}
static void *my_alloc(void **a, u32 n) { return MEMAllocFromExpHeapEx(a[1], n, (int)a[2]); }
static void my_free(void **a, void *p) { MEMFreeToExpHeap(a[1], p); }
static void more_memory(void) {
  static void *funcs[2]; static void *al[4]; u32 at, size, i; void *p, *mem1 = MEMGetBaseHeapHandle(0), *fg = MEMGetBaseHeapHandle(8), *q; u8 *lc, *lc2; static u8 line[4096] __attribute__((aligned(32)));
  CHECK(preinit_heaps[0] == (u32)mem1 && preinit_heaps[1] == (u32)fg && preinit_heaps[2] == (u32)MEMGetBaseHeapHandle(1) && !MEMGetBaseHeapHandle(3));
  CHECK((u32)mem1 == 0xF4000000 && (u32)fg == 0xE0000000);
  size = MEMGetAllocatableSizeForFrmHeapEx(mem1, 256);
  p = MEMAllocFromFrmHeapEx(mem1, 1000, 256); q = MEMAllocFromFrmHeapEx(mem1, 5000, -4096);
  CHECK(!((u32)p & 255) && !((u32)q & 4095) && (u32)q > (u32)p + 30000000 && MEMGetAllocatableSizeForFrmHeapEx(mem1, 256) < size - 6000);
  memset(p, 3, 1000); CHECK(((u8 *)p)[999] == 3 && !MEMAllocFromFrmHeapEx(mem1, 0x2000000, 4));
  p = MEMAllocFromDefaultHeapEx(100000000, 8192); q = MEMAllocFromDefaultHeap(10); CHECK(p && !((u32)p & 8191) && q && !((u32)q & 63));
  MEMFreeToDefaultHeap(p); MEMFreeToDefaultHeap(q);
  funcs[0] = my_alloc; funcs[1] = my_free; al[0] = funcs; al[1] = MEMGetBaseHeapHandle(1); al[2] = (void *)64;
  size = MEMGetTotalFreeSizeForExpHeap(al[1]); p = MEMAllocFromAllocator(al, 500); CHECK(p && !((u32)p & 63) && MEMGetTotalFreeSizeForExpHeap(al[1]) < size);
  MEMFreeToAllocator(al, p); CHECK(MEMGetTotalFreeSizeForExpHeap(al[1]) == size);
  CHECK(OSGetMemBound(1, &at, &size) == 0 && at == 0xF4000000 && size == 0x2000000); CHECK(OSGetMemBound(2, &at, &size) == 0 && at + size == 0x50000000); CHECK(OSGetForegroundBucket(&at, &size) && at == 0xE0000000);
  CHECK(LCGetUnallocated() == 16384); lc = LCAlloc(1000); lc2 = LCAlloc(512); CHECK((u32)lc == 0xFFC40000 && lc2 == lc + 1024 && !LCAlloc(16384) && LCGetUnallocated() == 16384 - 1536);
  for (i = 0; i < 4096; ++i) line[i] = (u8)(i * 7);
  LCLoadDMABlocks(lc, line, 4); lc[5] ^= 1; LCStoreDMABlocks(line + 2048, lc, 4); CHECK(line[2048 + 5] == (35 ^ 1) && line[2048 + 127] == (u8)(127 * 7));
  LCDealloc(lc); LCDealloc(lc2); CHECK(LCGetUnallocated() == 16384);
}

static u32 mutex[11], fast[11], spin[4], sem[8], sem2[8], event[9], cond[7], queue[15], messages[4 * 8]; static int order_at, order_of[8]; static u32 counter; static u64 big;
static int count_up(int n, void *lock) {
  int i;
  for (i = 0; i < n; ++i) {
    u32 v; OSLockMutex(mutex); OSLockMutex(mutex); v = counter; if (i % 16 == 0) OSYieldThread(); counter = v + 1; OSUnlockMutex(mutex); OSUnlockMutex(mutex);
    OSFastMutex_Lock(fast); v = ((u32 *)lock)[0]; if (i % 32 == 0) OSSleepTicks(100); ((u32 *)lock)[0] = v + 1; OSFastMutex_Unlock(fast);
    OSAcquireSpinLock(spin); v = ((u32 *)lock)[1]; if (i % 64 == 0) OSSleepTicks(50); ((u32 *)lock)[1] = v + 1; OSReleaseSpinLock(spin);
    OSAddAtomic64(&big, 0x100000001LL);
  }
  return OSGetCoreId() * 100 + n;
}
static int note_order(int n, void *p) { order_of[order_at++] = n; return n; }
static int receiver(int n, void *out) { u32 m[4], i, sum = 0; for (i = 0; i < (u32)n; ++i) { OSReceiveMessage(queue, m, 1); if (m[1] != i) ++bad; sum += m[0] + m[3]; } *(u32 *)out = sum; OSExitThread(n + 1); return 0; }
static int waiter(int n, void *p) { OSLockMutex(mutex); while (!*(volatile u32 *)p) OSWaitCond(cond, mutex); ++counter; OSUnlockMutex(mutex); OSWaitEvent(event); OSWaitSemaphore(sem); OSSignalSemaphore(sem2); return n; }
static void thread_part(void) {
  static u32 shared[2]; int v, i; u32 sum = 0, m[4], go = 0; s64 t;
  OSInitMutex(mutex); OSFastMutex_Init(fast, "fast"); OSInitSpinLock(spin); OSInitCond(cond); OSInitEvent(event, 0, 0); OSInitSemaphore(sem, 0); OSInitSemaphore(sem2, 0);
  CHECK(OSGetCurrentThread() == OSGetDefaultThread(1) && OSGetCoreId() == 1 && OSGetCoreCount() == 3 && OSGetThreadPriority(OSGetCurrentThread()) == 16);
  CHECK(MAKE(ta, count_up, 500, shared, 16, 1) && MAKE(tb, count_up, 600, shared, 16, 2) && MAKE(tc, count_up, 700, shared, 17, 4) && !MAKE(ta, count_up, 1, shared, 16, 1));
  CHECK(!OSIsThreadTerminated(ta) && counter == 0 && OSResumeThread(ta) == 1); OSResumeThread(tb); OSResumeThread(tc);
  CHECK(OSJoinThread(ta, &v) && v == 500); CHECK(OSJoinThread(tb, &v) && v == 700); CHECK(OSJoinThread(tc, &v) && v == 900);
  CHECK(counter == 1800 && shared[0] == 1800 && shared[1] == 1800 && big == 1800ULL * 0x100000001ULL && OSIsThreadTerminated(ta));
  CHECK(inits == 3 && cleans == 3);
  /* on one core the most important goes first, and at once if it is more important than the one that wakes it */
  for (i = 0; i < 3; ++i) { static u32 *const t[3] = {ta, tb, tc}; static u8 *const s[3] = {ta_stack, tb_stack, tc_stack}; static const int p[3] = {20, 18, 10}; OSCreateThread(t[i], note_order, i, 0, s[i] + 16384, 16384, p[i], 0); }
  CHECK(OSGetThreadAffinity(ta) == 2); OSResumeThread(ta); OSResumeThread(tb); CHECK(order_at == 0); OSResumeThread(tc); CHECK(order_at == 1 && order_of[0] == 2);
  CHECK(OSSetThreadPriority(ta, 17) && OSGetThreadPriority(ta) == 17 && !OSSetThreadPriority(ta, 32)); OSJoinThread(tb, 0); OSJoinThread(ta, 0); OSJoinThread(tc, 0); CHECK(order_of[1] == 0 && order_of[2] == 1);
  /* nothing else runs on this core meanwhile */
  order_at = 0; MAKE(ta, note_order, 5, 0, 3, 2); i = OSDisableInterrupts(); OSResumeThread(ta); CHECK(i == 1 && order_at == 0 && OSDisableInterrupts() == 0); OSRestoreInterrupts(i); CHECK(order_at == 1); OSJoinThread(ta, 0);
  OSInitMessageQueue(queue, messages, 8); MAKE(ta, receiver, 100, &sum, 15, 1); OSResumeThread(ta);
  for (i = 0; i < 100; ++i) { m[0] = i * 3; m[1] = i; m[2] = 0; m[3] = 1; CHECK(OSSendMessage(queue, m, 1)); }
  CHECK(OSJoinThread(ta, &v) && v == 101 && sum == 3 * 4950 + 100); CHECK(!OSReceiveMessage(queue, m, 0)); m[0] = 1; OSSendMessage(queue, m, 0); m[0] = 2; OSSendMessage(queue, m, 2); CHECK(OSReceiveMessage(queue, m, 0) && m[0] == 2);
  counter = 0; MAKE(ta, waiter, 1, &go, 12, 1); MAKE(tb, waiter, 2, &go, 12, 4); OSResumeThread(ta); OSResumeThread(tb); OSSleepTicks(100000); CHECK(counter == 0);
  OSLockMutex(mutex); go = 1; OSSignalCond(cond); OSUnlockMutex(mutex); OSSleepTicks(100000); CHECK(counter == 2 && !OSIsThreadTerminated(ta)); OSSignalEvent(event); OSSignalSemaphore(sem); OSWaitSemaphore(sem2); CHECK(OSIsThreadTerminated(ta) + OSIsThreadTerminated(tb) <= 1); OSSignalSemaphore(sem);
  CHECK(OSJoinThread(ta, &v) && v == 1 && OSJoinThread(tb, &v) && v == 2);
  CHECK(OSTryLockMutex(mutex)); OSUnlockMutex(mutex); OSResetEvent(event); t = OSGetTime();
  CHECK(!OSWaitEventWithTimeout(event, 5000000)); t = OSGetTime() - t; CHECK(t >= 310000 && t < 340000);   /* 5 ms = 310,781 ticks */
  CHECK(!OSWaitEventWithTimeout(event, 0)); OSSignalEvent(event); CHECK(OSWaitEventWithTimeout(event, 0));
  t = OSGetSystemTime(); OSSleepTicks(TICKS / 100); t = OSGetSystemTime() - t; CHECK(t >= TICKS / 100 && t < TICKS / 100 + 20000);
  OSSetThreadSpecific(3, &go); CHECK(OSGetThreadSpecific(3) == &go && !OSGetThreadSpecific(4)); OSSetThreadAffinity(OSGetCurrentThread(), 1); CHECK(OSGetCoreId() == 0); OSSetThreadAffinity(OSGetCurrentThread(), 2); CHECK(OSGetCoreId() == 1);
  big = 5; CHECK(OSSetAtomic64(&big, 0xAABBCCDDEEULL) == 5 && OSGetAtomic64(&big) == 0xAABBCCDDEEULL && OSAddAtomic64(&big, -2) == 0xAABBCCDDEELL && big == 0xAABBCCDDECULL);
}
static u32 rang; static s64 rang_at[8];
static void ring(void *alarm, void *context) { if (rang < 8) rang_at[rang] = OSGetTime(); ++rang; *(u32 *)OSGetAlarmUserData(alarm) += 1; }
static void alarm_part(void) {
  static u32 once[24], often[24]; static u32 a, b; int i; s64 t = OSGetTime();
  OSCreateAlarm(once); OSCreateAlarm(often); OSSetAlarmUserData(once, &a); OSSetAlarmUserData(often, &b);
  OSSetAlarm(once, 100000, ring); CHECK(rang == 0); OSSleepTicks(150000); CHECK(rang == 1 && a == 1 && rang_at[0] >= t + 100000 && rang_at[0] < t + 130000 && !OSCancelAlarm(once));
  rang = 0; t = OSGetTime(); OSSetPeriodicAlarm(often, t, 50000, ring); while (rang < 8) OSYieldThread();
  for (i = 1; i < 8; ++i) CHECK(rang_at[i] - rang_at[i - 1] > 48000 && rang_at[i] - rang_at[i - 1] < 52000);
  CHECK(OSCancelAlarm(often) && !OSCancelAlarm(often)); i = rang; OSSleepTicks(500000); CHECK((int)rang == i && (int)b == i);
  OSSetAlarm(once, 100000, ring); CHECK(OSCancelAlarm(once)); OSSleepTicks(200000); CHECK((int)rang == i);
}
static void library_part(void) {
  static u32 locks[512];
  u32 lock = 0, module = 5, i, before, hole;
  __ghs_mtx_init(&lock); CHECK(lock); __ghs_mtx_lock(&lock); __ghs_mtx_lock(&lock); __ghs_mtx_unlock(&lock); __ghs_mtx_unlock(&lock); __ghs_mtx_dst(&lock); CHECK(!lock);
  /* The application can reserve all of its heap and still use the C library. */
  before = MEMGetTotalFreeSizeForExpHeap(MEMGetBaseHeapHandle(1));
  for (i = 0; i < 512; ++i) {
    __ghs_mtx_init(&locks[i]);
    CHECK(locks[i] && (!i || locks[i] > locks[i - 1]));
  }
  CHECK(before == MEMGetTotalFreeSizeForExpHeap(MEMGetBaseHeapHandle(1)));
  hole = locks[219]; __ghs_mtx_dst(&locks[219]); __ghs_mtx_dst(&locks[219]);
  __ghs_mtx_init(&locks[219]); CHECK(locks[219] == hole);
  for (i = 0; i < 512; ++i) __ghs_mtx_dst(&locks[i]);
  __ghsLock(); __ghsLock(); __ghsUnlock(); __ghsUnlock();
  CHECK(__gh_FOPEN_MAX == 100); for (i = 0; i < 100; ++i) CHECK(*__ghs_flock_ptr(_iob[i]) == i); __ghs_flock_file(99); __ghs_funlock_file(99);
  CHECK(_iob[0][3] == 1 && _iob[1][3] == (1 << 18 | 2)); CHECK(OSDynLoad_Acquire("erreula.rpl", &module) != 0 && module == 0); CHECK(OSGetSystemInfo()[0] / 4 == TICKS && OSGetSystemInfo()[1] == 1243125000);
}

/* a small steady load for the rollback test: heaps, alarms, locks and queues, driven by the controllers */
static u8 canvas[3][40000];                              /* written only by the block functions */
static u32 ticked, work[32], frames;
static void tick(void *alarm, void *context) { ++ticked; work[ticked & 31] ^= pads[0] + ticked; if ((ticked & 3) == 0) OSSignalSemaphore(sem); }
static int player(int n, void *unused) {
  void *mine[16]; u32 i, local = 77 + n; for (i = 0; i < 16; ++i) mine[i] = 0;
  while (!quit) {
    OSWaitSemaphore(sem); memset(canvas[n] + (local & 8191), local >> 9, 20000); memcpy(canvas[n] + 30000, canvas[n] + (local >> 7 & 8191), 9000);
    for (i = 0; i < 12; ++i) {
      u32 k; local = local * 1664525u + 1013904223u + pads[n & 1]; k = local >> 20 & 15;
      OSLockMutex(mutex); if (mine[k]) MEMFreeToDefaultHeap(mine[k]), mine[k] = 0; else { mine[k] = MEMAllocFromDefaultHeapEx((local >> 8 & 4095) + 4, local & 1 ? 64 : -64); memset(mine[k], (int)local, 4); } work[k] += (u32)mine[k]; OSUnlockMutex(mutex);
    }
    OSSleepTicks(local & 65535);
  }
  for (i = 0; i < 16; ++i) if (mine[i]) MEMFreeToDefaultHeap(mine[i]);
  return n;
}
int entry(int argc, char **argv) {
  static u32 al[24]; u32 before; int v;
  same_as_linux();
  OSReport("== console only\n");
  __atexit_cleanup = on_exit; __cpp_exception_init_ptr = eh_init; __cpp_exception_cleanup_ptr = eh_clean;
  CHECK(argc == 1 && argv[0][0] == 'c');
  memory_part(); heap_part(0, 0); heap_part(1, 1); more_memory(); thread_part(); alarm_part(); library_part();
  OSReport("%d checks, %d bad\n", checks, bad);
  before = MEMGetTotalFreeSizeForExpHeap(MEMGetBaseHeapHandle(1));
  OSInitSemaphore(sem, 0); OSCreateAlarm(al); OSSetPeriodicAlarm(al, OSGetTime(), 200000, tick);
  MAKE(ta, player, 0, 0, 14, 1); MAKE(tb, player, 1, 0, 15, 2); MAKE(tc, player, 2, 0, 15, 4); OSResumeThread(ta); OSResumeThread(tb); OSResumeThread(tc);
  while (!quit) {
    /* Cross a frame boundary with a live library lock, then free and reuse it. */
    u32 lock = 0;
    __ghs_mtx_init(&lock); __ghs_mtx_lock(&lock);
    OSSleepTicks(TICKS / 60); ++frames; OSLockMutex(mutex); work[frames & 31] = work[frames & 31] * 31 + pads[1]; OSUnlockMutex(mutex);
    __ghs_mtx_unlock(&lock); __ghs_mtx_dst(&lock);
  }
  OSJoinThread(ta, &v); OSJoinThread(tb, &v); OSJoinThread(tc, &v); OSCancelAlarm(al);
  if (MEMGetTotalFreeSizeForExpHeap(MEMGetBaseHeapHandle(1)) != before) { OSReport("BAD memory lost\n"); ++bad; }
  exit(bad ? 1 : 7);
  return 0;
}
#endif
