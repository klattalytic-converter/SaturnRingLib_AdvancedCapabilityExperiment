// Writes avr's geometry program (engine 2) for n streams as an EXB image, so srldspc can round-trip it.
// gcc -std=c11 -I../../avr/src -I../../avr/INC dump_geo.c ../../avr/src/avr_geo2.c ../../avr/src/avr_dsp_program.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "avr_geo2.h"

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: dump_geo N out.exb\n");
        return 2;
    }
    int n = atoi(argv[1]);
    uint64_t mpro[DSP_TOTAL_STEPS];
    int16_t coef[DSP_COEF_COUNT];
    uint16_t madrs[DSP_MADRS_COUNT];
    memset(mpro, 0, sizeof mpro);
    memset(coef, 0, sizeof coef);
    memset(madrs, 0, sizeof madrs);
    dsp_geo2_build(mpro, 0, n);
    dsp_geo2_coef(coef, n);
    for (int i = 0; i < DSP_MADRS_COUNT; i++)
        madrs[i] = (uint16_t)(0x100 + i);

    uint8_t img[1344];
    memset(img, 0, sizeof img);
    snprintf((char *)img, 32, "avr geo2 %d streams", n);
    for (int i = 0; i < DSP_COEF_COUNT; i++) {
        img[64 + i * 2] = (uint8_t)((uint16_t)coef[i] >> 8);
        img[65 + i * 2] = (uint8_t)coef[i];
    }
    for (int i = 0; i < DSP_MADRS_COUNT; i++) {
        img[192 + i * 2] = (uint8_t)(madrs[i] >> 8);
        img[193 + i * 2] = (uint8_t)madrs[i];
    }
    for (int i = 0; i < DSP_TOTAL_STEPS; i++)
        for (int k = 0; k < 8; k++)
            img[320 + i * 8 + k] = (uint8_t)(mpro[i] >> (56 - 8 * k));
    FILE *f = fopen(argv[2], "wb");
    if (!f || fwrite(img, 1, sizeof img, f) != sizeof img)
        return 1;
    fclose(f);
    return 0;
}
