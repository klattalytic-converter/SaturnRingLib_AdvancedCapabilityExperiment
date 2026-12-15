// Host test of effect sections and the composer: a SEGA effect must behave bit for bit the same beside the geometry
// program as alone, and the geometry must stay right beside it.
// gcc -std=c11 -Wall -Wextra -DAVR_RING_RBL=2 -DEXB_DIR='"../../../modules/sgl/DSP"' -I../src -I../INC
//     avr_effect_test.c scspdsp_sim.c ../src/avr_effect.c ../src/avr_geo2.c ../src/avr_dsp_program.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scspdsp_sim.h"
#include "avr_effect.h"

#ifndef EXB_DIR
#define EXB_DIR "../../../modules/sgl/DSP"
#endif

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define RAM_WORDS (256 * 1024)
#define RBP 8
static uint16_t ramAlone[RAM_WORDS], ramMixed[RAM_WORDS];

static int load_exb(AvrEffect *fx, const char *name)
{
    char path[256];
    uint8_t buf[AVR_EXB_BYTES + 1];
    snprintf(path, sizeof path, "%s/%s.EXB", EXB_DIR, name);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); return -1; }
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    return avrEffectFromExb(fx, buf, (int)n);
}

static void load_tables(ScspDsp *d, const uint64_t *mpro, const int16_t *coef, const uint16_t *madrs)
{
    for (int i = 0; i < SIM_STEPS; i++)
        scspdsp_set_step(d, i, mpro[i]);
    for (int i = 0; i < DSP_COEF_COUNT; i++)
        d->coef[i] = coef[i];
    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        d->madrs[i] = madrs[i];
}

static uint32_t rng = 12345;
static int32_t noise(void)
{
    rng = rng * 1664525u + 1013904223u;
    return (int32_t)(rng >> 16) % 20000 - 10000;
}

static void table(void)
{
    static const char *names[] = { "REVERB01", "REVERB02", "DLY", "3BANDANA", "SURROUND", "VC_PS", "BOOTSE" };
    printf("fits (steps coef madrs mems) beside n streams:\n");
    for (unsigned k = 0; k < sizeof names / sizeof names[0]; k++) {
        AvrEffect fx;
        if (load_exb(&fx, names[k]) != AVR_FX_OK) { failures++; continue; }
        printf("  %-9s %3d %2d %2d %2d  ring %d  fits n=", names[k], fx.steps, fx.coefUsed, fx.madrsUsed, fx.memsUsed, fx.rbl);
        for (int n = 5; n >= 0; n--) {
            static AvrComposed c;
            if (avrCompose(&c, n, &fx) == AVR_FX_OK) { printf("%d ", n); }
        }
        printf("\n");
    }
}

static void run_beside(const char *name, int nStreams)
{
    static AvrEffect fx;
    static AvrComposed c;
    static ScspDsp a, b;
    static int16_t m[GEO2_MAX_STREAMS][12];
    enum { N = 60, TOTAL = 1200, START = 300 };

    if (load_exb(&fx, name) != AVR_FX_OK) { failures++; return; }
    CHECK(avrCompose(&c, nStreams, &fx) == AVR_FX_OK);

    scspdsp_init(&a, ramAlone, RAM_WORDS);
    scspdsp_init(&b, ramMixed, RAM_WORDS);
    memset(ramAlone, 0, sizeof ramAlone);
    memset(ramMixed, 0, sizeof ramMixed);
    a.rbc = (uint16_t)((fx.rbl < 0 ? 0 : fx.rbl) << 7 | RBP);
    b.rbc = (uint16_t)(c.rbl << 7 | RBP);
    load_tables(&a, fx.mpro, fx.coef, fx.madrs);

    // geometry data lives above the ring
    uint16_t *win = ramMixed + (RBP << 12);
    int base = c.ringWords + 0x800;
    uint16_t constWord = (uint16_t)(c.ringWords + 0x10), counterWord = (uint16_t)(c.ringWords + 0x11);
    uint16_t inReg[GEO2_MAX_STREAMS][3], outReg[GEO2_MAX_STREAMS][3];
    int16_t in[GEO2_MAX_STREAMS][3][N];
    for (int s = 0; s < nStreams; s++)
        for (int k = 0; k < 3; k++) {
            inReg[s][k] = (uint16_t)(base + (s * 6 + k) * (N + 1));
            outReg[s][k] = (uint16_t)(base + (s * 6 + 3 + k) * (N + 1));
            for (int i = 0; i < N; i++) {
                in[s][k][i] = (int16_t)(noise() / 11);
                win[inReg[s][k] + i] = (uint16_t)in[s][k][i];
            }
        }
    uint16_t geoMadrs[DSP_MADRS_COUNT];
    if (nStreams) {
        dsp_geo2_madrs(geoMadrs, nStreams, N, inReg, outReg, constWord, counterWord);
        for (int i = 0; i < GEO2_MADRS_COUNT(nStreams); i++)
            c.madrs[i] = geoMadrs[i];
        for (int s = 0; s < nStreams; s++) {
            memset(m[s], 0, sizeof m[s]);
            m[s][0] = (int16_t)((s + 1) * 4096); m[s][5] = 0x4000; m[s][10] = 0x7FF8; m[s][11] = (int16_t)(16 * 128 * (s + 1));
            memcpy(&c.coef[COEF_IDX(s, 0, 0)], m[s], sizeof m[s]);
        }
        win[constWord] = 256;
        win[counterWord] = 0x7FFF;
    }
    load_tables(&b, c.mpro, c.coef, c.madrs);

    int efSame = 1, ringSame = 1;
    for (int t = 0; t < TOTAL; t++) {
        int32_t x = noise();
        a.mixs[0] = x; b.mixs[0] = x;
        if (nStreams && t == START)
            win[counterWord] = GEO2_START_WORD(N);
        scspdsp_step_sample(&a);
        scspdsp_step_sample(&b);
        for (int e = 0; e < 16; e++)
            if (a.efreg[e] != b.efreg[e]) efSame = 0;
    }
    if (c.ringWords)
        ringSame = memcmp(ramAlone + (RBP << 12), win, (size_t)c.ringWords * 2) == 0;

    int worst = 0;
    for (int s = 0; s < nStreams; s++)
        for (int i = 0; i < N; i++) {
            int ex = in[s][0][i] * (s + 1) / 8, ey = in[s][1][i] / 2, ez = in[s][2][i] + 16 * (s + 1);
            int e = abs((int16_t)win[outReg[s][0] + i] - ex);
            if (abs((int16_t)win[outReg[s][1] + i] - ey) > e) e = abs((int16_t)win[outReg[s][1] + i] - ey);
            if (abs((int16_t)win[outReg[s][2] + i] - ez) > e) e = abs((int16_t)win[outReg[s][2] + i] - ez);
            if (e > worst) worst = e;
        }
    printf("%-9s beside %d streams: efreg %s, ring %s, geometry worst error %d\n", name, nStreams,
           efSame ? "identical" : "DIFFERENT", ringSame ? "identical" : "DIFFERENT", worst);
    CHECK(efSame && ringSame && worst <= 2);
}

int main(void)
{
    table();
    run_beside("REVERB01", 3);
    run_beside("REVERB01", 0);
    run_beside("DLY", 4);
    run_beside("3BANDANA", 2);
    run_beside("REVERB02", 0);
    run_beside("BOOTSE", 1);
    run_beside("SURROUND", 0);
    run_beside("VC_PS", 0);
    printf(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
