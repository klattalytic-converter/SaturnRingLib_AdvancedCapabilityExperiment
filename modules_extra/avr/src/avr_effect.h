#ifndef LIBAVR_EFFECT_H
#define LIBAVR_EFFECT_H

// Effect sections and the composer. An effect is a finished SCSP DSP program (for example a SEGA .EXB image) with
// the resources it uses. The composer places it next to the geometry program: steps above it, COEF, MADRS and MEMS
// numbers moved above the geometry's, ring parameters kept. TEMP, EFREG, MIXS and EXTS are not moved: the geometry
// uses none of them, so an effect keeps its own numbers.
//
// No hardware access, so the host test links it.

#include "avr_geo2.h"

#define AVR_EXB_BYTES        1344
#define AVR_EXB_HEADER_BYTES 64

typedef struct {
    uint64_t mpro[DSP_TOTAL_STEPS];
    int16_t coef[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];
    int steps;           // last used step + 1
    int coefUsed;        // highest COEF index referenced + 1
    int madrsUsed;       // highest MADRS index referenced + 1
    int memsUsed;        // highest MEMS index referenced + 1
    int memOps;          // MRD + MWT steps
    int rbl;             // ring size code 0..3 (8K << rbl words), -1 if the program has no ring operations
    int usesDec;         // 1 if a memory step is DEC-relative (TABLE = 0)
    uint16_t mixsMask;   // MIXS 0..15 read
    uint8_t extsMask;    // EXTS 0..1 read
    uint16_t efregMask;  // EFREG 0..15 written
} AvrEffect;

enum {
    AVR_FX_OK         =  0,
    AVR_FX_ERR_IMAGE  = -1,   // not a 1344-byte EXB image
    AVR_FX_ERR_STEPS  = -2,   // does not fit the steps left
    AVR_FX_ERR_COEF   = -3,
    AVR_FX_ERR_MADRS  = -4,
    AVR_FX_ERR_MEMS   = -5,
    AVR_FX_ERR_PARITY = -6,   // a memory operation on an even step
    AVR_FX_ERR_RING   = -7    // the ring does not leave room for the geometry window words
};

// Reads an EXB image (64-byte header with the ring size at byte 32, then COEF, MADRS and 128 steps, big endian)
// and measures it.
int avrEffectFromExb(AvrEffect *fx, const uint8_t *image, int size);

// Measures a program already in `fx->mpro`, `fx->coef`, `fx->madrs`.
void avrEffectAnalyze(AvrEffect *fx);

typedef struct {
    uint64_t mpro[DSP_TOTAL_STEPS];
    int16_t coef[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];     // effect entries only; the geometry's are set per batch
    int nStreams;
    int effectFirstStep, effectCoefBase, effectMadrsBase, effectMemsBase;
    int ringWords;                       // words the ring takes from the start of the window, 0 if none
    int rbl;                             // RBC ring size code to use
} AvrComposed;

// Geometry for `nStreams` streams (0..5) at step 0, then the effect (may be NULL) from the next even step after a gap.
// With nStreams = 0 there is no geometry: the effect starts at step 0 with all numbers unchanged.
int avrCompose(AvrComposed *out, int nStreams, const AvrEffect *fx);

#endif
