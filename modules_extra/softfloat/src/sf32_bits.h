#pragma once
#include <stdint.h>

#define SF32_SIGN 0x80000000u
#define SF32_INF  0x7F800000u
#define SF32_QUIET 0x00400000u
#define SF32_DEFAULT_NAN 0xFFC00000u

static inline uint32_t sf32_bits(float f) { uint32_t u; __builtin_memcpy(&u, &f, 4); return u; }
static inline float sf32_float(uint32_t u) { float f; __builtin_memcpy(&f, &u, 4); return f; }

static inline int32_t sf32_exp(uint32_t u) { return (u >> 23) & 0xFF; }
static inline uint32_t sf32_frac(uint32_t u) { return u & 0x007FFFFFu; }
static inline uint32_t sf32_pack(uint32_t sign, int32_t exp, uint32_t sig) { return sign + ((uint32_t)exp << 23) + sig; }

static inline int sf32_is_nan(uint32_t u) { return (u & 0x7FFFFFFFu) > SF32_INF; }
