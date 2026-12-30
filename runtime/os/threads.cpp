// Threads, locks, alarms and time. SPDX-License-Identifier: GPL-3.0-or-later
#include "os.h"

namespace os {
// Fields of the console's thread object that the game may read
constexpr uint32_t T_EXCEPTIONS = 0x408, T_ERRNO = 0x300, T_TAG = 0x320, T_STATE = 0x324, T_ATTR = 0x325, T_ID = 0x326, T_SUSPEND = 0x328, T_PRIORITY = 0x32C,
                   T_BASE = 0x330, T_EXIT = 0x334, T_STACK = 0x394, T_STACK_END = 0x398, T_ENTRY = 0x39C, T_SPECIFIC = 0x57C, T_NAME = 0x5C0;
constexpr uint32_t T_SIZE = 0x6A0;
static uint32_t self_thread() { return sched::self().handle; }
static void wr8(Context& c, uint32_t a, uint32_t v) { ppc::st8(c, ppc::g_memory, a, v); }
static uint32_t rd8(Context& c, uint32_t a) { return ppc::ld8(c, ppc::g_memory, a); }

// The C++ library sets up its exception data as each thread starts, and cleans it up as it ends
static void exceptions(Context& c, const char* which) {
  const uint32_t at = variable(which), f = at ? rd32(at) : 0;
  if (f) call_guest(c, f, self_thread() + T_EXCEPTIONS);
}
static void leave(Context& c, uint32_t value) {
  const uint32_t me = self_thread();
  if (rd32(me + T_EXCEPTIONS)) { exceptions(c, "__cpp_exception_cleanup_ptr"); wr32(me + T_EXCEPTIONS, 0); }
  sched::exit(value);
}
static void start(Context& c, uint8_t* m) {
  const uint32_t a = c.r[3], b = c.r[4];
  exceptions(c, "__cpp_exception_init_ptr");
  c.r[3] = a; c.r[4] = b;
  ppc::call(c, m, rd32(self_thread() + T_ENTRY));
  leave(c, c.r[3]);
}

bool make_thread(Context& c, uint32_t t, uint32_t entry, uint32_t argc, uint32_t argv, uint32_t stack, uint32_t size, int priority, uint32_t attr) {
  if (!(attr & 7)) attr |= 1u << (sched::on_thread() ? c.core : 1);     // no core named: the caller's
  if (const sched::Thread* old = sched::find(t)) {                      // a finished thread nobody joined
    if (old->status != sched::Status::Done) return false;
    sched::detach(t);
  }
  fill(c, t, 0, T_SIZE);
  if (!sched::create(t, native(start), argc, argv, stack, priority, attr & 7)) stop(c, "cannot allocate thread or stack");
  if (attr & 8) sched::detach(t);
  wr32(t + T_TAG, 0x74487244);
  wr8(c, t + T_STATE, 1); wr8(c, t + T_ATTR, attr);
  ppc::st16(c, ppc::g_memory, t + T_ID, (t >> 3) & 0x7FFF);
  wr32(t + T_SUSPEND, 1); wr32(t + T_PRIORITY, (uint32_t)priority); wr32(t + T_BASE, (uint32_t)priority);
  wr32(t + T_STACK, stack); wr32(t + T_STACK_END, stack - size); wr32(t + T_ENTRY, entry);
  if (size >= 4) wr32(stack - size, 0xDEADBABE);                        // marks the end of the stack
  return true;
}
static void finished_thread(sched::Thread& t) {
  if (rd32(t.handle + T_TAG) != 0x74487244) return;
  Context& c = t.c;
  wr32(t.handle + T_EXIT, t.exit_value);
  wr8(c, t.handle + T_STATE, t.detached ? 0 : 8);
}

#define OS(name) static void name(Context& c, uint8_t*)
OS(OSCreateThread) {
  // the eighth argument is the last one in registers
  ret(c, make_thread(c, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5), (int)arg(c, 6), arg(c, 7)));
}
OS(OSResumeThread) { const uint32_t t = arg(c, 0), n = rd32(t + T_SUSPEND); if (n) wr32(t + T_SUSPEND, n - 1); ret(c, sched::resume(t)); }
OS(OSExitThread) { leave(c, arg(c, 0)); }
OS(OSJoinThread) {
  const uint32_t t = arg(c, 0), out = arg(c, 1); uint32_t v = 0;
  const bool ok = sched::join(t, &v);
  if (ok) { wr8(c, t + T_STATE, 0); if (out) wr32(out, v); }
  ret(c, ok);
}
OS(OSDetachThread) { const uint32_t t = arg(c, 0); wr8(c, t + T_ATTR, rd8(c, t + T_ATTR) | 8); sched::detach(t); }
OS(OSIsThreadTerminated) { const sched::Thread* t = sched::find(arg(c, 0)); ret(c, !t || t->status == sched::Status::Done); }
OS(OSGetCurrentThread) { ret(c, self_thread()); }
OS(OSGetDefaultThread) { ret(c, arg(c, 0) < 3 ? DEFAULT_THREADS + arg(c, 0) * THREAD_STEP : 0); }
OS(OSGetThreadPriority) { ret(c, rd32(arg(c, 0) + T_BASE)); }
OS(OSSetThreadPriority) {
  const uint32_t t = arg(c, 0); const int p = (int)arg(c, 1);
  if (p < 0 || p > 31) { ret(c, 0); return; }
  wr32(t + T_BASE, (uint32_t)p); wr32(t + T_PRIORITY, (uint32_t)p);
  sched::set_priority(t, p);
  ret(c, 1);
}
OS(OSGetThreadAffinity) { ret(c, rd8(c, arg(c, 0) + T_ATTR) & 7); }
OS(OSSetThreadAffinity) {
  const uint32_t t = arg(c, 0), a = arg(c, 1) & 7;
  wr8(c, t + T_ATTR, (rd8(c, t + T_ATTR) & ~7u) | a);
  sched::set_affinity(t, a);
  ret(c, 1);
}
OS(OSSetThreadName) { wr32(arg(c, 0) + T_NAME, arg(c, 1)); }
OS(OSGetThreadSpecific) { ret(c, arg(c, 0) < 16 ? rd32(self_thread() + T_SPECIFIC + arg(c, 0) * 4) : 0); }
OS(OSSetThreadSpecific) { if (arg(c, 0) < 16) wr32(self_thread() + T_SPECIFIC + arg(c, 0) * 4, arg(c, 1)); }
OS(OSYieldThread) { (void)c; sched::yield(); }
OS(OSSleepTicks) { sched::sleep(arg64(c, 0)); }
OS(OSGetCoreId) { ret(c, c.core); }
OS(OSGetCoreCount) { ret(c, 3); }
OS(OSDisableInterrupts) { ret(c, !sched::lock_core(true)); }      // both answer whether they were on before
OS(OSRestoreInterrupts) { const bool was = !sched::lock_core(!arg(c, 0)); ret(c, was); }
OS(__gh_set_errno) { wr32(self_thread() + T_ERRNO, arg(c, 0)); }

// ---- locks ----
OS(OSInitMutex) { guest_sync::mutex_init(arg(c, 0)); }
OS(OSLockMutex) { guest_sync::mutex_lock(arg(c, 0)); }
OS(OSTryLockMutex) { ret(c, guest_sync::mutex_try(arg(c, 0))); }
OS(OSUnlockMutex) { guest_sync::mutex_unlock(arg(c, 0)); }
// Fast mutexes keep owner and count at the same places as the others
OS(OSFastMutex_Init) { const uint32_t m = arg(c, 0), name = arg(c, 1); guest_sync::mutex_init(m); wr32(m, 0x664D7458); wr32(m + 4, name); }
OS(OSInitCond) { guest_sync::cond_init(arg(c, 0)); }
OS(OSWaitCond) { guest_sync::cond_wait(arg(c, 0), arg(c, 1)); }
OS(OSSignalCond) { guest_sync::cond_signal(arg(c, 0)); }
OS(OSInitEvent) { guest_sync::event_init(arg(c, 0), arg(c, 1), arg(c, 2)); }
OS(OSInitEventEx) { const uint32_t e = arg(c, 0), name = arg(c, 3); guest_sync::event_init(e, arg(c, 1), arg(c, 2)); wr32(e + 4, name); }
OS(OSSignalEvent) { guest_sync::event_signal(arg(c, 0)); }
OS(OSSignalEventAll) { guest_sync::event_signal_all(arg(c, 0)); }
OS(OSResetEvent) { guest_sync::event_reset(arg(c, 0)); }
OS(OSWaitEvent) { guest_sync::event_wait(arg(c, 0)); }
OS(OSWaitEventWithTimeout) {
  const uint64_t ns = arg64(c, 2);                       // nanoseconds, unlike the rest
  const uint64_t ticks = ns > ~0ull / 1989 ? sched::NEVER : ns * 1989 / 32000;   // 62.15625 ticks per microsecond
  ret(c, guest_sync::event_wait(arg(c, 0), ns && !ticks ? 1 : ticks));
}
OS(OSInitSemaphore) { guest_sync::semaphore_init(arg(c, 0), (int32_t)arg(c, 1)); }
OS(OSWaitSemaphore) { ret(c, (uint32_t)guest_sync::semaphore_wait(arg(c, 0))); }
OS(OSSignalSemaphore) { ret(c, (uint32_t)guest_sync::semaphore_signal(arg(c, 0))); }
OS(OSInitMessageQueue) { guest_sync::queue_init(arg(c, 0), arg(c, 1), arg(c, 2)); }
OS(OSSendMessage) {
  const uint32_t from = arg(c, 1), flags = arg(c, 2); guest_sync::Message m;
  for (int i = 0; i < 4; ++i) m.v[i] = rd32(from + i * 4);
  ret(c, guest_sync::queue_send(arg(c, 0), m, flags & 1, flags & 2));
}
OS(OSReceiveMessage) {
  const uint32_t to = arg(c, 1); guest_sync::Message m;
  const bool ok = guest_sync::queue_receive(arg(c, 0), m, arg(c, 2) & 1);
  if (ok) for (int i = 0; i < 4; ++i) wr32(to + i * 4, m.v[i]);
  ret(c, ok);
}
OS(OSInitThreadQueue) { fill(c, arg(c, 0), 0, 0x10); }
// Spin locks: owner at 0, depth at 8. Waiting for one never blocks the other cores.
OS(OSInitSpinLock) { fill(c, arg(c, 0), 0, 0x10); }
OS(OSAcquireSpinLock) {
  const uint32_t l = arg(c, 0), me = self_thread();
  if (rd32(l) == me) wr32(l + 8, rd32(l + 8) + 1);
  else { while (rd32(l)) sched::wait(l, sched::NEVER, rd32(l)); wr32(l, me); }
  ret(c, 1);
}
OS(OSReleaseSpinLock) {
  const uint32_t l = arg(c, 0);
  if (rd32(l) == self_thread()) { if (const uint32_t n = rd32(l + 8)) wr32(l + 8, n - 1); else { wr32(l, 0); sched::wake(l); } }
  ret(c, 1);
}
// The C library's own locks
OS(__ghs_flock_ptr) { ret(c, FILE_LOCK_IDS + (arg(c, 0) - variable("_iob")) / 16 * 4); }
static uint32_t file_lock(Context& c) { if (arg(c, 0) >= 100) stop(c, "no such file lock"); return FILE_LOCKS + arg(c, 0) * 0x30; }
OS(__ghs_flock_file) { guest_sync::mutex_lock(file_lock(c)); }
OS(__ghs_funlock_file) { guest_sync::mutex_unlock(file_lock(c)); }
OS(__ghs_flock_destroy) { guest_sync::mutex_init(file_lock(c)); }
OS(__ghsLock) { (void)c; guest_sync::mutex_lock(GHS_LOCK); }
OS(__ghsUnlock) { (void)c; guest_sync::mutex_unlock(GHS_LOCK); }
// The C++ runtime still needs locks after the application replaces MEM2's
// default heap. Keep the mutexes and their allocation state in the OS image.
// A free slot has tag zero. guest_sync::mutex_init sets a live mutex's tag.
constexpr uint32_t MTX_BASE = OS_AREA + 0x8000, MTX_STEP = 0x40;
static_assert(MTX_BASE >= FILE_LOCK_IDS + 100 * 4 && MTX_BASE + 512 * MTX_STEP == FS_STATE);
static uint32_t library_mutex(Context& c, bool allow_empty = false) {
  const uint32_t m = rd32(arg(c, 0));
  if (!m && allow_empty) return 0;
  if (m < MTX_BASE || m >= FS_STATE || (m - MTX_BASE) % MTX_STEP || !rd32(m))
    stop(c, "invalid C library mutex");
  return m;
}
OS(__ghs_mtx_init) {
  for (uint32_t m = MTX_BASE; m < FS_STATE; m += MTX_STEP) if (!rd32(m)) {
    guest_sync::mutex_init(m); wr32(arg(c, 0), m); return;
  }
  stop(c, "all 512 C library mutexes in use");
}
OS(__ghs_mtx_dst) {
  if (const uint32_t m = library_mutex(c, true)) {
    if (rd32(m + 0x1C)) stop(c, "destroying an owned C library mutex");
    fill(c, m, 0, MTX_STEP); wr32(arg(c, 0), 0);
  }
}
OS(__ghs_mtx_lock) { guest_sync::mutex_lock(library_mutex(c)); }
OS(__ghs_mtx_unlock) { guest_sync::mutex_unlock(library_mutex(c)); }

// ---- 64-bit atomics: nothing can interrupt one of our functions ----
OS(OSGetAtomic64) { ret64(c, rd64(arg(c, 0))); }
OS(OSSetAtomic64) { const uint32_t p = arg(c, 0); const uint64_t v = arg64(c, 2), old = rd64(p); wr64(p, v); ret64(c, old); }
OS(OSAddAtomic64) { const uint32_t p = arg(c, 0); const uint64_t v = arg64(c, 2), old = rd64(p); wr64(p, old + v); ret64(c, old); }

// ---- time ----
uint64_t time_now() { return rd64(BASE_TIME) + sched::now(); }
OS(OSGetTime) { ret64(c, time_now()); }
OS(OSGetSystemTime) { ret64(c, sched::now()); }
OS(OSGetTick) { ret(c, (uint32_t)time_now()); }
static int64_t days_to(int64_t year, int month, int day) {      // days since 2000-01-01, month from 1
  year -= month <= 2;
  const int64_t era = (year >= 0 ? year : year - 399) / 400, y = year - era * 400, d = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + y * 365 + y / 4 - y / 100 + d - 730425;
}
constexpr int64_t TICKS = (int64_t)sched::TICKS_PER_SECOND, DAY = 86400;
OS(OSTicksToCalendarTime) {
  const int64_t t = (int64_t)arg64(c, 0); const uint32_t out = arg(c, 2);
  int64_t s = t / TICKS, rest = t % TICKS;
  if (rest < 0) { rest += TICKS; --s; }
  int64_t day = s / DAY, sec = s % DAY;
  if (sec < 0) { sec += DAY; --day; }
  int64_t year = 2000 + day / 366;
  while (days_to(year + 1, 1, 1) <= day) ++year;
  while (days_to(year, 1, 1) > day) --year;
  int month = 1;
  while (month < 12 && days_to(year, month + 1, 1) <= day) ++month;
  const int64_t us = rest * 1000000 / TICKS;
  const int64_t v[10] = {sec % 60, sec / 60 % 60, sec / 3600, day - days_to(year, month, 1) + 1, month - 1, year,
                         ((day + 6) % 7 + 7) % 7, day - days_to(year, 1, 1), us / 1000, us % 1000};   // 2000 began on a Saturday
  for (int i = 0; i < 10; ++i) wr32(out + i * 4, (uint32_t)v[i]);
}
OS(OSCalendarTimeToTicks) {
  const uint32_t in = arg(c, 0); int64_t v[10];
  for (int i = 0; i < 10; ++i) v[i] = (int32_t)rd32(in + i * 4);
  const int64_t year = v[5] + (v[4] >= 0 ? v[4] / 12 : -((11 - v[4]) / 12)), month = ((v[4] % 12) + 12) % 12;
  const int64_t s = (days_to(year, (int)month + 1, 1) + v[3] - 1) * DAY + v[2] * 3600 + v[1] * 60 + v[0];
  ret64(c, (uint64_t)(s * TICKS + (v[8] * 1000 + v[9]) * TICKS / 1000000));
}

// ---- alarms ----
// Callbacks run on a thread of their own per core, more important than any of the game's.
constexpr uint32_t A_CALLBACK = 0x0C, A_GROUP = 0x10, A_NEXT = 0x18, A_PERIOD = 0x28, A_START = 0x30, A_USER = 0x38, A_ACTIVE = 0x3C;
static uint32_t alarm_key(uint32_t core) { return ALARM_THREADS + core * THREAD_STEP + 2; }
static int alarm_slot(uint32_t alarm) {
  for (uint32_t i = 0; i < MAX_ALARMS; ++i) if (rd32(ALARM_LIST + i * 8) == alarm) return (int)i;
  return -1;
}
static bool alarm_off(uint32_t alarm) {
  const int i = alarm ? alarm_slot(alarm) : -1;
  if (i < 0) return false;
  wr32(ALARM_LIST + i * 8, 0); wr32(alarm + A_ACTIVE, 0);
  return true;
}
static void alarm_on(Context& c, uint32_t alarm, uint64_t next, uint64_t period, uint32_t callback) {
  alarm_off(alarm);
  const int i = alarm_slot(0);
  if (i < 0) stop(c, "too many alarms");
  wr64(alarm + A_NEXT, next); wr64(alarm + A_PERIOD, period); wr32(alarm + A_CALLBACK, callback); wr32(alarm + A_ACTIVE, 1);
  wr32(ALARM_LIST + i * 8, alarm); wr32(ALARM_LIST + i * 8 + 4, c.core);
  sched::wake(alarm_key(c.core));
}
OS(alarm_loop) {
  const uint32_t core = arg(c, 0);
  for (;;) {
    uint32_t due = 0; uint64_t soon = sched::NEVER;
    for (uint32_t i = 0; i < MAX_ALARMS; ++i) {
      const uint32_t a = rd32(ALARM_LIST + i * 8);
      if (!a || rd32(ALARM_LIST + i * 8 + 4) != core) continue;
      if (const uint64_t next = rd64(a + A_NEXT); next < soon) { soon = next; due = a; }
    }
    const uint64_t t = time_now();
    if (!due || soon > t) { sched::wait(alarm_key(core), due ? soon - t : sched::NEVER); continue; }
    if (const uint64_t period = rd64(due + A_PERIOD)) wr64(due + A_NEXT, soon + period); else alarm_off(due);
    if (const uint32_t f = rd32(due + A_CALLBACK)) call_guest(c, f, due, self_thread());
  }
}
OS(OSCreateAlarm) { const uint32_t a = arg(c, 0); fill(c, a, 0, 0x58); wr32(a, 0x614C724D); }
OS(OSCreateAlarmEx) { const uint32_t a = arg(c, 0), name = arg(c, 1); fill(c, a, 0, 0x58); wr32(a, 0x614C724D); wr32(a + 4, name); }
OS(OSSetAlarm) {
  if ((int64_t)arg64(c, 2) > 0) alarm_on(c, arg(c, 0), time_now() + arg64(c, 2), 0, arg(c, 4));
  ret(c, 1);
}
OS(OSSetPeriodicAlarm) {                                 // `start` is a date, not a delay
  const uint32_t a = arg(c, 0); const uint64_t start = arg64(c, 2), period = arg64(c, 4), t = time_now();
  if ((int64_t)period > 0) {
    wr64(a + A_START, start);
    alarm_on(c, a, start < t ? start + ((t - start) / period + 1) * period : start, period, arg(c, 6));
  }
  ret(c, 1);
}
OS(OSCancelAlarm) { ret(c, alarm_off(arg(c, 0))); }
OS(OSCancelAlarms) {
  const uint32_t group = arg(c, 0);
  if (group && group != ~0u) for (uint32_t i = 0; i < MAX_ALARMS; ++i) if (const uint32_t a = rd32(ALARM_LIST + i * 8); a && rd32(a + A_GROUP) == group) alarm_off(a);
}
OS(OSSetAlarmUserData) { wr32(arg(c, 0) + A_USER, arg(c, 1)); }
OS(OSGetAlarmUserData) { ret(c, rd32(arg(c, 0) + A_USER)); }

void init_threads(Context& c) {
  sched::on_finish = finished_thread;
  guest_sync::mutex_init(GHS_LOCK);
  fill(c, MTX_BASE, 0, FS_STATE - MTX_BASE);
  for (uint32_t i = 0; i < 100; ++i) { guest_sync::mutex_init(FILE_LOCKS + i * 0x30); wr32(FILE_LOCK_IDS + i * 4, i); }
  for (uint32_t k = 0; k < 3; ++k) {
    const uint32_t t = ALARM_THREADS + k * THREAD_STEP;
    make_thread(c, t, native(alarm_loop), k, 0, STACKS + (4 + k) * STACK_STEP, 0x10000, -1, 1u << k);
    sched::resume(t);
  }
}

#define E(n) {#n, n}
static const Entry list[] = {
  E(OSCreateThread), E(OSResumeThread), E(OSExitThread), E(OSJoinThread), E(OSDetachThread), E(OSIsThreadTerminated), E(OSGetCurrentThread), E(OSGetDefaultThread),
  E(OSGetThreadPriority), E(OSSetThreadPriority), E(OSGetThreadAffinity), E(OSSetThreadAffinity), E(OSSetThreadName), E(OSGetThreadSpecific), E(OSSetThreadSpecific),
  E(OSYieldThread), E(OSSleepTicks), E(OSGetCoreId), E(OSGetCoreCount), E(OSDisableInterrupts), E(OSRestoreInterrupts), E(__gh_set_errno),
  E(OSInitMutex), E(OSLockMutex), E(OSTryLockMutex), E(OSUnlockMutex), E(OSFastMutex_Init), {"OSFastMutex_Lock", OSLockMutex}, {"OSFastMutex_Unlock", OSUnlockMutex},
  E(OSInitCond), E(OSWaitCond), E(OSSignalCond), E(OSInitEvent), E(OSInitEventEx), E(OSSignalEvent), E(OSSignalEventAll), E(OSResetEvent), E(OSWaitEvent), E(OSWaitEventWithTimeout),
  E(OSInitSemaphore), E(OSWaitSemaphore), E(OSSignalSemaphore), E(OSInitMessageQueue), E(OSSendMessage), E(OSReceiveMessage), E(OSInitThreadQueue),
  E(OSInitSpinLock), E(OSAcquireSpinLock), E(OSReleaseSpinLock), E(__ghs_flock_ptr), E(__ghs_flock_file), E(__ghs_funlock_file), E(__ghs_flock_destroy), E(__ghsLock), E(__ghsUnlock), E(__ghs_mtx_init), E(__ghs_mtx_dst), E(__ghs_mtx_lock), E(__ghs_mtx_unlock),
  E(OSGetAtomic64), E(OSSetAtomic64), E(OSAddAtomic64), E(OSGetTime), E(OSGetSystemTime), E(OSGetTick), E(OSTicksToCalendarTime), E(OSCalendarTimeToTicks),
  E(OSCreateAlarm), E(OSCreateAlarmEx), E(OSSetAlarm), E(OSSetPeriodicAlarm), E(OSCancelAlarm), E(OSCancelAlarms), E(OSSetAlarmUserData), E(OSGetAlarmUserData)};
const Module threads_module = {"coreinit", list, sizeof list / sizeof *list};
}  // namespace os
