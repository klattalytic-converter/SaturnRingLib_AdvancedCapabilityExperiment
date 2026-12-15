#ifndef LIBAVR_AVR_SHARED_H
#define LIBAVR_AVR_SHARED_H

// Constants shared by the SH-2 library and the 68K program (68k/avr_68k.c).
// The 68K program does not depend on AVR_RING_RBL: the SH-2 writes the ring
// parameters into the shared block before it starts the 68K.

// Size of one ring buffer. libavr uses two identical rings (main and parking),
// so it takes twice this much sound RAM.
// 0 = 8k words (16 KB), 1 = 16k words (32 KB), 2 = 32k words (64 KB), 3 = 64k words (128 KB)
// Set it with AVR_RING_RBL = n in the project makefile (module.mk passes it to every source).
#ifndef AVR_RING_RBL
#define AVR_RING_RBL  2
#endif
#if AVR_RING_RBL < 0 || AVR_RING_RBL > 3
#error "AVR_RING_RBL must be 0..3"
#endif

#define AVR_RING_WORDS  (8192 << AVR_RING_RBL)
#define AVR_RING_MASK   (AVR_RING_WORDS - 1)

// Main ring at RING_WORDS and parking ring at 2 * RING_WORDS, in words. The 68K code, vectors,
// shared block and stack lie below the main ring, so DSP writes cannot reach them.
#define AVR_RING_WORD_BASE   AVR_RING_WORDS
#define AVR_PARK_WORD_BASE   (2 * AVR_RING_WORDS)

// Shared block in sound RAM (byte offsets, same value in the 68K address space)
#define AVR_SRAM_DEC_COUNTER       0x600
#define AVR_SRAM_DEC_SYNCED        0x602
#define AVR_SRAM_AUTOPARK_TARGET   0x604
#define AVR_SRAM_AUTOPARK_DONE     0x606
#define AVR_SRAM_68K_PROGRESS      0x608
#define AVR_SRAM_FAULT_ADDR_HI     0x60A
#define AVR_SRAM_FAULT_ADDR_LO     0x60C
#define AVR_SRAM_FAULT_PC_HI       0x60E
#define AVR_SRAM_FAULT_PC_LO       0x610
#define AVR_SRAM_FAULT_SR          0x612
#define AVR_SRAM_RING_BASE         0x614
#define AVR_SRAM_RING_MASK         0x618
#define AVR_SRAM_RBC_PARKING       0x61A

#define AVR_68K_LOAD_ADDR     0x400
#define AVR_68K_STACK_TOP     0x1000

#define AVR_68K_PROGRESS_RUNNING  0xA000
#define AVR_68K_PROGRESS_BUSERR   0xDE02
#define AVR_68K_PROGRESS_FAULT    0xDE04

// TACTL 3 is a Timer A prescale of /8, so DEC ticks every AVR_DEC_TIMER_N samples.
// Unpark is assumed to take at most AVR_UNPARK_LATENCY samples.
#define AVR_DEC_TIMER_TACTL   3
#define AVR_DEC_TIMER_N       (1 << AVR_DEC_TIMER_TACTL)
#define AVR_UNPARK_LATENCY    2
#define AVR_HEAD_START        4

// RBL in bits 8-7, RBP in bits 6-0 in 4K-word units. Parking points RBP at the parking ring.
#define AVR_RBC_VAL(rbl, rbp_wordaddr) \
    (((rbl) << 7) | ((rbp_wordaddr) >> 12))

#define AVR_RBC_MAIN     AVR_RBC_VAL(AVR_RING_RBL, AVR_RING_WORD_BASE)
#define AVR_RBC_PARKING  AVR_RBC_VAL(AVR_RING_RBL, AVR_PARK_WORD_BASE)

#endif
