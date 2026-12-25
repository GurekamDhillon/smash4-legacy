/* A program for the Wii U's processor that uses what games use: switches, function pointers, recursion,
   structs, 64-bit math, floats, sorting, memory of every size. It is compiled for PowerPC and run twice:
   in an emulator (qemu) and through our recompiler. Both must print the same.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef int s32; typedef long long s64;
#ifdef GUEST
extern void put(u32 v);                       /* an imported function, like the console's own */
extern u32 shared_value;                      /* an imported variable */
extern void start_value(void);
#else
#include <stdio.h>
static void put(u32 v) { printf("%08X\n", v); }
static u32 shared_value = 0x1234;
#endif
static void put64(u64 v) { put((u32)(v >> 32)); put((u32)v); }
static void putd(double d) { union { double d; u64 u; } x; x.d = d; put64(x.u); }
static void putf(float f) { union { float f; u32 u; } x; x.f = f; put(x.u); }

static u32 seed = 1;
static u32 rnd(void) { seed = seed * 1103515245u + 12345u; return seed >> 8; }

extern u32 table_switch(u32 which, u32 x);    /* asm: lis/addi, mtctr, bctr into a row of `b` */
extern u32 falls_through(u32 x);              /* asm: no return, runs on into the next function */
extern u32 falls_target(u32 x);
extern u32 middle_entry(u32 x);               /* asm: starts inside another function */
extern u32 count_bits(u32 x);                 /* asm: bdnz loop with a condition, record and overflow forms */
extern u32 lock_add(u32 *p, u32 n);           /* asm: lwarx, stwcx. */
extern u32 sum_strings(void *a, void *b);     /* asm: lswi, stswi, lmw, stmw */

extern u32 pick(u32 which, u32 x);
extern int my_setjmp(u32 *) __attribute__((returns_twice)); extern void my_longjmp(u32 *, int) __attribute__((noreturn));
static u32 jump_buf[40], outer_buf[40];
static void deep(u32 n, double x) { volatile u32 here = n; if (!n) my_longjmp(jump_buf, 7); deep(n - 1, x * 1.5); put(here); }
static u32 jump_out;
static u32 again(u32 n) {                     /* each level has its own setjmp; the jump must reach the right one */
  u32 buf[40]; volatile u32 seen = 0; volatile double d = n * 1.25; int v = my_setjmp(buf);
  if (v == 0) { if (n == 0) { if (jump_out) my_longjmp(outer_buf, 3); return 1; } seen = again(n - 1); if (n & 1) my_longjmp(buf, (int)n + 10); }
  return seen * 3 + (u32)v + (u32)(d * 4);
}
static void jumps(void) {
  volatile u32 count = 0; volatile float f = 2.5f; int v = my_setjmp(jump_buf);
  put((u32)v); putf(f); f = f * 2;
  if (++count < 4) deep(count * 3, 1.0);
  put(count);
  put(again(6)); jump_out = 1;
  if (my_setjmp(outer_buf) == 0) put(again(5)); else put(0xABC);
  { u32 buf[40]; volatile int k = my_setjmp(buf); put((u32)k); if (k < 5) my_longjmp(buf, k + 1); }
  put(pick(0, 1)); put(pick(1, 1));
}
static u32 c_switch(u32 k, u32 x) {
  switch (k) { case 0: return x + 1; case 1: return x * 3; case 2: return x ^ 0x55; case 3: return x >> 3; case 4: return x << 2;
    case 5: return ~x; case 6: return x % 7; case 7: return x / 9; case 9: return x | 0x100; case 11: return x - 5; default: return 0xDEAD; }
}
static u32 op_add(u32 a, u32 b) { return a + b; }
static u32 op_sub(u32 a, u32 b) { return a - b; }
static u32 op_mix(u32 a, u32 b) { return (a << 5 | a >> 27) ^ b; }
static u32 (*const ops[])(u32, u32) = {op_add, op_sub, op_mix};
struct Fighter { u8 id; s32 frame; float x, y; double damage; u16 flags; signed char side; short speed; u64 mask; };
static struct Fighter roster[16];
static u32 fib(u32 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static void sort(s32 *v, s32 lo, s32 hi) {
  s32 i = lo, j = hi, p = v[(lo + hi) / 2];
  while (i <= j) { while (v[i] < p) ++i; while (v[j] > p) --j; if (i <= j) { s32 t = v[i]; v[i++] = v[j]; v[j--] = t; } }
  if (lo < j) sort(v, lo, j);
  if (i < hi) sort(v, i, hi);
}
static u32 crc(const u8 *p, u32 n) { u32 c = ~0u, k; while (n--) { c ^= *p++; for (k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); } return ~c; }
static float move(float x, float speed, float friction) { x += speed; return x > 0 ? x - friction : x + friction; }
static double root(double v) { double r = v; int i; for (i = 0; i < 40; ++i) r = 0.5 * (r + v / r); return r; }
static u32 sum_va(int n, ...) { __builtin_va_list a; u32 s = 0; __builtin_va_start(a, n); while (n--) s = s * 31 + __builtin_va_arg(a, u32); __builtin_va_end(a); return s; }

static s32 numbers[500]; static u8 bytes[3000]; static float matrix[3][4][4]; static u32 lock = 10;

static void work(void) {
  u32 i, j, k;
  for (i = 0; i < 14; ++i) put(c_switch(i, 1000 + i * 77));
  for (i = 0; i < 6; ++i) put(table_switch(i, 100 + i));
  put(falls_through(5)); put(falls_target(5)); put(middle_entry(7));
  for (i = 0; i < 5; ++i) put(count_bits(rnd()));
  put(lock_add(&lock, 5)); put(lock_add(&lock, 0xFFFFFFF0u)); put(lock);
  for (i = 0, k = 7; i < 300; ++i) k = ops[rnd() % 3](k, rnd());
  put(k); put(fib(17));
  for (i = 0; i < 500; ++i) numbers[i] = (s32)(rnd() * 77 - 900000000u);
  sort(numbers, 0, 499);
  for (i = 0; i < 500; i += 50) put(numbers[i]);
  for (i = 0; i < 3000; ++i) bytes[i] = (u8)rnd();
  put(crc(bytes, 3000)); put(sum_strings(bytes, bytes + 1000)); put(crc(bytes, 3000));
  { u64 a = 0x123456789ABCDEFull, b = 987654321987ull; s64 c = -5000000000000ll;
    for (i = 0; i < 20; ++i) { a = a * 6364136223846793005ull + b; b ^= a >> 13; c = c / 3 + (s64)(a % 1000003); }
    put64(a); put64(b); put64((u64)c); put64(a / b); put64((u64)(c % 977)); }
  for (i = 0; i < 16; ++i) { struct Fighter *f = &roster[i]; f->id = i; f->frame = -(s32)i * 7; f->x = i * 1.37f; f->y = -2.5f; f->damage = i * 13.3; f->flags = i * 4099; f->side = i & 1 ? -1 : 1; f->speed = -100 * i; f->mask = 1ull << (i * 4); }
  for (j = 0; j < 600; ++j) for (i = 0; i < 16; ++i) {
    struct Fighter *f = &roster[i];
    f->x = move(f->x, f->side * 0.93f + f->speed * 0.001f, 0.08f); f->y = f->y * 0.991f - 0.23f; f->damage = f->damage * 1.0001 + f->x / 3.0;
    f->frame += f->side; f->flags += f->id; if (f->x > 90.0f || f->x < -90.0f) f->side = -f->side; f->mask = f->mask << 3 | f->mask >> 61; }
  for (i = 0; i < 16; ++i) { struct Fighter *f = &roster[i]; putf(f->x); putf(f->y); putd(f->damage); put(f->frame); put(f->flags); put64(f->mask); }
  for (k = 0; k < 2; ++k) for (i = 0; i < 4; ++i) for (j = 0; j < 4; ++j) matrix[k][i][j] = (float)(s32)(rnd() % 200 - 100) / 37.0f;
  for (i = 0; i < 4; ++i) for (j = 0; j < 4; ++j) { float s = 0; for (k = 0; k < 4; ++k) s += matrix[0][i][k] * matrix[1][k][j]; matrix[2][i][j] = s; putf(s); }
  putd(root(2.0)); putd(root(1e-9)); put((u32)(s32)-1234.9); put((u32)(s32)3e30f); putd((double)0xFFFFFFFFu); putf((float)123456789); putd((double)-77);
  jumps(); put(sum_va(9, 1, 2, 3, 4, 5, 6, 7, 8, 9)); put(shared_value);
}
#ifdef GUEST
void entry(void) { work(); }
#else
int main(void) { work(); return 0; }
#endif
