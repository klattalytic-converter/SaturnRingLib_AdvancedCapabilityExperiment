// Host model of the SCSP DSP, for tests. No Saturn hardware involved.
//
// Behaviour follows MAME's scspdsp.cpp (BSD-3-Clause, ElSemi and R. Belmont): same step order, 24-bit
// arithmetic, PACK/UNPACK for the 16-bit floating-point memory format, TABLE/ADREB/NXADR addressing, odd-step
// memory operations. Differences, all on purpose:
//  - NOFL is read from a selectable bit (SIM_NOFL_BIT_AVR = 8, as libavr encodes it; SIM_NOFL_BIT_MAME = 15).
//    Which one the real chip uses is unverified; the test ROM for hardware decides it.
//  - The MRD latch is kept across samples and ADRS_REG, FRC_REG, Y_REG and ACC are kept too (MAME clears them
//    each sample). Set persist_regs = 0 for MAME's behaviour. libavr programs must not rely on either.
//  - Sound RAM is an array of 16-bit words, addressed as the SCSP does: word address = (RBP << 12) + offset.
#ifndef SCSPDSP_SIM_H
#define SCSPDSP_SIM_H

#include <stdint.h>
#include <stddef.h>

#define SIM_STEPS 128
#define SIM_NOFL_BIT_AVR  8
#define SIM_NOFL_BIT_MAME 15

typedef struct ScspDsp {
    // Host-visible registers
    uint16_t mpro[SIM_STEPS * 4];  // 4 x 16 bits per step, most significant word first
    int16_t  coef[64];
    uint16_t madrs[32];
    uint16_t rbc;                  // bits 8:7 RBL (8K << n words), bits 5:0 RBP (4K-word units)

    // DSP state
    int32_t temp[128];
    int32_t mems[32];
    int32_t mixs[16];              // 20-bit inputs, cleared after every sample
    int32_t exts[2];               // 16-bit inputs
    int32_t efreg[16];
    int32_t dec;                   // ring counter, counts down once per sample
    int32_t acc, frc_reg, y_reg, memval;
    uint32_t adrs_reg;

    // Sound RAM
    uint16_t *ram;
    size_t ram_words;

    // Model options
    int nofl_bit;
    int persist_regs;

    // Called before every step, to model something else (the SH-2) writing sound RAM in the middle of a sample
    void (*pre_step)(void *ctx, struct ScspDsp *d, int step);
    void *hook_ctx;

    // Statistics for the last sample
    int mem_reads, mem_writes;
} ScspDsp;

void scspdsp_init(ScspDsp *d, uint16_t *ram, size_t ram_words);
void scspdsp_set_step(ScspDsp *d, int step, uint64_t word);
void scspdsp_step_sample(ScspDsp *d);  // one sample: all 128 steps, then DEC--, MIXS cleared, EFREG kept
void scspdsp_clear_efreg(ScspDsp *d);

// The 16-bit floating-point memory format. Note that a zero word does not unpack to silence, so a ring that is
// read in this format must be filled with scspdsp_pack(0) first.
uint16_t scspdsp_pack(int32_t value24);
int32_t scspdsp_unpack(uint16_t packed);

#endif
