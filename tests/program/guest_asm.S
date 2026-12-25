# The shapes a C compiler for Linux does not make but the Wii U's does. SPDX-License-Identifier: GPL-3.0-or-later
  .text
  .macro FN name
  .globl \name
  .type \name, @function
\name:
  .endm
  .macro END name
  .size \name, . - \name
  .endm

FN table_switch
  cmplwi 3, 4
  bgt 9f
  slwi 5, 3, 2
  lis 6, 1f@ha
  addi 6, 6, 1f@l
  add 5, 5, 6
  mtctr 5
  bctr
1: b 2f
  b 3f
  b 4f
  b 2f
  b 5f
2: addi 3, 4, 11
  blr
3: mulli 3, 4, -3
  blr
4: neg 3, 4
  blr
5: xori 3, 4, 0xFFFF
  blr
9: li 3, -1
  blr
END table_switch

FN falls_through
  mulli 3, 3, 10
END falls_through
FN falls_target
  addi 3, 3, 3
  blr
END falls_target

FN has_middle
  li 3, 1000
  .globl middle_entry
middle_entry:
  slwi 3, 3, 1
  cmpwi 3, 14
  bne 1f
  addi 3, 3, 1
1: blr
END has_middle

FN count_bits
  li 4, 32
  mtctr 4
  li 5, 0
  li 6, 0
  li 8, 0
  mtxer 8
1: rlwinm. 7, 3, 0, 31, 31
  srwi 3, 3, 1
  add 5, 5, 7
  addc 6, 6, 7
  adde 6, 6, 5
  addo. 8, 8, 6
  cmpwi cr1, 3, 0
  bdnzf 6, 1b
  mfcr 9
  rlwinm 9, 9, 0, 0, 7     # the other fields hold whatever ran before
  mfxer 10
  rlwinm 10, 10, 4, 28, 31
  xor 3, 5, 9
  add 3, 3, 6
  add 3, 3, 10
  add 3, 3, 8
  blr
END count_bits

FN lock_add
1: lwarx 5, 0, 3
  add 5, 5, 4
  stwcx. 5, 0, 3
  bne- 1b
  mr 3, 5
  blr
END lock_add

FN sum_strings
  stwu 1, -96(1)
  stmw 24, 32(1)
  lswi 24, 3, 27
  stswi 24, 4, 27
  addi 4, 4, 100
  stswi 25, 4, 9
  add 3, 24, 25
  xor 3, 3, 30
  lmw 24, 32(1)
  addi 1, 1, 96
  blr
END sum_strings
FN my_setjmp
  mflr 0
  mfcr 5
  stw 1, 0(3)
  stw 0, 4(3)
  stw 5, 8(3)
  stw 2, 12(3)
  stmw 13, 16(3)
  stfd 30, 96(3)
  stfd 31, 104(3)
  li 3, 0
  blr
END my_setjmp

FN my_longjmp
  lwz 1, 0(3)
  lwz 0, 4(3)
  lwz 5, 8(3)
  lwz 2, 12(3)
  mtlr 0
  mtcr 5
  lmw 13, 16(3)
  lfd 30, 96(3)
  lfd 31, 104(3)
  mr. 3, 4
  bnelr
  li 3, 1
  blr
END my_longjmp

# One lis for two functions: the second is known only by its low half. And data in the middle of code.
FN pick
  lis 5, hidden_a@ha
  cmpwi 3, 0
  bne 1f
  addi 5, 5, hidden_a@l
  mtctr 5
  bctr
  .long 0x00012340
1: addi 5, 5, hidden_b@l
  mtctr 5
  bctr
END pick
  .balign 16
hidden_a: addi 3, 4, 100
  blr
hidden_b: addi 3, 4, 200
  blr
  .section .note.GNU-stack, "", @progbits
