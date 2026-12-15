#ifndef LIBAVR_DSP_PROGRAM_H
#define LIBAVR_DSP_PROGRAM_H

#include "libavr/avr.h"
#include "libavr/avr_shared.h"

#define DSP_TRA_SHIFT    56
#define DSP_TWT_SHIFT    55
#define DSP_TWA_SHIFT    48
#define DSP_XSEL_SHIFT   47
#define DSP_YSEL_SHIFT   45
#define DSP_IRA_SHIFT    38
#define DSP_IWT_SHIFT    37
#define DSP_IWA_SHIFT    32
#define DSP_TABLE_SHIFT  31
#define DSP_MWT_SHIFT    30
#define DSP_MRD_SHIFT    29
#define DSP_EWT_SHIFT    28
#define DSP_EWA_SHIFT    24
#define DSP_ADRL_SHIFT   23
#define DSP_FRCL_SHIFT   22
#define DSP_SHIFT_SHIFT  20
#define DSP_YRL_SHIFT    19
#define DSP_NEGB_SHIFT   18
#define DSP_ZERO_SHIFT   17
#define DSP_BSEL_SHIFT   16
#define DSP_COEF_SHIFT    9
// Bit 8 per Mednafen and Yabause; MAME has bit 15 marked "????".
#define DSP_NOFL_SHIFT    8
#define DSP_MASA_SHIFT    2
#define DSP_ADREB_SHIFT   1
#define DSP_NXADR_SHIFT   0

#define DSP_TRA(v)    ((uint64_t)((v) & 0x7F) << DSP_TRA_SHIFT)
#define DSP_TWT       ((uint64_t)1 << DSP_TWT_SHIFT)
#define DSP_TWA(v)    ((uint64_t)((v) & 0x7F) << DSP_TWA_SHIFT)
#define DSP_XSEL      ((uint64_t)1 << DSP_XSEL_SHIFT)
#define DSP_YSEL(v)   ((uint64_t)((v) & 0x03) << DSP_YSEL_SHIFT)
#define DSP_IRA(v)    ((uint64_t)((v) & 0x3F) << DSP_IRA_SHIFT)
#define DSP_IWT       ((uint64_t)1 << DSP_IWT_SHIFT)
#define DSP_IWA(v)    ((uint64_t)((v) & 0x1F) << DSP_IWA_SHIFT)
#define DSP_TABLE     ((uint64_t)1 << DSP_TABLE_SHIFT)
#define DSP_MWT       ((uint64_t)1 << DSP_MWT_SHIFT)
#define DSP_MRD       ((uint64_t)1 << DSP_MRD_SHIFT)
#define DSP_EWT       ((uint64_t)1 << DSP_EWT_SHIFT)
#define DSP_EWA(v)    ((uint64_t)((v) & 0x0F) << DSP_EWA_SHIFT)
#define DSP_ADRL      ((uint64_t)1 << DSP_ADRL_SHIFT)
#define DSP_FRCL      ((uint64_t)1 << DSP_FRCL_SHIFT)
#define DSP_SHIFT(v)  ((uint64_t)((v) & 0x03) << DSP_SHIFT_SHIFT)
#define DSP_YRL       ((uint64_t)1 << DSP_YRL_SHIFT)
#define DSP_NEGB      ((uint64_t)1 << DSP_NEGB_SHIFT)
#define DSP_ZERO      ((uint64_t)1 << DSP_ZERO_SHIFT)
#define DSP_BSEL      ((uint64_t)1 << DSP_BSEL_SHIFT)
#define DSP_COEF(v)   ((uint64_t)((v) & 0x3F) << DSP_COEF_SHIFT)
#define DSP_NOFL      ((uint64_t)1 << DSP_NOFL_SHIFT)
#define DSP_MASA(v)   ((uint64_t)((v) & 0x1F) << DSP_MASA_SHIFT)
#define DSP_ADREB     ((uint64_t)1 << DSP_ADREB_SHIFT)
#define DSP_NXADR     ((uint64_t)1 << DSP_NXADR_SHIFT)

#define YSEL_FRC      0
#define YSEL_COEF     1
#define YSEL_YREG_HI  2
#define YSEL_YREG_LO  3

#define SHIFT_CLAMP    0
#define SHIFT_X2_CLAMP 1
#define SHIFT_X2_WRAP  2
#define SHIFT_WRAP     3

#define DSP_NOP  ((uint64_t)0)

#define DSP_TOTAL_STEPS  128
#define DSP_COEF_COUNT   64
#define DSP_MADRS_COUNT  32

#define GEO_NUM_STREAMS  AVR_MAX_STREAMS
#define GEO_NUM_COMPS    3
// Read with NOFL, 256 becomes 256<<8, so a translation entry of t*128 gives t output units.
#define GEO_CONST_W      256

#define MADRS_IN(stream, comp)   ((stream) * GEO_NUM_COMPS + (comp))
#define MADRS_CONST              (GEO_NUM_STREAMS * GEO_NUM_COMPS)
#define MADRS_OUT(stream, comp)  (MADRS_CONST + 1 + (stream) * GEO_NUM_COMPS + (comp))

#define MEMS_IN(stream, comp)    ((stream) * GEO_NUM_COMPS + (comp))
#define MEMS_CONST               (GEO_NUM_STREAMS * GEO_NUM_COMPS)

#define COEF_STRIDE  (GEO_NUM_COMPS * 4)
#define COEF_IDX(stream, row, col) ((stream) * COEF_STRIDE + (row) * 4 + (col))

#define GEO_PREAMBLE_STEPS  4
#define GEO_STREAM_STEPS    20

#define GEO_REGION_GAP 64
// The gap absorbs the head start (<= 14 samples) and the run-on after element 0 (<= 31 samples for p <= 3, 47 for p = 4).
#define GEO_REGION_STRIDE(slen) (((slen) + GEO_REGION_GAP + 1) & ~1)

#define SRAM_INPUT_BASE   0
#define SRAM_OUTPUT_BASE  (AVR_RING_WORDS / 2)
#define SRAM_CONST_WORD   (SRAM_OUTPUT_BASE - GEO_REGION_GAP)
#define SRAM_ALLOC_LIMIT  SRAM_CONST_WORD

#define SENTINEL_SEED  0x0100

void dsp_build_sentinel_program(uint64_t mpro[DSP_TOTAL_STEPS]);
void dsp_build_sentinel_tables(int16_t coef[DSP_COEF_COUNT], uint16_t madrs[DSP_MADRS_COUNT]);

void dsp_build_geometry_program(uint64_t mpro[DSP_TOTAL_STEPS], int first);
int dsp_build_program(uint64_t mpro[DSP_TOTAL_STEPS], int16_t coef[DSP_COEF_COUNT], const AvrDspConfig *cfg);
void dsp_build_identity_coef(int16_t coef[DSP_COEF_COUNT]);
void dsp_build_madrs(uint16_t madrs[DSP_MADRS_COUNT], int slen, uint32_t sram_offset);

uint32_t input_region_base(int madrs_idx, int slen);
uint32_t output_region_base(int madrs_idx, int slen);

void dsp_clear_mpro(void);
void dsp_write_mpro(const uint64_t mpro[DSP_TOTAL_STEPS]);
void dsp_write_coef_table(const int16_t coef[DSP_COEF_COUNT]);
void dsp_write_coef(int stream, const int16_t mat[12]);
void dsp_write_madrs(const uint16_t madrs[DSP_MADRS_COUNT]);

#endif
