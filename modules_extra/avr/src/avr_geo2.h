#ifndef LIBAVR_GEO2_H
#define LIBAVR_GEO2_H

// Geometry program v2: no 68K helper and no DEC-relative addressing. Vertex data lives at absolute addresses
// (TABLE = 1) in a window that starts at RBP, and a counter word in sound RAM, read-modify-written once per
// sample, supplies the vertex index (loaded into ADRS_REG, used with ADREB). The counter saturates at index
// GEO2_PARK_INDEX, so the program parks itself: it keeps rewriting one pad word after the last vertex.
//
// Per sample, in order: MRD K (the constant word), MRD counter, IWT both into MEMS, then
//   acc = counter / 2; acc += counter / 2; ADRS_REG = acc >> 12; acc += 4096; MWT counter (clamped)
// then 20 steps per stream (same arithmetic as v1, with TABLE|ADREB on every memory step).

#include "avr_dsp_program.h"

#define GEO2_COUNTER_STEPS   10
#define GEO2_STREAM_STEPS    GEO_STREAM_STEPS
#define GEO2_MAX_STREAMS     GEO_NUM_STREAMS

// Counter word: the DSP reads it as (word << 8) and writes (acc >> 8) back, so the vertex index is word >> 4.
// The batch is done when the index reaches 2047 (word 0x7FF0 and up; the DSP ends on 0x7FFF).
#define GEO2_PARK_INDEX      2047
#define GEO2_DONE(word)      (((word) >> 4) == GEO2_PARK_INDEX)
#define GEO2_MAX_VERTS       2046
#define GEO2_START_WORD(n)   ((uint16_t)((GEO2_PARK_INDEX - (n)) * 16))

// MADRS / MEMS / COEF slots for n streams (n <= 5), so that an effect can take the slots above them:
//   MADRS: inputs 0..3n-1, outputs 3n..6n-1, then the constant word and the counter word
//   MEMS:  stream inputs 0..3n-1, then the constant and the counter
//   COEF:  12 per stream, then the two counter entries
#define GEO2_MADRS_IN(stream, comp)       ((stream) * GEO_NUM_COMPS + (comp))
#define GEO2_MADRS_OUT(n, stream, comp)   ((n) * GEO_NUM_COMPS + (stream) * GEO_NUM_COMPS + (comp))
#define GEO2_MADRS_CONST(n)               (2 * (n) * GEO_NUM_COMPS)
#define GEO2_MADRS_COUNTER(n)             (GEO2_MADRS_CONST(n) + 1)
#define GEO2_MADRS_COUNT(n)               (GEO2_MADRS_CONST(n) + 2)
#define GEO2_MEMS_CONST(n)                ((n) * GEO_NUM_COMPS)
#define GEO2_MEMS_COUNTER(n)              (GEO2_MEMS_CONST(n) + 1)
#define GEO2_MEMS_COUNT(n)                (GEO2_MEMS_CONST(n) + 2)
#define GEO2_COEF_HALF(n)                 ((n) * COEF_STRIDE)
#define GEO2_COEF_STEP(n)                 (GEO2_COEF_HALF(n) + 1)
#define GEO2_COEF_COUNT(n)                (GEO2_COEF_HALF(n) + 2)
#define GEO2_STEPS(n)                     (GEO2_COUNTER_STEPS + (n) * GEO2_STREAM_STEPS)
#define GEO2_COEF_HALF_VALUE 0x4000    // Y = 0x800, X * Y >> 12 = X / 2
#define GEO2_COEF_STEP_VALUE 0x0800    // Y = 0x100, K (0x10000) * Y >> 12 = 4096, one vertex index in acc units

// Writes `nStreams` streams starting at step `first` (even). Steps before and after are left alone.
// Returns the number of steps used.
int dsp_geo2_build(uint64_t mpro[DSP_TOTAL_STEPS], int first, int nStreams);

// ... the COEF slots can start above 0 for an effect that comes first: not supported, geometry always starts at slot 0.

// The two counter COEF entries (all 64 are written by the caller; this fills only these two).
void dsp_geo2_coef(int16_t coef[DSP_COEF_COUNT], int nStreams);

// MADRS for one buffer: region word offsets (inRegion[stream][comp], outRegion[stream][comp], relative to the window)
// are shifted so that vertex i sits at region + i, whatever n is. constWord and counterWord are window offsets.
// Every region needs n + 1 words (the last is the pad that the parked program rewrites).
void dsp_geo2_madrs(uint16_t madrs[DSP_MADRS_COUNT], int nStreams, int n,
                    uint16_t inRegion[][GEO_NUM_COMPS], uint16_t outRegion[][GEO_NUM_COMPS],
                    uint16_t constWord, uint16_t counterWord);

#endif
