#include "avr_geo2.h"

int dsp_geo2_build(uint64_t mpro[DSP_TOTAL_STEPS], int first, int nStreams)
{
    uint64_t *p = mpro + first;
    int steps = GEO2_STEPS(nStreams);

    for (int i = 0; i < steps; i++)
        p[i] = DSP_NOP;

    // Memory steps are odd. MRD at step N is valid for an IWT at N + 2.
    const int memsConst = GEO2_MEMS_CONST(nStreams), memsCounter = GEO2_MEMS_COUNTER(nStreams);
    p[1] = DSP_MRD | DSP_TABLE | DSP_NOFL | DSP_MASA(GEO2_MADRS_CONST(nStreams));
    p[3] = DSP_MRD | DSP_TABLE | DSP_NOFL | DSP_MASA(GEO2_MADRS_COUNTER(nStreams)) | DSP_IWT | DSP_IWA(memsConst);
    p[5] = DSP_IWT | DSP_IWA(memsCounter);

    // acc = counter / 2, then + counter / 2 (exact: the counter word is shifted left by 8, so it is even)
    p[6] = DSP_XSEL | DSP_IRA(memsCounter) | DSP_YSEL(YSEL_COEF) | DSP_COEF(GEO2_COEF_HALF(nStreams)) | DSP_ZERO |
           DSP_SHIFT(SHIFT_CLAMP);
    p[7] = DSP_XSEL | DSP_IRA(memsCounter) | DSP_YSEL(YSEL_COEF) | DSP_COEF(GEO2_COEF_HALF(nStreams)) | DSP_BSEL |
           DSP_SHIFT(SHIFT_CLAMP);
    // ADRS_REG = (acc >> 12) & 0xFFF (SHIFT 3 = wrap, the form that loads the low 12 bits of acc >> 12), then
    // acc += K * 0x100 >> 12 = 4096, one index step
    p[8] = DSP_XSEL | DSP_IRA(memsConst) | DSP_YSEL(YSEL_COEF) | DSP_COEF(GEO2_COEF_STEP(nStreams)) | DSP_BSEL | DSP_ADRL |
           DSP_SHIFT(SHIFT_WRAP);
    // The clamped sum goes back to the counter word; at 0x7FFFFF it stays, which parks the program.
    p[9] = DSP_MWT | DSP_TABLE | DSP_NOFL | DSP_MASA(GEO2_MADRS_COUNTER(nStreams)) | DSP_SHIFT(SHIFT_CLAMP);

    for (int s = 0; s < nStreams; s++) {
        uint64_t *q = &p[GEO2_COUNTER_STEPS + s * GEO2_STREAM_STEPS];
        const uint64_t mem = DSP_TABLE | DSP_ADREB | DSP_NOFL;

        q[1] = DSP_MRD | mem | DSP_MASA(GEO2_MADRS_IN(s, 0));
        q[3] = DSP_MRD | mem | DSP_MASA(GEO2_MADRS_IN(s, 1)) | DSP_IWT | DSP_IWA(MEMS_IN(s, 0));
        q[5] = DSP_MRD | mem | DSP_MASA(GEO2_MADRS_IN(s, 2)) | DSP_IWT | DSP_IWA(MEMS_IN(s, 1));
        q[7] = DSP_IWT | DSP_IWA(MEMS_IN(s, 2));

        for (int row = 0; row < GEO_NUM_COMPS; row++) {
            uint64_t *r = &q[7 + row * 4];
            for (int col = 0; col < 4; col++) {
                int mems = (col < GEO_NUM_COMPS) ? MEMS_IN(s, col) : memsConst;
                r[col] |= DSP_XSEL | DSP_IRA(mems) | DSP_YSEL(YSEL_COEF) | DSP_COEF(COEF_IDX(s, row, col)) |
                          DSP_SHIFT(SHIFT_CLAMP) | (col == 0 ? DSP_ZERO : DSP_BSEL);
            }
            r[4] |= DSP_MWT | mem | DSP_MASA(GEO2_MADRS_OUT(nStreams, s, row));
        }
    }
    return steps;
}

void dsp_geo2_coef(int16_t coef[DSP_COEF_COUNT], int nStreams)
{
    coef[GEO2_COEF_HALF(nStreams)] = GEO2_COEF_HALF_VALUE;
    coef[GEO2_COEF_STEP(nStreams)] = GEO2_COEF_STEP_VALUE;
}

void dsp_geo2_madrs(uint16_t madrs[DSP_MADRS_COUNT], int nStreams, int n,
                    uint16_t inRegion[][GEO_NUM_COMPS], uint16_t outRegion[][GEO_NUM_COMPS],
                    uint16_t constWord, uint16_t counterWord)
{
    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs[i] = 0;

    // Vertex i is read at madrs + index with index = 2047 - n + i, so madrs = region - (2047 - n).
    uint16_t shift = (uint16_t)(GEO2_PARK_INDEX - n);
    for (int s = 0; s < nStreams; s++)
        for (int c = 0; c < GEO_NUM_COMPS; c++) {
            madrs[GEO2_MADRS_IN(s, c)] = (uint16_t)(inRegion[s][c] - shift);
            madrs[GEO2_MADRS_OUT(nStreams, s, c)] = (uint16_t)(outRegion[s][c] - shift);
        }
    madrs[GEO2_MADRS_CONST(nStreams)] = constWord;
    madrs[GEO2_MADRS_COUNTER(nStreams)] = counterWord;
}
