OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY { DDR (rwx) : ORIGIN = 0x80000000, LENGTH = 0x80000000 }
SECTIONS {
    .text : { KEEP(*(.text.init)) *(.text .text.*) } > DDR
    .rodata : { *(.rodata .rodata.* .srodata .srodata.*) } > DDR
    .llama_assets ALIGN(16) : { KEEP(*(.llama_assets)) } > DDR
    .data : {
        __global_pointer$ = . + 0x800;
        *(.data .data.* .sdata .sdata.*)
    } > DDR
    .bss ALIGN(16) (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* .sbss .sbss.*) *(COMMON)
        . = ALIGN(16);
        __bss_end = .;
    } > DDR
    .stack (NOLOAD) : { . += 0x10000; _stack_top = .; } > DDR
    __app_ram_end = .;
    ASSERT(__app_ram_end <= 0x100000000, "llama2 exceeds board DDR")
}
