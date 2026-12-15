// Runs the kernels that srldspc compiled on the SCSP model, with avr's lane builder and counter protocol, and compares
// every output with a C reference written by hand. Headers come from `srldspc build std/NAME.sdsp -o DIR`.
//   Build: see run_tests.sh (needs the generated headers on the include path, avr/INC, avr/src and avr/test).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scspdsp_sim.h"
#include "avr_geo2.h"
#include "libavr/avr_kernel.h"
#include "transform.sdsp.h"
#include "light.sdsp.h"
#include "scale_bias.sdsp.h"
#include "lerp.sdsp.h"
#include "half.sdsp.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define RAM_WORDS (256 * 1024)
#define RBP        8
#define MAXN       200
#define MAXLANES   16
#define MAXCOMP    9
static uint16_t ram[RAM_WORDS];
#define WIN (ram + (RBP << 12))
#define CONST_WORD 0x010
#define COUNTER_W  0x011
#define REGION0    0x800

// ---- the arithmetic of one term and one output, as the SCSP does it
static long long term(int in16, int16_t coefRaw) { return (((long long)in16 * 256) * (coefRaw >> 3)) >> 12; }
static int out16(long long acc, int shift)
{
    if (shift == 1) acc *= 2;
    if (acc > 0x7FFFFF) acc = 0x7FFFFF;
    if (acc < -0x800000) acc = -0x800000;
    return (int)(acc >> 8);
}

// reference for each kernel: in[] -> out[] using the same raw uniforms the DSP got
typedef struct { int16_t lane[64]; int16_t shared[16]; } Uni;       // raw COEF values by uniform element
typedef void (*RefFn)(const int *in, const Uni *u, int *out);

static void ref_transform(const int *v, const Uni *u, int *o)
{
    for (int r = 0; r < 3; r++)
        o[r] = out16(term(v[0], u->lane[r * 4]) + term(v[1], u->lane[r * 4 + 1]) + term(v[2], u->lane[r * 4 + 2]) +
                     term(256, u->lane[r * 4 + 3]), 0);
}
static void ref_light(const int *n, const Uni *u, int *o)
{
    o[0] = out16(term(n[0], u->shared[0]) + term(n[1], u->shared[1]) + term(n[2], u->shared[2]) + term(256, u->shared[3]), 0);
}
static void ref_scale_bias(const int *v, const Uni *u, int *o)
{
    for (int i = 0; i < 3; i++) o[i] = out16(term(v[i], u->lane[0]) + term(256, u->lane[1]), 0);
}
static void ref_lerp(const int *ab, const Uni *u, int *o)
{
    for (int i = 0; i < 3; i++) o[i] = out16(term(ab[i], u->shared[0]) + term(ab[3 + i], u->shared[1]), 0);
}
static void ref_half(const int *xy, const Uni *u, int *o)
{
    (void)u;
    o[0] = out16(term(xy[0], 12288) + term(xy[1], -8192), 1);
}

typedef struct {
    const AvrKernel *k;
    RefFn ref;
    int perLaneElems, sharedElems;     // elements in uniforms
} Case;

// uniform values: deterministic and different for every lane
static int16_t pick(int lane, int u, int e) { return (int16_t)((((lane + 1) * 7 + u * 13 + e * 5) % 15 - 7) * 0x0400 + 0x0008 * (e & 3)); }

static int run_case(const Case *cs, int lanes, int n, int seed)
{
    static ScspDsp d;
    static int16_t in[MAXLANES][MAXCOMP][MAXN];
    static uint16_t inReg[MAXLANES * MAXCOMP], outReg[MAXLANES * MAXCOMP];
    static Uni uni[MAXLANES];
    const AvrKernel *k = cs->k;

    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = RBP;
    WIN[CONST_WORD] = 256;

    uint64_t mpro[DSP_TOTAL_STEPS];
    int16_t coef[DSP_COEF_COUNT];
    memset(coef, 0, sizeof coef);
    CHECK(avrKernelBuild(k, lanes, mpro, coef) == AVR_KERNEL_OK);
    for (int i = 0; i < DSP_TOTAL_STEPS; i++) scspdsp_set_step(&d, i, mpro[i]);

    memset(uni, 0, sizeof uni);
    for (int lane = 0; lane < lanes; lane++)
        for (int u = 0; u < k->nUniforms; u++)
            for (int e = 0; e < k->uniforms[u].count; e++) {
                int slot = avrKernelCoefSlot(k, lanes, u, lane, e);
                CHECK(slot >= 0 && slot < DSP_COEF_COUNT);
                int16_t v = pick(k->uniforms[u].shared ? 0 : lane, u, e);   // one value for a shared uniform
                coef[slot] = v;
                if (k->uniforms[u].shared) uni[lane].shared[k->uniforms[u].slot + e] = v;
                else uni[lane].lane[k->uniforms[u].slot + e] = v;
            }
    for (int i = 0; i < DSP_COEF_COUNT; i++) d.coef[i] = coef[i];

    uint16_t next = REGION0;
    for (int lane = 0; lane < lanes; lane++) {
        for (int c = 0; c < k->nIn; c++) {
            inReg[lane * k->nIn + c] = next; next = (uint16_t)(next + n + 1);
            for (int i = 0; i < n; i++) {
                in[lane][c][i] = (int16_t)(((lane * 977 + c * 331 + i * 53 + seed * 17) % 6000) - 3000);
                WIN[inReg[lane * k->nIn + c] + i] = (uint16_t)in[lane][c][i];
            }
        }
        for (int c = 0; c < k->nOut; c++) { outReg[lane * k->nOut + c] = next; next = (uint16_t)(next + n + 1); }
    }
    uint16_t madrs[DSP_MADRS_COUNT];
    avrKernelMadrs(k, lanes, n, inReg, outReg, CONST_WORD, COUNTER_W, madrs);
    memcpy(d.madrs, madrs, sizeof madrs);

    WIN[COUNTER_W] = GEO2_START_WORD(n);
    int t = -1;
    for (int s = 1; s <= n + 10; s++) {
        scspdsp_step_sample(&d);
        if (GEO2_DONE(WIN[COUNTER_W])) { t = s; break; }
    }
    CHECK(t == n || t == n + 1);

    int bad = 0, worst = 0;
    for (int lane = 0; lane < lanes; lane++)
        for (int i = 0; i < n; i++) {
            int src[MAXCOMP], want[MAXCOMP];
            for (int c = 0; c < k->nIn; c++) src[c] = in[lane][c][i];
            cs->ref(src, &uni[lane], want);
            for (int c = 0; c < k->nOut; c++) {
                int got = (int16_t)WIN[outReg[lane * k->nOut + c] + i];
                int e = abs(got - want[c]);
                if (e > worst) worst = e;
                if (e) bad++;
            }
        }
    printf("%-10s lanes %2d n %3d: %d steps, worst error %d, %d outputs differ\n", k->name, lanes, n,
           10 + lanes * k->laneSteps, worst, bad);
    return bad;
}

// The counter preamble must stay the one dsp_geo2_build writes, and the transform kernel must lay out its slots the
// same way as geometry v2 (so a driver written for one works for the other).
static void test_matches_geometry(void)
{
    for (int n = 1; n <= 5; n++) {
        uint64_t geo[DSP_TOTAL_STEPS], ker[DSP_TOTAL_STEPS];
        int16_t coef[DSP_COEF_COUNT];
        memset(geo, 0, sizeof geo);
        memset(coef, 0, sizeof coef);
        dsp_geo2_build(geo, 0, n);
        CHECK(avrKernelBuild(&SRLDSP_TRANSFORM, n, ker, coef) == AVR_KERNEL_OK);
        for (int i = 0; i < GEO2_COUNTER_STEPS; i++)
            CHECK(geo[i] == ker[i]);
        AvrKernelLayout l;
        CHECK(avrKernelLayout(&SRLDSP_TRANSFORM, n, &l) == AVR_KERNEL_OK);
        CHECK(l.madrsConst == GEO2_MADRS_CONST(n) && l.madrsCounter == GEO2_MADRS_COUNTER(n));
        CHECK(l.memsConst == GEO2_MEMS_CONST(n) && l.memsCounter == GEO2_MEMS_COUNTER(n));
        CHECK(l.coefHalf == GEO2_COEF_HALF(n) && l.coefStep == GEO2_COEF_STEP(n));
        CHECK(avrKernelCoefSlot(&SRLDSP_TRANSFORM, n, 0, n - 1, 5) == COEF_IDX(n - 1, 1, 1));
        CHECK(avrKernelMadrsIn(&SRLDSP_TRANSFORM, n, n - 1, 2) == GEO2_MADRS_IN(n - 1, 2));
        CHECK(avrKernelMadrsOut(&SRLDSP_TRANSFORM, n, n - 1, 1) == GEO2_MADRS_OUT(n, n - 1, 1));
    }
    printf("preamble and slot layout match avr_geo2 for 1 to 5 lanes\n");
}

int main(void)
{
    test_matches_geometry();
    const Case cases[] = {
        { &SRLDSP_TRANSFORM, ref_transform, 12, 0 },
        { &SRLDSP_LIGHT, ref_light, 0, 4 },
        { &SRLDSP_SCALE_BIAS, ref_scale_bias, 2, 0 },
        { &SRLDSP_LERP, ref_lerp, 0, 2 },
        { &SRLDSP_HALF, ref_half, 0, 0 },
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const AvrKernel *k = cases[i].k;
        const char *why;
        int max = avrKernelMaxLanes(k, &why);
        printf("%s: up to %d lanes (%s)\n", k->name, max, why);
        CHECK(max >= 1);
        static const int ns[] = { 1, 9, 100 };
        for (unsigned j = 0; j < sizeof ns / sizeof ns[0]; j++) {
            CHECK(run_case(&cases[i], 1, ns[j], (int)j) == 0);
            CHECK(run_case(&cases[i], max, ns[j], (int)j + 3) == 0);
        }
        AvrKernelLayout l;
        CHECK(avrKernelLayout(k, max + 1, &l) == AVR_KERNEL_ERR_LANES);
    }
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("all passed\n");
    return 0;
}
