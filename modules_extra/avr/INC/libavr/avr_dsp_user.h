#ifndef LIBAVR_AVR_DSP_USER_H
#define LIBAVR_AVR_DSP_USER_H

// Caller-owned SCSP DSP program in the MPRO steps libavr leaves free. See README "Free DSP steps".

#include "libavr/avr_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AVR_DSP_TOTAL_STEPS      128
#define AVR_DSP_AVR_STEPS        104
#define AVR_DSP_FREE_STEPS       (AVR_DSP_TOTAL_STEPS - AVR_DSP_AVR_STEPS)
#define AVR_DSP_USER_COEF_FIRST  60
#define AVR_DSP_USER_COEF_COUNT  4

// First step after the AVR block; its MAC still sees libavr's last accumulator.
#define AVR_DSP_BOUNDARY_STEP(avr_first) (((avr_first) + AVR_DSP_AVR_STEPS) & (AVR_DSP_TOTAL_STEPS - 1))

// MPRO field encoders (bit layout as in the Mednafen and Yabause DSP cores).
#define AVR_DSP_TRA(v)    ((uint64_t)((v) & 0x7F) << 56)
#define AVR_DSP_TWT       ((uint64_t)1 << 55)
#define AVR_DSP_TWA(v)    ((uint64_t)((v) & 0x7F) << 48)
#define AVR_DSP_XSEL      ((uint64_t)1 << 47)
#define AVR_DSP_YSEL(v)   ((uint64_t)((v) & 0x03) << 45)
#define AVR_DSP_IRA(v)    ((uint64_t)((v) & 0x3F) << 38)
#define AVR_DSP_EWT       ((uint64_t)1 << 28)
#define AVR_DSP_EWA(v)    ((uint64_t)((v) & 0x0F) << 24)
#define AVR_DSP_ADRL      ((uint64_t)1 << 23)
#define AVR_DSP_FRCL      ((uint64_t)1 << 22)
#define AVR_DSP_SHIFT(v)  ((uint64_t)((v) & 0x03) << 20)
#define AVR_DSP_YRL       ((uint64_t)1 << 19)
#define AVR_DSP_NEGB      ((uint64_t)1 << 18)
#define AVR_DSP_ZERO      ((uint64_t)1 << 17)
#define AVR_DSP_BSEL      ((uint64_t)1 << 16)
#define AVR_DSP_COEF(v)   ((uint64_t)((v) & 0x3F) << 9)

#define AVR_DSP_YSEL_FRC      0
#define AVR_DSP_YSEL_COEF     1
#define AVR_DSP_YSEL_YREG_HI  2
#define AVR_DSP_YSEL_YREG_LO  3
#define AVR_DSP_IRA_MEMS(n)   (n)
#define AVR_DSP_IRA_MIXS(n)   (0x20 + (n))
#define AVR_DSP_IRA_EXTS(n)   (0x30 + (n))

enum {
    AVR_DSP_OK            =  0,
    AVR_DSP_ERR_PLACEMENT = -2,  // avrFirstStep odd or outside 0..AVR_DSP_FREE_STEPS
    AVR_DSP_ERR_OVERLAP   = -3,  // non-zero word inside the AVR block
    AVR_DSP_ERR_MEMORY    = -4,  // MRD, MWT or IWT set
    AVR_DSP_ERR_COEF      = -5,  // YSEL = COEF with a COEF index below AVR_DSP_USER_COEF_FIRST
    AVR_DSP_ERR_BOUNDARY  = -6,  // boundary step uses EWT/TWT/FRCL/ADRL or BSEL without ZERO
    AVR_DSP_ERR_FIELD     = -7,  // reserved bit 7/15/44/63 set, or IRA 0x32..0x3F read
    AVR_DSP_ERR_BUSY      = -8,  // avrDspConfigure called while libavr is initialized
    AVR_DSP_ERR_ENGINE    = -9   // engine 2 has no caller program yet (effect sections replace it)
};

typedef struct {
    int avrFirstStep;        // AVR block = [avrFirstStep, avrFirstStep + AVR_DSP_AVR_STEPS)
    const uint64_t *mpro;    // AVR_DSP_TOTAL_STEPS words indexed by step, or NULL
    const int16_t *coef;     // AVR_DSP_USER_COEF_COUNT values for COEF 60..63, or NULL
} AvrDspConfig;

int avrDspValidate(const AvrDspConfig *cfg, int *badStep);
int avrDspConfigure(const AvrDspConfig *cfg);
int avrDspSetUserCoef(int index, int16_t value);

#ifdef __cplusplus
}
#endif

#endif
