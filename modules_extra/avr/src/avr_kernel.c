#include "libavr/avr_kernel.h"
#include "avr_geo2.h"

#define MAX_LANES 16

static int clamp0(int v) { return v < 0 ? 0 : v; }

int avrKernelLayout(const AvrKernel *k, int n, AvrKernelLayout *o)
{
    if (!k || !o || n < 1 || n > MAX_LANES)
        return AVR_KERNEL_ERR_ARGS;
    o->steps = GEO2_COUNTER_STEPS + n * k->laneSteps;
    o->madrsConst = n * (k->nIn + k->nOut);
    o->madrsCounter = o->madrsConst + 1;
    o->madrs = o->madrsConst + 2;
    o->memsConst = n * k->nIn;
    o->memsCounter = o->memsConst + 1;
    o->mems = o->memsConst + 2;
    o->coefHalf = n * k->coefPerLane + k->coefShared;
    o->coefStep = o->coefHalf + 1;
    o->coef = o->coefHalf + 2;
    if (o->steps > DSP_TOTAL_STEPS || o->madrs > DSP_MADRS_COUNT || o->mems > 32 || o->coef > DSP_COEF_COUNT)
        return AVR_KERNEL_ERR_LANES;
    return AVR_KERNEL_OK;
}

int avrKernelMaxLanes(const AvrKernel *k, const char **limiting)
{
    int n = 0;
    AvrKernelLayout l;
    while (n < MAX_LANES && avrKernelLayout(k, n + 1, &l) == AVR_KERNEL_OK)
        n++;
    if (limiting) {
        *limiting = "lanes";
        if (n < MAX_LANES && avrKernelLayout(k, n + 1, &l) == AVR_KERNEL_ERR_LANES) {
            if (l.steps > DSP_TOTAL_STEPS) *limiting = "steps";
            else if (l.madrs > DSP_MADRS_COUNT) *limiting = "MADRS";
            else if (l.mems > 32) *limiting = "MEMS";
            else *limiting = "COEF";
        }
    }
    return n;
}

static int relocMadrs(const AvrKernel *k, int n, int lane, int canon)
{
    if (canon < k->nIn)
        return lane * k->nIn + canon;
    return n * k->nIn + lane * k->nOut + (canon - k->nIn);
}

static int relocMems(const AvrKernel *k, int n, int lane, int canon)
{
    return canon < k->nIn ? lane * k->nIn + canon : n * k->nIn;
}

static int relocCoef(const AvrKernel *k, int n, int lane, int canon)
{
    return canon < k->coefPerLane ? lane * k->coefPerLane + canon : n * k->coefPerLane + (canon - k->coefPerLane);
}

// The NOFL flag moves if the lane was encoded for the other bit position.
static uint64_t fixNofl(const AvrKernel *k, uint64_t w)
{
    if (k->noflBit == DSP_NOFL_SHIFT)
        return w;
    uint64_t was = (w >> k->noflBit) & 1;
    w &= ~((uint64_t)1 << k->noflBit);
    return w | (was << DSP_NOFL_SHIFT);
}

static uint64_t relocWord(const AvrKernel *k, int n, int lane, uint64_t w)
{
    w = fixNofl(k, w);
    if (w & (DSP_MRD | DSP_MWT)) {
        unsigned masa = (unsigned)(w >> DSP_MASA_SHIFT) & 0x1F;
        w = (w & ~((uint64_t)0x1F << DSP_MASA_SHIFT)) | DSP_MASA(relocMadrs(k, n, lane, (int)masa));
    }
    if (w & DSP_IWT) {
        unsigned iwa = (unsigned)(w >> DSP_IWA_SHIFT) & 0x1F;
        w = (w & ~((uint64_t)0x1F << DSP_IWA_SHIFT)) | DSP_IWA(relocMems(k, n, lane, (int)iwa));
    }
    if (w & DSP_XSEL) {
        unsigned ira = (unsigned)(w >> DSP_IRA_SHIFT) & 0x3F;
        w = (w & ~((uint64_t)0x3F << DSP_IRA_SHIFT)) | DSP_IRA(relocMems(k, n, lane, (int)ira));
    }
    if (((w >> DSP_YSEL_SHIFT) & 3) == YSEL_COEF) {
        unsigned c = (unsigned)(w >> DSP_COEF_SHIFT) & 0x3F;
        w = (w & ~((uint64_t)0x3F << DSP_COEF_SHIFT)) | DSP_COEF(relocCoef(k, n, lane, (int)c));
    }
    return w;
}

// Same 10 steps as dsp_geo2_build, with the slot numbers of this kernel's layout.
static void buildPreamble(uint64_t *p, const AvrKernelLayout *l)
{
    p[1] = DSP_MRD | DSP_TABLE | DSP_NOFL | DSP_MASA(l->madrsConst);
    p[3] = DSP_MRD | DSP_TABLE | DSP_NOFL | DSP_MASA(l->madrsCounter) | DSP_IWT | DSP_IWA(l->memsConst);
    p[5] = DSP_IWT | DSP_IWA(l->memsCounter);
    p[6] = DSP_XSEL | DSP_IRA(l->memsCounter) | DSP_YSEL(YSEL_COEF) | DSP_COEF(l->coefHalf) | DSP_ZERO |
           DSP_SHIFT(SHIFT_CLAMP);
    p[7] = DSP_XSEL | DSP_IRA(l->memsCounter) | DSP_YSEL(YSEL_COEF) | DSP_COEF(l->coefHalf) | DSP_BSEL |
           DSP_SHIFT(SHIFT_CLAMP);
    p[8] = DSP_XSEL | DSP_IRA(l->memsConst) | DSP_YSEL(YSEL_COEF) | DSP_COEF(l->coefStep) | DSP_BSEL | DSP_ADRL |
           DSP_SHIFT(SHIFT_WRAP);
    p[9] = DSP_MWT | DSP_TABLE | DSP_NOFL | DSP_MASA(l->madrsCounter) | DSP_SHIFT(SHIFT_CLAMP);
}

int avrKernelBuild(const AvrKernel *k, int n, uint64_t mpro[DSP_TOTAL_STEPS], int16_t coef[DSP_COEF_COUNT])
{
    AvrKernelLayout l;
    int rc = avrKernelLayout(k, n, &l);
    if (rc)
        return rc;
    for (int i = 0; i < DSP_TOTAL_STEPS; i++)
        mpro[i] = 0;
    buildPreamble(mpro, &l);
    for (int lane = 0; lane < n; lane++)
        for (int i = 0; i < k->laneSteps; i++)
            mpro[GEO2_COUNTER_STEPS + lane * k->laneSteps + i] = relocWord(k, n, lane, k->lane[i]);
    for (int i = 0; i < k->coefShared; i++)
        coef[n * k->coefPerLane + i] = k->sharedCoef[i];
    coef[l.coefHalf] = GEO2_COEF_HALF_VALUE;
    coef[l.coefStep] = GEO2_COEF_STEP_VALUE;
    return AVR_KERNEL_OK;
}

int avrKernelCoefSlot(const AvrKernel *k, int n, int uniform, int lane, int element)
{
    if (!k || uniform < 0 || uniform >= k->nUniforms || n < 1 || lane < 0 || lane >= n)
        return -1;
    const AvrKernelUniform *u = &k->uniforms[uniform];
    if (element < 0 || element >= u->count)
        return -1;
    if (u->shared)
        return n * k->coefPerLane + u->slot + element;
    return lane * k->coefPerLane + u->slot + element;
}

int avrKernelMadrsIn(const AvrKernel *k, int n, int lane, int comp)
{
    (void)n;
    return lane * k->nIn + comp;
}

int avrKernelMadrsOut(const AvrKernel *k, int n, int lane, int comp)
{
    return n * k->nIn + lane * k->nOut + comp;
}

void avrKernelMadrs(const AvrKernel *k, int n, int nVerts, const uint16_t *inRegion, const uint16_t *outRegion,
                    uint16_t constWord, uint16_t counterWord, uint16_t madrs[DSP_MADRS_COUNT])
{
    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs[i] = 0;
    // Element i is read at madrs + index with index = 2047 - nVerts + i, so madrs = region - (2047 - nVerts).
    uint16_t shift = (uint16_t)(GEO2_PARK_INDEX - clamp0(nVerts));
    for (int lane = 0; lane < n; lane++) {
        for (int c = 0; c < k->nIn; c++)
            madrs[avrKernelMadrsIn(k, n, lane, c)] = (uint16_t)(inRegion[lane * k->nIn + c] - shift);
        for (int c = 0; c < k->nOut; c++)
            madrs[avrKernelMadrsOut(k, n, lane, c)] = (uint16_t)(outRegion[lane * k->nOut + c] - shift);
    }
    AvrKernelLayout l;
    if (avrKernelLayout(k, n, &l) == AVR_KERNEL_OK) {
        madrs[l.madrsConst] = constWord;
        madrs[l.madrsCounter] = counterWord;
    }
}
