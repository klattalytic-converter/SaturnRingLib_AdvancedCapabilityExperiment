OUTPUT_FORMAT("elf32-m68k")
OUTPUT_ARCH(m68k)
ENTRY(_start)

MEMORY
{
    /* 0x400 must match AVR_68K_LOAD_ADDR, the reset PC that avr_init.c writes. */
    SRAM (rwx) : ORIGIN = 0x00000400, LENGTH = 0x00000200
}

SECTIONS
{
    .text : {
        *(.text.startup)
        *(.text .text.*)
        . = ALIGN(4);
    } > SRAM

    .rodata : {
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > SRAM

    .data : {
        *(.data .data.*)
        . = ALIGN(4);
    } > SRAM

    .bss (NOLOAD) : {
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
    } > SRAM
}
