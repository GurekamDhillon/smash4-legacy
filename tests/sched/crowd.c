/* More threads for the tiny game, on all three cores: they keep locks while they sleep, so the others have to wait for
   them, also more important ones. Only tests/sched/order.py adds them.   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8;
extern void make_thread(u32 *h, void (*fn)(u32), u32 arg, void *stack_top, int priority, u32 affinity);
extern void sleep_ticks(u32 n); extern u32 my_core(void);
extern void lock(void *m); extern void unlock(void *m); extern void init_lock(void *m);
extern void entry(void);

static u32 gate[2][11], held[2], h_crowd[4][256];
static u8 s_crowd[4][8192];

static void crowd(u32 id) {
  u32 v = id * 7919 + 1;
  for (;;) {
    u32 which;
    v = v * 1664525u + 1013904223u;
    which = v >> 9 & 1;
    lock(gate[which]);
    held[which] = held[which] * 33 + id * 5 + my_core();
    sleep_ticks(2000 + (v >> 12 & 8191));
    if (v & 0x100) { lock(gate[which]); held[which] ^= v; unlock(gate[which]); }      /* once more by the same thread */
    unlock(gate[which]);
    sleep_ticks(1000 + (v >> 20 & 4095));
  }
}
void crowd_entry(void) {
  u32 i;
  entry();
  init_lock(gate[0]); init_lock(gate[1]);
  for (i = 0; i < 4; ++i) make_thread(h_crowd[i], crowd, i, s_crowd[i] + sizeof s_crowd[i], 6 + (int)i * 7, i == 3 ? 7 : 1u << i);
}
