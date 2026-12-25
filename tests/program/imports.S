  .section .fimport_testlib, "ax", @progbits
  .globl put
  .type put, @function
put: .space 8
  .size put, 8
  .section .dimport_testlib, "aw", @progbits
  .globl shared_value
  .type shared_value, @object
shared_value: .space 8
  .size shared_value, 8
  .section .note.GNU-stack, "", @progbits
