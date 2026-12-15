#include <string.h>
#include "avr_effect.h"

#define FX_GAP_STEPS 2    // the first effect step must not see the geometry's accumulator

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

void avrEffectAnalyze(AvrEffect *fx)
{
    fx->steps = fx->coefUsed = fx->madrsUsed = fx->memsUsed = fx->memOps = fx->usesDec = 0;
    fx->rbl = -1;
    fx->mixsMask = fx->efregMask = 0;
    fx->extsMask = 0;

    for (int i = 0; i < DSP_TOTAL_STEPS; i++) {
        uint64_t w = fx->mpro[i];
        if (!w)
            continue;
        fx->steps = i + 1;

        unsigned ira = (unsigned)(w >> DSP_IRA_SHIFT) & 0x3F;
        unsigned iwa = (unsigned)(w >> DSP_IWA_SHIFT) & 0x1F;
        unsigned ysel = (unsigned)(w >> DSP_YSEL_SHIFT) & 3;
        unsigned coef = (unsigned)(w >> DSP_COEF_SHIFT) & 0x3F;
        unsigned masa = (unsigned)(w >> DSP_MASA_SHIFT) & 0x1F;
        int reads_inputs = (w & (DSP_XSEL | DSP_YRL | DSP_ADRL)) != 0;

        if (ysel == YSEL_COEF && coef + 1 > (unsigned)fx->coefUsed)
            fx->coefUsed = (int)coef + 1;
        if (w & DSP_IWT) {
            if (iwa + 1 > (unsigned)fx->memsUsed)
                fx->memsUsed = (int)iwa + 1;
        }
        if (reads_inputs) {
            if (ira < 0x20) {
                if (ira + 1 > (unsigned)fx->memsUsed)
                    fx->memsUsed = (int)ira + 1;
            } else if (ira < 0x30) {
                fx->mixsMask |= (uint16_t)(1u << (ira - 0x20));
            } else if (ira < 0x32) {
                fx->extsMask |= (uint8_t)(1u << (ira - 0x30));
            }
        }
        if (w & (DSP_MRD | DSP_MWT)) {
            fx->memOps++;
            if (masa + 1 > (unsigned)fx->madrsUsed)
                fx->madrsUsed = (int)masa + 1;
            if (!(w & DSP_TABLE))
                fx->usesDec = 1;
        }
        if (w & DSP_EWT)
            fx->efregMask |= (uint16_t)(1u << ((w >> DSP_EWA_SHIFT) & 0xF));
    }
    if (fx->memOps && fx->rbl < 0)
        fx->rbl = 0;
}

int avrEffectFromExb(AvrEffect *fx, const uint8_t *image, int size)
{
    if (!fx || !image || size != AVR_EXB_BYTES)
        return AVR_FX_ERR_IMAGE;

    memset(fx, 0, sizeof *fx);
    for (int i = 0; i < DSP_COEF_COUNT; i++)
        fx->coef[i] = (int16_t)be16(image + AVR_EXB_HEADER_BYTES + i * 2);
    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        fx->madrs[i] = be16(image + AVR_EXB_HEADER_BYTES + 128 + i * 2);
    const uint8_t *mpro = image + AVR_EXB_HEADER_BYTES + 256;
    for (int i = 0; i < DSP_TOTAL_STEPS; i++) {
        uint64_t w = 0;
        for (int k = 0; k < 4; k++)
            w = (w << 16) | be16(mpro + i * 8 + k * 2);
        fx->mpro[i] = w;
    }
    avrEffectAnalyze(fx);
    int rbl = image[32] & 3;
    if (fx->memOps)
        fx->rbl = rbl;
    return AVR_FX_OK;
}

// Moves the COEF, MADRS and MEMS numbers of one step. MEMS reads move with their writes so that the
// read-after-write forwarding (IRA == IWA) stays the same.
static uint64_t relocate(uint64_t w, int coefBase, int madrsBase, int memsBase)
{
    unsigned ysel = (unsigned)(w >> DSP_YSEL_SHIFT) & 3;
    unsigned ira = (unsigned)(w >> DSP_IRA_SHIFT) & 0x3F;

    if (ysel == YSEL_COEF)
        w += (uint64_t)coefBase << DSP_COEF_SHIFT;
    if (w & (DSP_MRD | DSP_MWT))
        w += (uint64_t)madrsBase << DSP_MASA_SHIFT;
    if (w & DSP_IWT)
        w += (uint64_t)memsBase << DSP_IWA_SHIFT;
    if (ira < 0x20 && (w & (DSP_XSEL | DSP_YRL | DSP_ADRL)))
        w += (uint64_t)memsBase << DSP_IRA_SHIFT;
    return w;
}

int avrCompose(AvrComposed *out, int nStreams, const AvrEffect *fx)
{
    if (!out || nStreams < 0 || nStreams > GEO2_MAX_STREAMS)
        return AVR_FX_ERR_STEPS;

    memset(out, 0, sizeof *out);
    out->nStreams = nStreams;
    out->rbl = fx && fx->rbl >= 0 ? fx->rbl : 0;

    int geoSteps = nStreams ? GEO2_STEPS(nStreams) : 0;
    int geoCoef = nStreams ? GEO2_COEF_COUNT(nStreams) : 0;
    int geoMadrs = nStreams ? GEO2_MADRS_COUNT(nStreams) : 0;
    int geoMems = nStreams ? GEO2_MEMS_COUNT(nStreams) : 0;

    if (nStreams)
        dsp_geo2_build(out->mpro, 0, nStreams), dsp_geo2_coef(out->coef, nStreams);

    if (!fx)
        return AVR_FX_OK;

    int first = nStreams ? geoSteps + FX_GAP_STEPS : 0;
    if (first + fx->steps > DSP_TOTAL_STEPS)
        return AVR_FX_ERR_STEPS;
    if (geoCoef + fx->coefUsed > DSP_COEF_COUNT)
        return AVR_FX_ERR_COEF;
    if (geoMadrs + fx->madrsUsed > DSP_MADRS_COUNT)
        return AVR_FX_ERR_MADRS;
    if (geoMems + fx->memsUsed > 32)
        return AVR_FX_ERR_MEMS;

    for (int i = 0; i < fx->steps; i++) {
        uint64_t w = fx->mpro[i];
        if ((w & (DSP_MRD | DSP_MWT)) && ((first + i) & 1) == 0)
            return AVR_FX_ERR_PARITY;     // moving by an even offset keeps parity, so this is the image's own
        out->mpro[first + i] = relocate(w, geoCoef, geoMadrs, geoMems);
    }
    for (int i = 0; i < fx->coefUsed; i++)
        out->coef[geoCoef + i] = fx->coef[i];
    for (int i = 0; i < fx->madrsUsed; i++)
        out->madrs[geoMadrs + i] = fx->madrs[i];

    out->effectFirstStep = first;
    out->effectCoefBase = geoCoef;
    out->effectMadrsBase = geoMadrs;
    out->effectMemsBase = geoMems;
    out->ringWords = fx->usesDec ? 8192 << out->rbl : 0;
    return AVR_FX_OK;
}
