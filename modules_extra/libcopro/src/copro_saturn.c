/*
 * libcopro's port for a real Saturn (and for emulators that run the real CD-Block firmware, such
 * as Mednafen, Ymir, Kronos or Yabause in LLE CD-Block mode).
 *
 * The CD-Block appears in the SH-2's address space as a handful of 16-bit registers:
 *
 *   0x25890008  HIRQ   flags the CD-Block sets (CMOK "command answered", DRDY "data port ready",
 *                      EHST "transfer ended", MPED "job ended", ...). The SH-2 clears a flag by
 *                      writing 0 to its bit and 1 to every other bit.
 *   0x25890018  CR1 \
 *   0x2589001C  CR2  |  four command registers: the SH-2 writes a command, the SH-1 overwrites
 *   0x25890020  CR3  |  them with its answer.
 *   0x25890024  CR4 /
 *   0x25818000  data port: each 32-bit read or write moves 4 bytes to or from the CD-Block.
 *
 * Everything is "uncached" (the 0x2... addresses bypass the SH-2's cache), so plain volatile
 * accesses are all it takes. For big transfers you can swap write_data/read_data for SCU or SH-2
 * DMA versions (see vendor/lw-sh1-demo/sh1-client.c for a DMA example); CPU copies keep this file
 * free of any SDK.
 */
#include "copro.h"

#define CD_HIRQ (*(volatile uint16_t *)0x25890008UL)
#define CD_CR(n) (*(volatile uint16_t *)(0x25890018UL + 4UL * (n)))
#define CD_DATA (*(volatile uint32_t *)0x25818000UL)

static void write_cr(void *ctx, const uint16_t cr[4])
{
        (void)ctx;
        CD_CR(0) = cr[0];
        CD_CR(1) = cr[1];
        CD_CR(2) = cr[2];
        CD_CR(3) = cr[3];  /* CR4 last: this write hands the command to the SH-1 */
}

static void read_cr(void *ctx, uint16_t cr[4])
{
        (void)ctx;
        cr[0] = CD_CR(0);
        cr[1] = CD_CR(1);
        cr[2] = CD_CR(2);
        cr[3] = CD_CR(3);
}

static uint16_t read_hirq(void *ctx)
{
        (void)ctx;
        return CD_HIRQ;
}

static void write_hirq(void *ctx, uint16_t value)
{
        (void)ctx;
        CD_HIRQ = value;
}

/* The data port moves longwords. libcopro passes whole sectors, plus zero padding in pieces that
 * are multiples of 4 bytes, so count is always a multiple of 4 here. */
static void write_data(void *ctx, const uint8_t *bytes, uint32_t count)
{
        const uint32_t *p = (const uint32_t *)bytes;
        (void)ctx;
        for (count >>= 2; count; count--)
                CD_DATA = *p++;
}

static void read_data(void *ctx, uint8_t *bytes, uint32_t count)
{
        uint32_t *p = (uint32_t *)bytes;
        (void)ctx;
        for (count >>= 2; count; count--)
                *p++ = CD_DATA;
}

/* I3-I0 are SR bits 7..4; setting all four masks every maskable interrupt on this CPU. */
#define SR_IMASK 0xF0u

static uint32_t mask_interrupts(void *ctx)
{
        uint32_t sr;
        (void)ctx;
        __asm__ volatile("stc sr,%0" : "=r"(sr) : : "memory");
        /* "t" is clobbered: ldc to SR rewrites the T bit. */
        __asm__ volatile("ldc %0,sr" : : "r"(sr | SR_IMASK) : "memory", "t");
        return sr & SR_IMASK;
}

static void restore_interrupts(void *ctx, uint32_t imask)
{
        uint32_t sr;
        (void)ctx;
        __asm__ volatile("stc sr,%0" : "=r"(sr) : : "memory");
        /* Only the I bits come from the saved value; the other SR bits, T included, keep their
         * current state. */
        __asm__ volatile("ldc %0,sr" : : "r"((sr & ~SR_IMASK) | imask) : "memory", "t");
}

static const copro_port_t saturn_port = {
        .write_cr = write_cr,
        .read_cr = read_cr,
        .read_hirq = read_hirq,
        .write_hirq = write_hirq,
        .write_data = write_data,
        .read_data = read_data,
        .idle = 0,                /* nothing to do, just poll again */
        .ctx = 0,
        .wait_polls = 0x00200000, /* about 2 M polls, a few seconds: the longest a command or module load takes */
        .lock = mask_interrupts,
        .unlock = restore_interrupts
};

const copro_port_t *copro_saturn_port(void)
{
        return &saturn_port;
}
