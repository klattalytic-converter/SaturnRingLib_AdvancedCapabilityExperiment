// Host test of geometry v2 (counter, park, any DEC) on the DSP model.
// gcc -std=c11 -Wall -Wextra -DAVR_RING_RBL=2 -I../src -I../INC avr_geo2_test.c scspdsp_sim.c ../src/avr_geo2.c ../src/avr_dsp_program.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scspdsp_sim.h"
#include "avr_geo2.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

#define RAM_WORDS (256 * 1024)
static uint16_t ram[RAM_WORDS];

#define RBP         8
#define WIN         (ram + (RBP << 12))
#define CONST_WORD  0x010
#define COUNTER_W   0x011
#define REGION0     0x800

typedef struct {
    int16_t in[GEO2_MAX_STREAMS][3][GEO2_MAX_VERTS];
    uint16_t inReg[GEO2_MAX_STREAMS][3], outReg[GEO2_MAX_STREAMS][3];
    int n, streams;
    int16_t m[GEO2_MAX_STREAMS][12];
} Batch;

static void load_dsp(ScspDsp *d, int streams)
{
    uint64_t mpro[DSP_TOTAL_STEPS];
    memset(mpro, 0, sizeof mpro);
    CHECK(dsp_geo2_build(mpro, 0, streams) == GEO2_COUNTER_STEPS + streams * GEO2_STREAM_STEPS);
    for (int i = 0; i < DSP_TOTAL_STEPS; i++)
        scspdsp_set_step(d, i, mpro[i]);
}

static void setup_batch(ScspDsp *d, Batch *b, int streams, int n, int seed)
{
    b->n = n; b->streams = streams;
    int16_t coef[DSP_COEF_COUNT];
    memset(coef, 0, sizeof coef);
    uint16_t next = REGION0;
    for (int s = 0; s < streams; s++) {
        memset(b->m[s], 0, sizeof b->m[s]);
        b->m[s][0] = (int16_t)(((s + 1 + seed) & 7) * 4096);
        b->m[s][5] = 0x4000;
        b->m[s][10] = 0x7FF8;
        b->m[s][11] = (int16_t)(16 * 128 * (s + 1));
        memcpy(&coef[COEF_IDX(s, 0, 0)], b->m[s], sizeof b->m[s]);
        for (int c = 0; c < 3; c++) {
            b->inReg[s][c] = next;  next += (uint16_t)(n + 1);
            b->outReg[s][c] = next; next += (uint16_t)(n + 1);
            for (int i = 0; i < n; i++) {
                int16_t v = (int16_t)(((s * 977 + c * 331 + i * 53 + seed * 17) % 2000) - 1000);
                b->in[s][c][i] = v;
                WIN[b->inReg[s][c] + i] = (uint16_t)v;
            }
            WIN[b->inReg[s][c] + n] = 0;
            WIN[b->outReg[s][c] + n] = 0;
        }
    }
    dsp_geo2_coef(coef);
    for (int i = 0; i < DSP_COEF_COUNT; i++)
        d->coef[i] = coef[i];
    uint16_t madrs[DSP_MADRS_COUNT];
    dsp_geo2_madrs(madrs, streams, n, (const uint16_t (*)[3])b->inReg, (const uint16_t (*)[3])b->outReg, CONST_WORD, COUNTER_W);
    memcpy(d->madrs, madrs, sizeof madrs);
}

static int worst_error(Batch *b)
{
    int worst = 0;
    for (int s = 0; s < b->streams; s++)
        for (int i = 0; i < b->n; i++) {
            int x = b->in[s][0][i], y = b->in[s][1][i], z = b->in[s][2][i];
            int ex = x * (b->m[s][0] / 4096) / 8;
            int ey = y / 2, ez = z + 16 * (s + 1);
            int gx = (int16_t)WIN[b->outReg[s][0] + i];
            int gy = (int16_t)WIN[b->outReg[s][1] + i];
            int gz = (int16_t)WIN[b->outReg[s][2] + i];
            int e = abs(gx - ex);
            if (abs(gy - ey) > e) e = abs(gy - ey);
            if (abs(gz - ez) > e) e = abs(gz - ez);
            if (e > worst) worst = e;
        }
    return worst;
}

// Starts a batch like the SH-2 would, runs samples until the counter reports done, returns the sample count (or -1).
static int run_batch(ScspDsp *d, Batch *b, int limit)
{
    WIN[COUNTER_W] = GEO2_START_WORD(b->n);
    for (int t = 1; t <= limit; t++) {
        scspdsp_step_sample(d);
        if (GEO2_DONE(WIN[COUNTER_W]))
            return t;
    }
    return -1;
}

static void test_batches(void)
{
    static ScspDsp d;
    static Batch b;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = (0 << 7) | RBP;
    WIN[CONST_WORD] = 256;
    load_dsp(&d, 5);

    static const int ns[] = { 1, 2, 17, 100, 735, 2046 };
    for (unsigned k = 0; k < sizeof ns / sizeof ns[0]; k++) {
        d.dec = (int32_t)(k * 331);        // the batch must not care where DEC is
        // large n does not fit 5 streams in the 64K-word window, so those batches use one stream
        int streams = ns[k] > 700 ? 1 : 5;
        if (streams != 5) load_dsp(&d, streams);
        setup_batch(&d, &b, streams, ns[k], (int)k);
        int t = run_batch(&d, &b, ns[k] + 10);
        int err = t < 0 ? 9999 : worst_error(&b);
        printf("n %4d streams %d: done after %d samples, worst error %d\n", ns[k], streams, t, err);
        CHECK(t == ns[k] + 1 || t == ns[k]);
        CHECK(err <= 2);
        if (streams != 5) load_dsp(&d, 5);
    }
}

// After the counter reaches the park index it must stay parked, and not touch anything but the pad word.
static void test_park_is_stable(void)
{
    static ScspDsp d;
    static Batch b;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = RBP;
    WIN[CONST_WORD] = 256;
    load_dsp(&d, 5);
    setup_batch(&d, &b, 5, 50, 3);
    CHECK(run_batch(&d, &b, 100) > 0);
    static uint16_t before[0x3000];
    memcpy(before, WIN, sizeof before);
    for (int t = 0; t < 500; t++)
        scspdsp_step_sample(&d);
    CHECK(WIN[COUNTER_W] == 0x7FFF);
    int changed = 0;
    for (int i = 0; i < 0x3000; i++)
        if (before[i] != WIN[i]) {
            changed++;
            int pad = 0;
            for (int s = 0; s < 5; s++)
                for (int c = 0; c < 3; c++)
                    if (i == b.inReg[s][c] + 50 || i == b.outReg[s][c] + 50 || i == COUNTER_W) pad = 1;
            CHECK(pad);
        }
    printf("park: %d words changed in 500 more samples, all pad words\n", changed);
}

// The SH-2 write lands between the DSP's counter read (step 3) and write (step 9): the start value is lost and the
// counter stays parked. Detect it two samples later and write again.
typedef struct { int armed; uint16_t value; } LostWrite;

static void lost_write_hook(void *ctx, ScspDsp *d, int step)
{
    LostWrite *lw = ctx;
    if (lw->armed && step == 6) {
        d->ram[(RBP << 12) + COUNTER_W] = lw->value;
        lw->armed = 0;
    }
}

static void test_lost_write(void)
{
    static ScspDsp d;
    static Batch b;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = RBP;
    WIN[CONST_WORD] = 256;
    load_dsp(&d, 5);
    setup_batch(&d, &b, 5, 40, 1);
    WIN[COUNTER_W] = 0x7FFF;               // parked from an earlier batch
    LostWrite lw = { 1, GEO2_START_WORD(40) };
    d.pre_step = lost_write_hook;
    d.hook_ctx = &lw;
    scspdsp_step_sample(&d);               // the write lands inside this sample and is overwritten
    CHECK(WIN[COUNTER_W] == 0x7FFF);
    d.pre_step = NULL;
    scspdsp_step_sample(&d);
    scspdsp_step_sample(&d);
    CHECK(GEO2_DONE(WIN[COUNTER_W]));      // still parked after 2 samples: the write was lost, so write again
    int t = run_batch(&d, &b, 60);
    printf("lost write: retry ran %d samples, worst error %d\n", t, worst_error(&b));
    CHECK(t > 0 && worst_error(&b) <= 2);
}

// A host write that lands outside the read-write window of the counter step is simply seen.
static void test_write_between_samples(void)
{
    static ScspDsp d;
    static Batch b;
    scspdsp_init(&d, ram, RAM_WORDS);
    memset(ram, 0, sizeof ram);
    d.rbc = RBP;
    WIN[CONST_WORD] = 256;
    load_dsp(&d, 5);
    setup_batch(&d, &b, 5, 64, 2);
    WIN[COUNTER_W] = 0x7FFF;
    for (int t = 0; t < 7; t++)
        scspdsp_step_sample(&d);
    int t = run_batch(&d, &b, 100);
    CHECK(t > 0 && worst_error(&b) <= 2);
}

int main(void)
{
    test_batches();
    test_park_is_stable();
    test_lost_write();
    test_write_between_samples();
    printf(failures ? "FAILED\n" : "all passed\n");
    return failures != 0;
}
