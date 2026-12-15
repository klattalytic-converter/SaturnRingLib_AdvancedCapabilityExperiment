// Host test of the SCSP DSP model against libavr's geometry program and a few known behaviours.
// gcc -std=c11 -Wall -Wextra -DAVR_RING_RBL=2 -I../src -I../INC scspdsp_sim_test.c scspdsp_sim.c ../src/avr_dsp_program.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scspdsp_sim.h"
#include "avr_dsp_program.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define RAM_WORDS (256 * 1024)
static uint16_t ram[RAM_WORDS];

static void load_program(ScspDsp *d, const uint64_t mpro[DSP_TOTAL_STEPS])
{
    for (int i = 0; i < SIM_STEPS; i++)
        scspdsp_set_step(d, i, mpro[i]);
}

// Stores the vertices of a stream and runs libavr's geometry program, DEC from 0 downwards.
static void test_geometry(void)
{
    enum { SLEN = 16, N = 5 };
    ScspDsp d;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);

    uint64_t mpro[DSP_TOTAL_STEPS];
    int16_t coef[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];
    dsp_build_geometry_program(mpro, 0);
    dsp_build_identity_coef(coef);
    dsp_build_madrs(madrs, SLEN, 0);
    load_program(&d, mpro);
    memcpy(d.madrs, madrs, sizeof madrs);

    // Matrices: stream s scales x by (s+1)/8 (multiples of 8, so the 13-bit coefficient loses nothing), adds y, shifts z.
    int16_t m[N][12];
    memset(m, 0, sizeof m);
    for (int s = 0; s < N; s++) {
        m[s][0] = (int16_t)((s + 1) * 4096);        // x row: x * (s+1)/8
        m[s][5] = 0x4000;                           // y' = y / 2
        m[s][10] = 0x7FF8;                          // z' = z
        m[s][11] = (int16_t)(16 * 128 * (s + 1));   // z' += 16 (s + 1)
    }
    for (int s = 0; s < N; s++)
        memcpy(&coef[COEF_IDX(s, 0, 0)], m[s], sizeof m[s]);
    for (int i = 0; i < DSP_COEF_COUNT; i++)
        d.coef[i] = coef[i];

    d.rbc = AVR_RBC_MAIN;
    uint16_t *ring = ram + AVR_RING_WORD_BASE;
    ram[AVR_RING_WORD_BASE + SRAM_CONST_WORD] = GEO_CONST_W;

    int16_t in[N][3][SLEN];
    for (int s = 0; s < N; s++)
        for (int c = 0; c < 3; c++)
            for (int i = 0; i < SLEN; i++) {
                int16_t v = (int16_t)((s * 977 + c * 331 + i * 53) % 2000 - 1000);
                in[s][c][i] = v;
                ring[input_region_base(MADRS_IN(s, c), SLEN) + i] = (uint16_t)v;
            }

    d.dec = 0;
    for (int t = 0; t < SLEN; t++)
        scspdsp_step_sample(&d);

    int worst = 0;
    for (int s = 0; s < N; s++)
        for (int i = 0; i < SLEN; i++) {
            int x = in[s][0][i], y = in[s][1][i], z = in[s][2][i];
            int ex = x * (s + 1) / 8;
            int ey = y / 2;
            int ez = z + 16 * (s + 1);
            int gx = (int16_t)ring[output_region_base(MADRS_OUT(s, 0), SLEN) + i];
            int gy = (int16_t)ring[output_region_base(MADRS_OUT(s, 1), SLEN) + i];
            int gz = (int16_t)ring[output_region_base(MADRS_OUT(s, 2), SLEN) + i];
            int e = abs(gx - ex);
            if (abs(gy - ey) > e) e = abs(gy - ey);
            if (abs(gz - ez) > e) e = abs(gz - ez);
            if (e > worst) worst = e;
        }
    printf("geometry: worst error %d\n", worst);
    CHECK(worst <= 2);
}

// A write at ring[dec] read back 100 samples later through MADRS + 100. NOFL keeps the value exact except for the
// 13-bit coefficient (0x7FF8 is 4095/4096) and the 8-bit shifts.
static void test_ring_delay(void)
{
    ScspDsp d;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = (1 << 7) | 8;                  // RBL 1 (16K words), RBP 8
    d.madrs[0] = 0;
    d.madrs[1] = 100;
    scspdsp_set_step(&d, 0, DSP_XSEL | DSP_IRA(0x20) | DSP_YSEL(YSEL_COEF) | DSP_COEF(0) | DSP_ZERO | DSP_SHIFT(SHIFT_CLAMP));
    scspdsp_set_step(&d, 1, DSP_MWT | DSP_NOFL | DSP_MASA(0));
    scspdsp_set_step(&d, 3, DSP_MRD | DSP_NOFL | DSP_MASA(1));
    scspdsp_set_step(&d, 5, DSP_IWT | DSP_IWA(7));
    d.coef[0] = 0x7FF8;
    for (int t = 0; t < 300; t++) {
        d.mixs[0] = (t + 1) * 16;          // a ramp, one step per sample
        scspdsp_step_sample(&d);
    }
    // The last sample (t = 299) reads what sample 199 wrote.
    int32_t in = 200 * 16 * 16;
    int32_t want = (int32_t)((((int64_t)in * 4095) >> 12) >> 8) << 8;
    printf("ring delay: mems[7] = %d, want %d\n", d.mems[7], want);
    CHECK(d.mems[7] == want);
    CHECK(d.mem_reads == 1 && d.mem_writes == 1);
}

// 16-bit floating-point memory format round trip (no NOFL): relative error under 2^-10.
static void test_pack_unpack(void)
{
    ScspDsp d;
    int worst = 0;
    static const int32_t values[] = { 0, 1, -1, 100, -100, 0x1234, -0x1234, 0x123456, -0x123456, 0x7FFFFF, -0x800000 };
    for (unsigned k = 0; k < sizeof values / sizeof values[0]; k++) {
        scspdsp_init(&d, ram, RAM_WORDS);
        memset(ram, 0, 64);
        d.rbc = 0;
        d.madrs[0] = 16;
        d.mixs[0] = values[k] / 16;        // inputs = mixs * 16, so the values are multiples of 16 below
        scspdsp_set_step(&d, 0, DSP_XSEL | DSP_IRA(0x20) | DSP_YSEL(YSEL_COEF) | DSP_COEF(0) | DSP_ZERO | DSP_SHIFT(SHIFT_CLAMP));
        scspdsp_set_step(&d, 1, DSP_MWT | DSP_MASA(0) | DSP_TABLE);
        scspdsp_set_step(&d, 3, DSP_MRD | DSP_MASA(0) | DSP_TABLE);
        scspdsp_set_step(&d, 5, DSP_IWT | DSP_IWA(3));
        d.coef[0] = 0x7FF8;
        d.mixs[0] = values[k] / 16;
        scspdsp_step_sample(&d);
        int32_t acc_in = ((int64_t)(values[k] / 16 * 16) * 4095) >> 12;
        int32_t got = d.mems[3];
        int err = abs(got - acc_in);
        int tol = (abs(acc_in) >> 10) + 1;
        if (err > tol) { printf("pack %d: wrote %d got %d\n", values[k], acc_in, got); failures++; }
        if (err > worst) worst = err;
    }
    printf("pack/unpack: worst error %d\n", worst);
}

// TABLE ignores DEC, ADREB adds ADRS_REG (loaded by ADRL), and the ring mask only applies without TABLE.
static void test_table_addressing(void)
{
    ScspDsp d;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = (0 << 7) | 4;                  // RBL 0 (8K words), RBP 4 -> words 0x4000..
    d.madrs[0] = 0x0100;
    d.madrs[1] = 0x20FF;
    d.dec = -37;
    ram[0x4000 + 0x0100] = 0x1111;         // TABLE, no ADREB
    ram[0x4000 + 0x0100 + 5] = 0x2222;     // TABLE + ADREB with ADRS_REG = 5
    ram[0x4000 + 0x0100 - 37] = 0x3333;    // DEC-relative
    ram[0x4000 + 0x2100] = 0x4444;         // TABLE address beyond the 8K ring: not masked by RBL
    // ADRS_REG = 5: MEMS 20 holds 5 << 16 (ADRL takes INPUTS >> 16)
    d.mems[20] = 5 << 16;
    scspdsp_set_step(&d, 0, DSP_IRA(20) | DSP_ADRL);
    scspdsp_set_step(&d, 1, DSP_MRD | DSP_NOFL | DSP_TABLE | DSP_MASA(0));
    scspdsp_set_step(&d, 3, DSP_IWT | DSP_IWA(1) | DSP_MRD | DSP_NOFL | DSP_TABLE | DSP_ADREB | DSP_MASA(0));
    scspdsp_set_step(&d, 5, DSP_IWT | DSP_IWA(2) | DSP_MRD | DSP_NOFL | DSP_MASA(0));
    scspdsp_set_step(&d, 7, DSP_IWT | DSP_IWA(3) | DSP_MRD | DSP_NOFL | DSP_TABLE | DSP_MASA(1) | DSP_NXADR);
    scspdsp_set_step(&d, 9, DSP_IWT | DSP_IWA(4));
    scspdsp_step_sample(&d);
    CHECK(d.mems[1] == 0x1111 << 8);
    CHECK(d.mems[2] == 0x2222 << 8);
    CHECK(d.mems[3] == 0x3333 << 8);
    CHECK(d.mems[4] == 0x4444 << 8);       // NXADR adds 1: 0x20FF + 1
}

int main(void)
{
    test_geometry();
    test_ring_delay();
    test_pack_unpack();
    test_table_addressing();
    printf(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
