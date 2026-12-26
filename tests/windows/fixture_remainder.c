/* Test-only helper for the freestanding PowerPC calendar fixture. The Windows
   test linker has no target libgcc. Keep the guest's % expression unchanged.
   SPDX-License-Identifier: GPL-3.0-or-later */
typedef unsigned long long u64;

u64 __umoddi3(u64 value, u64 divisor) {
  if (divisor == 0) __builtin_trap();
  if (value < divisor) return value;
  const u64 original = divisor;
  while (divisor <= (value >> 1)) divisor <<= 1;
  for (;;) {
    if (value >= divisor) value -= divisor;
    if (divisor == original) return value;
    divisor >>= 1;
  }
}
