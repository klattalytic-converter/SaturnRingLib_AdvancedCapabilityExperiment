// Perspective divide on the SH-2 divider. No hardware beyond the on-chip divider, shared by every engine.
#include "libavr/avr.h"
#include "avr_hw.h"

static inline int16_t avr_sat16(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

// (v * rz) >> 8 without a 64-bit product: rz = hi * 256 + lo.
static inline int16_t avr_scale(int16_t v, int32_t rz)
{
    return avr_sat16(v * (rz >> 8) + ((v * (rz & 0xFF)) >> 8));
}

#define AVR_DIVU_PAD_32 __asm__ volatile( \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop\nnop\nnop" ::: "memory")

#define AVR_DIVU_PAD_12 __asm__ volatile( \
    "nop\nnop\nnop\nnop\nnop\nnop\n" \
    "nop\nnop\nnop\nnop\nnop\nnop" ::: "memory")

void avrPerspectiveDivide(int16_t *xs, int16_t *ys, const int16_t *zs,
                          int n, int16_t focal, int16_t z_near)
{
    if (n <= 0 || !xs || !ys || !zs)
        return;
    if (z_near < 1)
        z_near = 1;

    int32_t dividend = (int32_t)focal << 8;

    int16_t z = zs[0] < z_near ? z_near : zs[0];
    SH2_DVSR = z;
    SH2_DVDNT = dividend;
    // The nops cover the 39-cycle divide. DVSR/DVDNT are not saved by interrupts, so an ISR that
    // divides in between corrupts the result.
    AVR_DIVU_PAD_32;
    int32_t prev_rz = SH2_DVDNT;

    for (int i = 1; i < n; i++) {
        z = zs[i] < z_near ? z_near : zs[i];
        SH2_DVSR = z;
        SH2_DVDNT = dividend;

        xs[i - 1] = avr_scale(xs[i - 1], prev_rz);
        ys[i - 1] = avr_scale(ys[i - 1], prev_rz);

        AVR_DIVU_PAD_12;
        prev_rz = SH2_DVDNT;
    }

    xs[n - 1] = avr_scale(xs[n - 1], prev_rz);
    ys[n - 1] = avr_scale(ys[n - 1], prev_rz);
}
