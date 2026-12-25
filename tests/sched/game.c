/* A tiny game with the threads a real one has, for the Wii U's processor. Everything it computes depends on
   the order threads run in: shared sums of floats, an unprotected counter, a queue any worker may empty.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned long long u64;
extern void make_thread(u32 *h, void (*fn)(u32), u32 arg, void *stack_top, int priority, u32 affinity);
extern int join_thread(u32 *h); extern void end_thread(u32 v);
extern void wait_frame(void); extern void sleep_ticks(u32 n); extern u32 my_core(void);
extern void lock(void *m); extern void unlock(void *m); extern void init_lock(void *m);
extern void init_queue(void *q, void *buf, int n); extern void send(void *q, u32 a, u32 b); extern u32 receive(void *q, u32 *b);
extern void init_sem(void *s, int n); extern void sem_wait(void *s); extern void sem_signal(void *s);
extern void init_event(void *e, int automatic); extern void signal(void *e); extern int wait_event(void *e, u32 ticks);
extern void init_cond(void *c); extern void cond_wait(void *c, void *m); extern void cond_signal(void *c);
extern u32 lock_add(u32 *p, u32 n);

volatile u32 pads[2];                       /* the test writes the controllers here each frame */
volatile u32 frame_done;
static struct Fighter { float x, y, vx, vy, percent; u32 state, timer; } fighter[2];
static struct Particle { float x, y, z, life; } particles[3000];
static u32 total_lock[11], jobs[15], job_buf[16 * 8], done_sem[8], start_event[9], ready_cond[7], cond_lock[11];
static float total; static double energy; static u32 racy, spins, ready_count, generation, log_at, log_buf[256], mixed;
static float samples[256];
static u32 h_main[256], h_work[3][256], h_audio[256], h_spin[2][256], h_loader[256], h_short[256];
static u8 s_main[16384], s_work[3][16384], s_audio[16384], s_spin[2][8192], s_loader[16384], s_short[8192];
static u32 seed = 12345, flag;
static u32 rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 7; }
static void note(u32 v) { log_buf[log_at++ & 255] = v; }

static void worker(u32 id) {
  for (;;) {
    u32 from, i, count = receive(jobs, &from);
    float sum = 0;
    for (i = from; i < from + count; ++i) {
      struct Particle *p = &particles[i];
      p->x += p->z * 0.13f; p->y = p->y * 0.995f - p->x * 0.01f; p->z = p->z * 0.999f + p->y * 0.002f; p->life -= 0.01f;
      if (p->life < 0) { p->x = fighter[i & 1].x; p->y = fighter[i & 1].y; p->z = (float)(int)(i % 17) * 0.1f - 0.8f; p->life = 1.0f + (i % 50) * 0.03f; }
      sum += p->x * p->y;
    }
    racy = racy * 31 + count + my_core();             /* no lock, on purpose */
    lock(total_lock); total += sum; energy = energy * 0.999 + sum * (id + 1); unlock(total_lock);
    note(id << 24 | from);
    sem_signal(done_sem);
  }
}
static void audio(u32 unused) {
  float phase = 0;
  for (;;) {
    int i;
    for (i = 0; i < 256; ++i) { phase += 0.031f + fighter[0].percent * 0.0001f; if (phase > 1) phase -= 2; samples[i] = samples[i] * 0.5f + phase; }
    lock(total_lock); total += samples[7]; mixed++; unlock(total_lock);
    sleep_ticks(186468);                              /* 3 milliseconds */
  }
}
static void spinner(u32 id) {                         /* two cores pass a flag back and forth without the system */
  for (;;) {
    while (*(volatile u32 *)&flag != id) ++spins;
    lock_add(&generation, id + 1);
    *(volatile u32 *)&flag = id ^ 1;
    if ((generation & 63) == 0) sleep_ticks(20000 + id * 777);
  }
}
static void short_life(u32 n) { u32 i, v = n; for (i = 0; i < 3000 + n % 5000; ++i) v = v * 33 + i; note(v); end_thread(v); }
static void loader(u32 unused) {
  u32 n = 0;
  for (;;) {
    lock(cond_lock); while (ready_count == 0) cond_wait(ready_cond, cond_lock); --ready_count; unlock(cond_lock);
    make_thread(h_short, short_life, ++n * 977, s_short + sizeof s_short, 18, 7);
    if (n & 1) sleep_ticks(50000);
    note(join_thread(h_short));
  }
}
static void fight(void) {
  int i;
  for (i = 0; i < 2; ++i) {
    struct Fighter *f = &fighter[i], *o = &fighter[!i]; u32 p = pads[i];
    float stick = (float)(int)((p & 255) - 128) / 80.0f, d;
    f->vx = f->vx * 0.92f + stick * 0.11f;
    if (p & 0x100 && f->y <= 0) f->vy = 2.4f;
    f->vy -= 0.09f; f->x += f->vx; f->y += f->vy; if (f->y < 0) { f->y = 0; f->vy = 0; }
    d = f->x - o->x; if (d < 0) d = -d;
    if (p & 0x200 && f->timer == 0 && d < 5) { o->percent += 3.5f + (rnd() & 7) * 0.25f; o->vx += (o->x > f->x ? 1 : -1) * (0.4f + o->percent * 0.012f); o->vy = 1.1f; f->timer = 14; }
    if (f->timer) --f->timer;
    if (f->x > 60 || f->x < -60 || o->percent > 300) { f->x = i ? 8 : -8; f->vx = 0; f->percent = 0; f->state++; }
  }
}
static void game_main(u32 unused) {
  u32 frame = 0, i;
  for (;;) {
    wait_frame(); ++frame;
    fight();
    for (i = 0; i < 12; ++i) send(jobs, 100 + (rnd() % 150), i * 250);
    for (i = 0; i < 12; ++i) sem_wait(done_sem);
    if (frame % 37 == 5) { lock(cond_lock); ++ready_count; cond_signal(ready_cond); unlock(cond_lock); }
    if (frame % 11 == 0) signal(start_event);
    if (frame % 7 == 0 && !wait_event(start_event, 30000)) note(frame);
    frame_done = frame;
  }
}
void entry(void) {
  u32 i;
  for (i = 0; i < 3000; ++i) { particles[i].life = (float)(rnd() % 100) * 0.02f; particles[i].x = (float)(int)(i % 91) - 45; particles[i].z = (float)(rnd() % 20) * 0.1f - 1; }
  fighter[0].x = -8; fighter[1].x = 8;
  init_lock(total_lock); init_lock(cond_lock); init_queue(jobs, job_buf, 8); init_sem(done_sem, 0); init_event(start_event, 1); init_cond(ready_cond);
  make_thread(h_main, game_main, 0, s_main + sizeof s_main, 16, 2);
  for (i = 0; i < 3; ++i) make_thread(h_work[i], worker, i, s_work[i] + sizeof s_work[i], 17, i == 2 ? 7 : 1u << (i * 2));
  make_thread(h_audio, audio, 0, s_audio + sizeof s_audio, 2, 1);
  for (i = 0; i < 2; ++i) make_thread(h_spin[i], spinner, i, s_spin[i] + sizeof s_spin[i], 28, i ? 4 : 1);
  make_thread(h_loader, loader, 0, s_loader + sizeof s_loader, 20, 6);
}
