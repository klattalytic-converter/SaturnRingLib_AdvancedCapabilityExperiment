#include "avr_internal.h"

#define COEF_ONE   0x7FFF
#define COEF_ZERO  0x0000

// Memory reads and writes are only placed on odd steps.
// The block occupies [first, first + AVR_DSP_AVR_STEPS); first must be even so memory steps stay odd.
void dsp_build_geometry_program(uint64_t mpro[DSP_TOTAL_STEPS], int first)
{
    for (int i = 0; i < DSP_TOTAL_STEPS; i++)
        mpro[i] = DSP_NOP;
    mpro += first;

    // TABLE=1 reads at MADRS without the DEC offset, so the constant w comes from a fixed address.
    mpro[1] = DSP_MRD | DSP_TABLE | DSP_NOFL | DSP_MASA(MADRS_CONST);
    mpro[3] = DSP_IWT | DSP_IWA(MEMS_CONST);

    for (int s = 0; s < GEO_NUM_STREAMS; s++) {
        uint64_t *p = &mpro[GEO_PREAMBLE_STEPS + s * GEO_STREAM_STEPS];

        // An MRD at step N is valid for an IWT at step N+2: reads at p+1/3/5, writes at p+3/5/7.
        p[1] = DSP_MRD | DSP_NOFL | DSP_MASA(MADRS_IN(s, 0));
        p[3] = DSP_MRD | DSP_NOFL | DSP_MASA(MADRS_IN(s, 1)) | DSP_IWT | DSP_IWA(MEMS_IN(s, 0));
        p[5] = DSP_MRD | DSP_NOFL | DSP_MASA(MADRS_IN(s, 2)) | DSP_IWT | DSP_IWA(MEMS_IN(s, 1));
        p[7] = DSP_IWT | DSP_IWA(MEMS_IN(s, 2));

        for (int row = 0; row < GEO_NUM_COMPS; row++) {
            uint64_t *q = &p[7 + row * 4];

            // Col 0 starts the row sum (ZERO); cols 1-3 accumulate (BSEL).
            for (int col = 0; col < 4; col++) {
                int mems = (col < GEO_NUM_COMPS) ? MEMS_IN(s, col) : MEMS_CONST;
                q[col] |= DSP_XSEL | DSP_IRA(mems) | DSP_YSEL(YSEL_COEF) |
                          DSP_COEF(COEF_IDX(s, row, col)) | DSP_SHIFT(SHIFT_CLAMP) |
                          (col == 0 ? DSP_ZERO : DSP_BSEL);
            }
            // MWT writes the previous row's sum; for rows 0 and 1 it shares a step with the next row's first MAC.
            q[4] |= DSP_MWT | DSP_NOFL | DSP_MASA(MADRS_OUT(s, row));
        }
    }
}

void dsp_build_identity_coef(int16_t coef[DSP_COEF_COUNT])
{
    for (int i = 0; i < DSP_COEF_COUNT; i++)
        coef[i] = COEF_ZERO;

    for (int s = 0; s < GEO_NUM_STREAMS; s++)
        for (int d = 0; d < GEO_NUM_COMPS; d++)
            coef[COEF_IDX(s, d, d)] = COEF_ONE;
}

uint32_t input_region_base(int madrs_idx, int slen)
{
    return SRAM_INPUT_BASE + madrs_idx * GEO_REGION_STRIDE(slen);
}

uint32_t output_region_base(int madrs_idx, int slen)
{
    return SRAM_OUTPUT_BASE + (madrs_idx - (MADRS_CONST + 1)) * GEO_REGION_STRIDE(slen);
}

// MADRS point at the last element of each region; DEC counts down, so one
// sample after another walks each region from its top towards its base.
void dsp_build_madrs(uint16_t madrs[DSP_MADRS_COUNT], int slen, uint32_t sram_offset)
{
    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs[i] = 0;

    for (int s = 0; s < GEO_NUM_STREAMS; s++) {
        for (int c = 0; c < GEO_NUM_COMPS; c++) {
            int in = MADRS_IN(s, c);
            int out = MADRS_OUT(s, c);
            madrs[in]  = (uint16_t)((input_region_base(in, slen) + sram_offset + slen - 1) & AVR_RING_MASK);
            madrs[out] = (uint16_t)((output_region_base(out, slen) + sram_offset + slen - 1) & AVR_RING_MASK);
        }
    }

    madrs[MADRS_CONST] = SRAM_CONST_WORD;
}

// Sentinel program: every sample writes a non-zero value at ring[DEC] and 0 at
// ring[DEC + 1], so ring[0] turns non-zero right after the sample with DEC = 0.
void dsp_build_sentinel_program(uint64_t mpro[DSP_TOTAL_STEPS])
{
    for (int i = 0; i < DSP_TOTAL_STEPS; i++)
        mpro[i] = DSP_NOP;

    mpro[1] = DSP_MRD | DSP_TABLE | DSP_NOFL | DSP_MASA(0);
    mpro[3] = DSP_IWT | DSP_IWA(0);
    mpro[4] = DSP_XSEL | DSP_IRA(0) | DSP_YSEL(YSEL_COEF) | DSP_COEF(0) | DSP_ZERO | DSP_SHIFT(SHIFT_CLAMP);
    mpro[5] = DSP_MWT | DSP_NOFL | DSP_MASA(1) | DSP_SHIFT(SHIFT_CLAMP);
    mpro[6] = DSP_YSEL(YSEL_COEF) | DSP_COEF(1) | DSP_ZERO | DSP_SHIFT(SHIFT_CLAMP);
    mpro[7] = DSP_MWT | DSP_NOFL | DSP_MASA(1) | DSP_NXADR | DSP_SHIFT(SHIFT_CLAMP);
}

void dsp_build_sentinel_tables(int16_t coef[DSP_COEF_COUNT], uint16_t madrs[DSP_MADRS_COUNT])
{
    for (int i = 0; i < DSP_COEF_COUNT; i++)
        coef[i] = COEF_ZERO;
    coef[0] = COEF_ONE;

    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs[i] = 0;
    madrs[0] = 1;
}

void dsp_clear_mpro(void)
{
    volatile uint16_t *mpro_reg = (volatile uint16_t *)SCSP_DSP_MPRO_BASE;

    for (int i = 0; i < DSP_TOTAL_STEPS * 4; i++)
        mpro_reg[i] = 0;
}

void dsp_write_mpro(const uint64_t mpro[DSP_TOTAL_STEPS])
{
    volatile uint16_t *mpro_reg = (volatile uint16_t *)SCSP_DSP_MPRO_BASE;

    for (int i = 0; i < DSP_TOTAL_STEPS; i++) {
        mpro_reg[i * 4 + 0] = (uint16_t)(mpro[i] >> 48);
        mpro_reg[i * 4 + 1] = (uint16_t)(mpro[i] >> 32);
        mpro_reg[i * 4 + 2] = (uint16_t)(mpro[i] >> 16);
        mpro_reg[i * 4 + 3] = (uint16_t)(mpro[i]);
    }
}

void dsp_write_coef_table(const int16_t coef[DSP_COEF_COUNT])
{
    volatile uint16_t *coef_reg = (volatile uint16_t *)SCSP_DSP_COEF_BASE;

    for (int i = 0; i < DSP_COEF_COUNT; i++)
        coef_reg[i] = (uint16_t)coef[i];
}

void dsp_write_coef(int stream, const int16_t mat[12])
{
    volatile uint16_t *coef_reg = (volatile uint16_t *)SCSP_DSP_COEF_BASE + stream * COEF_STRIDE;

    for (int i = 0; i < COEF_STRIDE; i++)
        coef_reg[i] = (uint16_t)mat[i];
}

void dsp_write_madrs(const uint16_t madrs[DSP_MADRS_COUNT])
{
    volatile uint16_t *madrs_reg = (volatile uint16_t *)SCSP_DSP_MADRS_BASE;

    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs_reg[i] = madrs[i];
}
