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
  .fimport_snd_core 0x03708000 : { KEEP(*(.fimport_snd_core)) }
  .fimport_snd_user 0x03710000 : { KEEP(*(.fimport_snd_user)) }
  .fimport_zlib125 0x03718000 : { KEEP(*(.fimport_zlib125)) }
  .fimport_nn_act 0x03720000 : { KEEP(*(.fimport_nn_act)) }
  .fimport_nn_ac 0x03728000 : { KEEP(*(.fimport_nn_ac)) }
  .fimport_nn_acp 0x03730000 : { KEEP(*(.fimport_nn_acp)) }
  .fimport_nn_aoc 0x03738000 : { KEEP(*(.fimport_nn_aoc)) }
  .fimport_nn_boss 0x03740000 : { KEEP(*(.fimport_nn_boss)) }
  .fimport_nn_fp 0x03748000 : { KEEP(*(.fimport_nn_fp)) }
  .fimport_nn_ndm 0x03750000 : { KEEP(*(.fimport_nn_ndm)) }
  .fimport_nn_nfp 0x03758000 : { KEEP(*(.fimport_nn_nfp)) }
  .fimport_nn_olv2 0x03760000 : { KEEP(*(.fimport_nn_olv2)) }
  .fimport_nn_temp 0x03768000 : { KEEP(*(.fimport_nn_temp)) }
  .fimport_nn_uds 0x03770000 : { KEEP(*(.fimport_nn_uds)) }
  .fimport_nsysnet 0x03778000 : { KEEP(*(.fimport_nsysnet)) }
  .fimport_nlibcurl 0x03780000 : { KEEP(*(.fimport_nlibcurl)) }
  .fimport_h264 0x03788000 : { KEEP(*(.fimport_h264)) }
  .fimport_mic 0x03790000 : { KEEP(*(.fimport_mic)) }
  .fimport_dmae 0x03798000 : { KEEP(*(.fimport_dmae)) }
  .fimport_sysapp 0x037A0000 : { KEEP(*(.fimport_sysapp)) }
  . = 0x10000000; .rodata : { *(.rodata .rodata.*) } .data : { *(.data .data.* .sdata .sdata2) } .bss : { *(.bss .bss.* .sbss COMMON) }
  .dimport_testlib 0x11000000 : { KEEP(*(.dimport_testlib)) }
  .dimport_coreinit 0x11100000 : { KEEP(*(.dimport_coreinit)) }
  /DISCARD/ : { *(.eh_frame*) *(.comment) *(.gnu.attributes) *(.note*) }
}
