    .section .rodata, "a"
    .balign 4
    .global __avr_68k_bin_start
    .global __avr_68k_bin_end
__avr_68k_bin_start:
    /* Prebuilt 68K blob (SRL has no m68k compiler); avr_init.c copies it into sound RAM. */
    .incbin "bin/avr_68k.bin"
__avr_68k_bin_end:
