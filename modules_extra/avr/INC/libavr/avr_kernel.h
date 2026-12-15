#ifndef LIBAVR_AVR_KERNEL_H
#define LIBAVR_AVR_KERNEL_H

// Stream kernels compiled by srldspc (modules_extra/srldsp). A kernel computes, for one element of its input arrays,
// the elements of its output arrays, as sums of coefficient * input (and coefficient * constant) terms. avr runs
// n copies ("lanes") of it per sample, one element each, with the counter preamble of geometry v2 in front.
//
// The generated header holds an AvrKernel: a lane program with canonical slot numbers for lane 0. avrKernelBuild
// moves them for lane s:
//   MADRS: inputs  c           -> s * nIn + c
//          outputs nIn + r     -> n * nIn + s * nOut + r
//   MEMS:  inputs  c           -> s * nIn + c;   nIn is the constant word -> n * nIn
//   COEF:  c < coefPerLane     -> s * coefPerLane + c;   else shared k = c - coefPerLane -> n * coefPerLane + k
// and after the lanes come the constant word, the counter word, and the two counter COEFs, as in avr_geo2.h.
//
// No hardware access: the host test links it.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AvrKernelUniform {
    const char *name;
    uint8_t shared;      // 1: one copy for all lanes (lives in the shared COEF area)
    uint8_t count;       // elements, row-major
    uint8_t slot;        // first element: index within the per-lane area, or within the shared area if shared
} AvrKernelUniform;

typedef struct AvrKernel {
    const char *name;
    uint8_t nIn, nOut;           // elements read and written per lane per sample
    uint8_t laneSteps;           // steps one lane takes (even)
    uint8_t coefPerLane;         // per-lane COEF slots
    uint8_t coefShared;          // shared COEF slots (shared uniforms, then literal coefficients)
    uint8_t nUniforms;
    uint8_t noflBit;             // NOFL bit position the lane words were encoded with
    const uint64_t *lane;        // laneSteps words, canonical slot numbers
    const int16_t *sharedCoef;   // coefShared values (uniforms start at 0, literals have their value)
    const AvrKernelUniform *uniforms;
} AvrKernel;

enum {
    AVR_KERNEL_OK        =  0,
    AVR_KERNEL_ERR_LANES = -1,   // nLanes is 0 or too large for the steps, MADRS, MEMS or COEF
    AVR_KERNEL_ERR_ARGS  = -2
};

// The resource numbers for nLanes lanes.
typedef struct AvrKernelLayout {
    int steps, madrs, mems, coef;                 // totals used
    int madrsConst, madrsCounter;
    int memsConst, memsCounter;
    int coefHalf, coefStep;
} AvrKernelLayout;

// Largest lane count that fits the DSP (steps, MADRS, MEMS, COEF), 0 if none. `limiting` (may be NULL) is set to the
// first resource that stops one more lane: "steps", "MADRS", "MEMS" or "COEF".
int avrKernelMaxLanes(const AvrKernel *k, const char **limiting);

int avrKernelLayout(const AvrKernel *k, int nLanes, AvrKernelLayout *out);

// Writes the program (counter preamble, then the lanes) into mpro[128] from step 0 and the shared and counter COEF
// values into coef[64]. The other entries are left alone; per-lane uniforms are the caller's (avrKernelCoefSlot).
int avrKernelBuild(const AvrKernel *k, int nLanes, uint64_t mpro[128], int16_t coef[64]);

// COEF index of element `element` of uniform `uniform` (index into k->uniforms) for lane `lane` (ignored if shared).
int avrKernelCoefSlot(const AvrKernel *k, int nLanes, int uniform, int lane, int element);

// MADRS indices
int avrKernelMadrsIn(const AvrKernel *k, int nLanes, int lane, int comp);
int avrKernelMadrsOut(const AvrKernel *k, int nLanes, int lane, int comp);

// MADRS table for a batch of n elements, like dsp_geo2_madrs: inRegion[lane * nIn + comp] and
// outRegion[lane * nOut + comp] are word offsets in the window, each needing n + 1 words (the last is the pad).
void avrKernelMadrs(const AvrKernel *k, int nLanes, int n, const uint16_t *inRegion, const uint16_t *outRegion,
                    uint16_t constWord, uint16_t counterWord, uint16_t madrs[32]);

#ifdef __cplusplus
}
#endif

#endif
