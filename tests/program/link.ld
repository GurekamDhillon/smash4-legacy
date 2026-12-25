SECTIONS {
  . = 0x02000000; .text : { *(.text .text.*) }
  .fimport_testlib 0x03000000 : { KEEP(*(.fimport_testlib)) }
  . = 0x10000000; .rodata : { *(.rodata .rodata.*) } .data : { *(.data .data.* .sdata .sdata2) } .bss : { *(.bss .bss.* .sbss COMMON) }
  .dimport_testlib 0x11000000 : { KEEP(*(.dimport_testlib)) }
  /DISCARD/ : { *(.eh_frame*) *(.comment) *(.gnu.attributes) *(.note*) }
}
