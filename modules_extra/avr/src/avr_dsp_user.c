// Validation and merge of a caller-owned DSP program. No hardware access, so the host test links it.
#include "avr_dsp_program.h"

_Static_assert(AVR_DSP_TOTAL_STEPS == DSP_TOTAL_STEPS, "step count");
_Static_assert(AVR_DSP_AVR_STEPS == GEO_PREAMBLE_STEPS + GEO_NUM_STREAMS * GEO_STREAM_STEPS, "AVR block size");
_Static_assert(AVR_DSP_USER_COEF_FIRST == GEO_NUM_STREAMS * COEF_STRIDE, "AVR COEF use");
_Static_assert(AVR_DSP_USER_COEF_FIRST + AVR_DSP_USER_COEF_COUNT == DSP_COEF_COUNT, "COEF count");
_Static_assert(AVR_DSP_TRA(0x7F) == DSP_TRA(0x7F) && AVR_DSP_TWT == DSP_TWT && AVR_DSP_TWA(0x7F) == DSP_TWA(0x7F) &&
               AVR_DSP_XSEL == DSP_XSEL && AVR_DSP_YSEL(3) == DSP_YSEL(3) && AVR_DSP_IRA(0x3F) == DSP_IRA(0x3F) &&
               AVR_DSP_EWT == DSP_EWT && AVR_DSP_EWA(15) == DSP_EWA(15) && AVR_DSP_ADRL == DSP_ADRL &&
               AVR_DSP_FRCL == DSP_FRCL && AVR_DSP_SHIFT(3) == DSP_SHIFT(3) && AVR_DSP_YRL == DSP_YRL &&
               AVR_DSP_NEGB == DSP_NEGB && AVR_DSP_ZERO == DSP_ZERO && AVR_DSP_BSEL == DSP_BSEL &&
               AVR_DSP_COEF(0x3F) == DSP_COEF(0x3F), "public field encoders match the internal ones");

#define DSP_RESERVED_BITS (((uint64_t)1 << 63) | ((uint64_t)1 << 44) | ((uint64_t)1 << 15) | ((uint64_t)1 << 7))

static int dsp_check_word(uint64_t w, int step, int first)
{
    unsigned ira = (unsigned)(w >> DSP_IRA_SHIFT) & 0x3F;
    unsigned ysel = (unsigned)(w >> DSP_YSEL_SHIFT) & 0x03;
    unsigned cra = (unsigned)(w >> DSP_COEF_SHIFT) & 0x3F;

    if (step >= first && step < first + AVR_DSP_AVR_STEPS)
        return AVR_DSP_ERR_OVERLAP;
    if (w & DSP_RESERVED_BITS)
        return AVR_DSP_ERR_FIELD;
    if (w & (DSP_MRD | DSP_MWT | DSP_IWT))
        return AVR_DSP_ERR_MEMORY;
    if (ira > 0x31 && (w & (DSP_XSEL | DSP_YRL | DSP_ADRL)))
        return AVR_DSP_ERR_FIELD;
    if (ysel == YSEL_COEF && cra < AVR_DSP_USER_COEF_FIRST)
        return AVR_DSP_ERR_COEF;
    if (step == AVR_DSP_BOUNDARY_STEP(first) &&
        ((w & (DSP_EWT | DSP_TWT | DSP_FRCL | DSP_ADRL)) || ((w & DSP_BSEL) && !(w & DSP_ZERO))))
        return AVR_DSP_ERR_BOUNDARY;
    return AVR_DSP_OK;
}

int avrDspValidate(const AvrDspConfig *cfg, int *badStep)
{
    if (badStep)
        *badStep = -1;
    if (!cfg)
        return AVR_DSP_OK;
    if (cfg->avrFirstStep < 0 || cfg->avrFirstStep > AVR_DSP_FREE_STEPS || (cfg->avrFirstStep & 1))
        return AVR_DSP_ERR_PLACEMENT;
    if (!cfg->mpro)
        return AVR_DSP_OK;

    for (int s = 0; s < DSP_TOTAL_STEPS; s++) {
        if (!cfg->mpro[s])
            continue;
        int rc = dsp_check_word(cfg->mpro[s], s, cfg->avrFirstStep);
        if (rc != AVR_DSP_OK) {
            if (badStep)
                *badStep = s;
            return rc;
        }
    }
    return AVR_DSP_OK;
}

// cfg == NULL gives the same words as the program without this feature.
int dsp_build_program(uint64_t mpro[DSP_TOTAL_STEPS], int16_t coef[DSP_COEF_COUNT], const AvrDspConfig *cfg)
{
    int rc = avrDspValidate(cfg, 0);
    if (rc != AVR_DSP_OK)
        return rc;

    dsp_build_geometry_program(mpro, cfg ? cfg->avrFirstStep : 0);
    dsp_build_identity_coef(coef);
    if (!cfg)
        return AVR_DSP_OK;

    if (cfg->mpro)
        for (int s = 0; s < DSP_TOTAL_STEPS; s++)
            mpro[s] |= cfg->mpro[s];
    if (cfg->coef)
        for (int i = 0; i < AVR_DSP_USER_COEF_COUNT; i++)
            coef[AVR_DSP_USER_COEF_FIRST + i] = cfg->coef[i];
    return AVR_DSP_OK;
}
