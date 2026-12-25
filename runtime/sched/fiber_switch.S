/* void s4_fiber_switch(void** save_sp, void* load_sp)
   Stores everything the calling convention asks a function to keep on the current stack, then continues on
   the other one. The rounding mode is kept too. SPDX-License-Identifier: GPL-3.0-or-later */
#if defined(__APPLE__)
#define NAME _s4_fiber_switch
#else
#define NAME s4_fiber_switch
#endif
.text
.globl NAME
.p2align 4
#if defined(__x86_64__) && defined(_WIN32)
NAME:
  pushq %rbp
  pushq %rbx
  pushq %rdi
  pushq %rsi
  pushq %r12
  pushq %r13
  pushq %r14
  pushq %r15
  pushq %gs:0x08          /* Windows checks these stack limits */
  pushq %gs:0x10
  pushq %gs:0x1478
  subq $176, %rsp
  movups %xmm6, 0(%rsp)
  movups %xmm7, 16(%rsp)
  movups %xmm8, 32(%rsp)
  movups %xmm9, 48(%rsp)
  movups %xmm10, 64(%rsp)
  movups %xmm11, 80(%rsp)
  movups %xmm12, 96(%rsp)
  movups %xmm13, 112(%rsp)
  movups %xmm14, 128(%rsp)
  movups %xmm15, 144(%rsp)
  stmxcsr 160(%rsp)
  fnstcw 164(%rsp)
  movq %rsp, (%rcx)
  movq %rdx, %rsp
  movups 0(%rsp), %xmm6
  movups 16(%rsp), %xmm7
  movups 32(%rsp), %xmm8
  movups 48(%rsp), %xmm9
  movups 64(%rsp), %xmm10
  movups 80(%rsp), %xmm11
  movups 96(%rsp), %xmm12
  movups 112(%rsp), %xmm13
  movups 128(%rsp), %xmm14
  movups 144(%rsp), %xmm15
  ldmxcsr 160(%rsp)
  fldcw 164(%rsp)
  addq $176, %rsp
  popq %gs:0x1478
  popq %gs:0x10
  popq %gs:0x08
  popq %r15
  popq %r14
  popq %r13
  popq %r12
  popq %rsi
  popq %rdi
  popq %rbx
  popq %rbp
  ret
#elif defined(__x86_64__)
NAME:
  pushq %rbp
  pushq %rbx
  pushq %r12
  pushq %r13
  pushq %r14
  pushq %r15
  subq $8, %rsp
  stmxcsr (%rsp)
  fnstcw 4(%rsp)
  movq %rsp, (%rdi)
  movq %rsi, %rsp
  ldmxcsr (%rsp)
  fldcw 4(%rsp)
  addq $8, %rsp
  popq %r15
  popq %r14
  popq %r13
  popq %r12
  popq %rbx
  popq %rbp
  ret
#elif defined(__aarch64__)
NAME:
  sub sp, sp, #176
  stp x19, x20, [sp, #0]
  stp x21, x22, [sp, #16]
  stp x23, x24, [sp, #32]
  stp x25, x26, [sp, #48]
  stp x27, x28, [sp, #64]
  stp x29, x30, [sp, #80]
  stp d8, d9, [sp, #96]
  stp d10, d11, [sp, #112]
  stp d12, d13, [sp, #128]
  stp d14, d15, [sp, #144]
  mrs x9, fpcr
  str x9, [sp, #160]
  mov x9, sp
  str x9, [x0]
  mov sp, x1
  ldp x19, x20, [sp, #0]
  ldp x21, x22, [sp, #16]
  ldp x23, x24, [sp, #32]
  ldp x25, x26, [sp, #48]
  ldp x27, x28, [sp, #64]
  ldp x29, x30, [sp, #80]
  ldp d8, d9, [sp, #96]
  ldp d10, d11, [sp, #112]
  ldp d12, d13, [sp, #128]
  ldp d14, d15, [sp, #144]
  ldr x9, [sp, #160]
  msr fpcr, x9
  add sp, sp, #176
  ret
#else
#error "No fiber switch for this processor yet"
#endif
#if defined(__linux__)
.section .note.GNU-stack, "", %progbits
#endif
