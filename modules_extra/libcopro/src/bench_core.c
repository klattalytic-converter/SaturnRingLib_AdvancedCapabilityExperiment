/* The benchmark kernel, shared by the SH-1 module and the SH-2 demo. See bench_core.h. */
#include "bench_core.h"

/* 16 x 16 -> 32 bit multiply. The SH-1 has no 32 x 32 multiply, only this one, and the SH-2 runs it
 * as the same muls.w instruction, so the two chips run the same arithmetic. */
#define MUL16(a, b) ((int32_t)(int16_t)(a) * (int16_t)(b))
/* Shift right keeping the sign, in a form the SH-1's compiler turns into plain shifts (a signed
 * ">>" by a constant calls a library function on the SH-1 for most shift counts). */
#define ASR12(v) ((int32_t)((((uint32_t)(v) + 0x80000000u) >> 12) - (0x80000000u >> 12)))

uint32_t bench_transform(const int16_t *vertex, const int16_t matrix[9], int n, uint32_t acc)
{
        int16_t m0 = matrix[0], m1 = matrix[1], m2 = matrix[2];
        int16_t m3 = matrix[3], m4 = matrix[4], m5 = matrix[5];
        int16_t m6 = matrix[6], m7 = matrix[7], m8 = matrix[8];
        int i;

        for (i = 0; i < n; i++) {
                int16_t x = vertex[0], y = vertex[1], z = vertex[2];
                int32_t a = MUL16(x, m0) + MUL16(y, m1) + MUL16(z, m2);
                int32_t b = MUL16(x, m3) + MUL16(y, m4) + MUL16(z, m5);
                int32_t c = MUL16(x, m6) + MUL16(y, m7) + MUL16(z, m8);

                acc += (uint32_t)ASR12(a) + ((uint32_t)ASR12(b) << 8) + ((uint32_t)ASR12(c) << 16);
                vertex += 3;
        }
        return acc;
}
