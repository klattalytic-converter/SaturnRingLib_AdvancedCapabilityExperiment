// Host test of the DSP program merge and validation. No Saturn hardware involved.
// gcc -std=c11 -Wall -DAVR_RING_RBL=2 -I../src -I../INC host_dsp_user_test.c ../src/avr_dsp_program.c ../src/avr_dsp_user.c
#include <stdio.h>
#include <string.h>
#include "avr_dsp_program.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

// FNV-1a of mpro, coef and madrs(slen 1) from the code before the free-steps change (AVR_RING_RBL 2, little-endian host).
#define GOLDEN_DEFAULT 0x8174eb02u

static uint32_t fnv(uint32_t h, const void *p, size_t n)
{
    const unsigned char *c = p;
    while (n--) { h ^= *c++; h *= 16777619u; }
    return h;
}

static uint64_t user[DSP_TOTAL_STEPS];

static int check_one(int first, int step, uint64_t w, int *bad)
{
    AvrDspConfig cfg = { first, user, 0 };
    memset(user, 0, sizeof user);
    user[step] = w;
    return avrDspValidate(&cfg, bad);
}

int main(void)
{
    uint64_t def[DSP_TOTAL_STEPS], m[DSP_TOTAL_STEPS];
    int16_t defc[DSP_COEF_COUNT], c[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];
    int bad;

    // Default path is unchanged.
    CHECK(dsp_build_program(def, defc, 0) == AVR_DSP_OK);
    dsp_build_madrs(madrs, 1, 0);
    uint32_t h = fnv(2166136261u, def, sizeof def);
    h = fnv(h, defc, sizeof defc);
    h = fnv(h, madrs, sizeof madrs);
    CHECK(h == GOLDEN_DEFAULT);

    // AVR resource use: steps 0..103, COEF 0..59, MADRS 0..30, no TEMP/EFREG/FRC/Y/ADRS writes, YSEL COEF only.
    for (int s = 0; s < DSP_TOTAL_STEPS; s++) {
        uint64_t w = def[s];
        CHECK(s < AVR_DSP_AVR_STEPS || w == 0);
        CHECK(!(w & (DSP_TWT | DSP_EWT | DSP_FRCL | DSP_ADRL | DSP_YRL | DSP_ADREB)));
        if (w & DSP_XSEL) {
            CHECK(((w >> DSP_YSEL_SHIFT) & 3) == YSEL_COEF);
            CHECK(((w >> DSP_COEF_SHIFT) & 0x3F) < AVR_DSP_USER_COEF_FIRST);
            CHECK(((w >> DSP_IRA_SHIFT) & 0x3F) < 0x20);
        }
        if (w & (DSP_MRD | DSP_MWT))
            CHECK((s & 1) && ((w >> DSP_MASA_SHIFT) & 0x1F) < 31);
    }
    for (int i = AVR_DSP_USER_COEF_FIRST; i < DSP_COEF_COUNT; i++)
        CHECK(defc[i] == 0);
    for (int slen = 1; slen < 1100; slen += 97)
        for (uint32_t off = 0; off < 4000; off += 1333) {
            dsp_build_madrs(madrs, slen, off);
            CHECK(madrs[31] == 0);
        }

    // Relocation: AVR block moved by an even step count, words unchanged.
    AvrDspConfig cfg = { 24, 0, 0 };
    CHECK(dsp_build_program(m, c, &cfg) == AVR_DSP_OK);
    for (int s = 0; s < DSP_TOTAL_STEPS; s++)
        CHECK(m[s] == (s >= 24 ? def[s - 24] : 0));
    cfg.avrFirstStep = 23; CHECK(avrDspValidate(&cfg, 0) == AVR_DSP_ERR_PLACEMENT);
    cfg.avrFirstStep = 26; CHECK(avrDspValidate(&cfg, 0) == AVR_DSP_ERR_PLACEMENT);
    cfg.avrFirstStep = -2; CHECK(avrDspValidate(&cfg, 0) == AVR_DSP_ERR_PLACEMENT);

    // Sample effect: stereo comb on EXTS0/1 into EFREG0/1, TEMP as delay line.
    {
        static uint64_t fx[DSP_TOTAL_STEPS];
        const int16_t fxc[4] = { 0x4000, 0x3000, 0, 0 };
        uint64_t *p = &fx[AVR_DSP_AVR_STEPS];
        p[0] = AVR_DSP_XSEL | AVR_DSP_IRA(AVR_DSP_IRA_EXTS(0)) | AVR_DSP_YSEL(AVR_DSP_YSEL_COEF) | AVR_DSP_COEF(60) | AVR_DSP_ZERO;
        p[1] = AVR_DSP_TRA(48) | AVR_DSP_YSEL(AVR_DSP_YSEL_COEF) | AVR_DSP_COEF(61) | AVR_DSP_BSEL;
        p[2] = AVR_DSP_EWT | AVR_DSP_EWA(0) | AVR_DSP_TWT | AVR_DSP_TWA(0) |
               AVR_DSP_XSEL | AVR_DSP_IRA(AVR_DSP_IRA_EXTS(1)) | AVR_DSP_YSEL(AVR_DSP_YSEL_COEF) | AVR_DSP_COEF(60) | AVR_DSP_ZERO;
        p[3] = AVR_DSP_TRA(64 + 48) | AVR_DSP_YSEL(AVR_DSP_YSEL_COEF) | AVR_DSP_COEF(61) | AVR_DSP_BSEL;
        p[4] = AVR_DSP_EWT | AVR_DSP_EWA(1) | AVR_DSP_TWT | AVR_DSP_TWA(64);
        AvrDspConfig fc = { 0, fx, fxc };
        CHECK(avrDspValidate(&fc, &bad) == AVR_DSP_OK && bad == -1);
        CHECK(dsp_build_program(m, c, &fc) == AVR_DSP_OK);
        for (int s = 0; s < DSP_TOTAL_STEPS; s++)
            CHECK(m[s] == (def[s] | fx[s]));
        CHECK(memcmp(c, defc, AVR_DSP_USER_COEF_FIRST * sizeof c[0]) == 0);
        CHECK(c[60] == 0x4000 && c[61] == 0x3000 && c[62] == 0 && c[63] == 0);

        // Same effect with AVR moved to 24: effect in steps 0..4, boundary step is 0.
        static uint64_t fx2[DSP_TOTAL_STEPS];
        memcpy(fx2, p, 5 * sizeof fx2[0]);
        AvrDspConfig fc2 = { 24, fx2, fxc };
        CHECK(dsp_build_program(m, c, &fc2) == AVR_DSP_OK);
        CHECK(m[0] == p[0] && m[4] == p[4] && m[24 + 1] == def[1]);
    }

    // Each rule, with the step it reports.
    uint64_t ok = AVR_DSP_XSEL | AVR_DSP_IRA(0x30) | AVR_DSP_YSEL(1) | AVR_DSP_COEF(62) | AVR_DSP_ZERO;
    CHECK(check_one(0, 104, ok, &bad) == AVR_DSP_OK);
    CHECK(check_one(0, 103, ok, &bad) == AVR_DSP_ERR_OVERLAP && bad == 103);
    CHECK(check_one(24, 23, ok, &bad) == AVR_DSP_OK);
    CHECK(check_one(24, 24, ok, &bad) == AVR_DSP_ERR_OVERLAP && bad == 24);
    CHECK(check_one(0, 0, ok, &bad) == AVR_DSP_ERR_OVERLAP && bad == 0);
    CHECK(check_one(0, 105, ok | DSP_MRD, &bad) == AVR_DSP_ERR_MEMORY && bad == 105);
    CHECK(check_one(0, 105, ok | DSP_MWT, &bad) == AVR_DSP_ERR_MEMORY);
    CHECK(check_one(0, 106, ok | DSP_IWT, &bad) == AVR_DSP_ERR_MEMORY);
    CHECK(check_one(0, 110, (ok & ~AVR_DSP_COEF(0x3F)) | AVR_DSP_COEF(59), &bad) == AVR_DSP_ERR_COEF && bad == 110);
    CHECK(check_one(0, 110, AVR_DSP_YSEL(0) | AVR_DSP_COEF(5) | AVR_DSP_ZERO, &bad) == AVR_DSP_OK);
    CHECK(check_one(0, 104, AVR_DSP_EWT, &bad) == AVR_DSP_ERR_BOUNDARY && bad == 104);
    CHECK(check_one(0, 104, AVR_DSP_TWT, &bad) == AVR_DSP_ERR_BOUNDARY);
    CHECK(check_one(0, 104, AVR_DSP_FRCL, &bad) == AVR_DSP_ERR_BOUNDARY);
    CHECK(check_one(0, 104, AVR_DSP_ADRL, &bad) == AVR_DSP_ERR_BOUNDARY);
    CHECK(check_one(0, 104, (ok & ~AVR_DSP_ZERO) | AVR_DSP_BSEL, &bad) == AVR_DSP_ERR_BOUNDARY);
    CHECK(check_one(0, 104, ok | AVR_DSP_BSEL, &bad) == AVR_DSP_OK);
    CHECK(check_one(0, 105, AVR_DSP_EWT | AVR_DSP_BSEL, &bad) == AVR_DSP_OK);
    CHECK(check_one(24, 0, AVR_DSP_EWT, &bad) == AVR_DSP_ERR_BOUNDARY && bad == 0);
    CHECK(check_one(24, 1, AVR_DSP_EWT, &bad) == AVR_DSP_OK);
    CHECK(check_one(0, 120, ok | ((uint64_t)1 << 63), &bad) == AVR_DSP_ERR_FIELD);
    CHECK(check_one(0, 120, ok | ((uint64_t)1 << 44), &bad) == AVR_DSP_ERR_FIELD);
    CHECK(check_one(0, 120, (ok & ~AVR_DSP_IRA(0x3F)) | AVR_DSP_IRA(0x32), &bad) == AVR_DSP_ERR_FIELD);
    CHECK(check_one(0, 120, (ok & ~AVR_DSP_IRA(0x3F)) | AVR_DSP_IRA(0x05), &bad) == AVR_DSP_OK);
    CHECK(avrDspValidate(0, &bad) == AVR_DSP_OK);

    // A failed merge leaves the caller with an error, not a half-built program.
    AvrDspConfig badcfg = { 1, 0, 0 };
    CHECK(dsp_build_program(m, c, &badcfg) == AVR_DSP_ERR_PLACEMENT);

    printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
    return failures != 0;
}
