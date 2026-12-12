OUTPUT_ARCH(riscv)
ENTRY(_start)
SECTIONS
{
  . = DEFINED(__ddr_base) ? __ddr_base : 0x80000000;
  .text : { KEEP(*(.text.init)) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) *(.srodata .srodata.*) }
  .data : { *(.data .data.*) *(.sdata .sdata.*) }
  __global_pointer$ = . + 0x800;
  . = ALIGN(16);
  __bss_start = .;
  .bss (NOLOAD) : { *(.bss .bss.*) *(.sbss .sbss.*) *(COMMON) }
  . = ALIGN(16);
  __bss_end = .;
  .boot_stack (NOLOAD) : { . += 0x2000; }
  _stack_top = .;
  __app_ram_end = .;
  /DISCARD/ : { *(.eh_frame*) *(.comment) }
}
