SECTIONS {
  . = 0x02000000; .text : { *(.text .text.*) }
  .fimport_testlib 0x03000000 : { KEEP(*(.fimport_testlib)) }
  .fimport_coreinit 0x03100000 : { KEEP(*(.fimport_coreinit)) }
  .fimport_nn_save 0x03200000 : { KEEP(*(.fimport_nn_save)) }
  .fimport_gx2 0x03300000 : { KEEP(*(.fimport_gx2)) }
  .fimport_vpad 0x03400000 : { KEEP(*(.fimport_vpad)) }
  .fimport_padscore 0x03500000 : { KEEP(*(.fimport_padscore)) }
  .fimport_nn_hpad 0x03600000 : { KEEP(*(.fimport_nn_hpad)) }
  .fimport_proc_ui 0x03700000 : { KEEP(*(.fimport_proc_ui)) }
  . = 0x10000000; .rodata : { *(.rodata .rodata.*) } .data : { *(.data .data.* .sdata .sdata2) } .bss : { *(.bss .bss.* .sbss COMMON) }
  .dimport_testlib 0x11000000 : { KEEP(*(.dimport_testlib)) }
  .dimport_coreinit 0x11100000 : { KEEP(*(.dimport_coreinit)) }
  /DISCARD/ : { *(.eh_frame*) *(.comment) *(.gnu.attributes) *(.note*) }
}
