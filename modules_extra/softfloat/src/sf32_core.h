// SRL softfloat module, MIT licence. Routine structure follows Berkeley SoftFloat 3 (BSD-3-Clause); see ../LICENSE.txt.
#include "sf32.h"
#include "sf32_bits.h"

static inline uint32_t sf32_propagate_nan(uint32_t a, uint32_t b)
{
    return (sf32_is_nan(a) ? a : b) | SF32_QUIET;
}

static inline uint32_t sf32_normalize(uint32_t x, int32_t* shift)
{
    int32_t n = 0;
    if (!(x & 0xFFFF0000u)) { n += 16; x <<= 16; }
    if (!(x & 0xFF000000u)) { n += 8; x <<= 8; }
    if (!(x & 0xF0000000u)) { n += 4; x <<= 4; }
    if (!(x & 0xC0000000u)) { n += 2; x <<= 2; }
    if (!(x & 0x80000000u)) { n += 1; x <<= 1; }
    *shift = n;
    return x;
}

static inline uint32_t sf32_shift_right_jam(uint32_t a, int32_t dist)
{
    if (dist < 31)
        return (a >> dist) | ((a << (-dist & 31)) != 0);
    return a != 0;
}

static inline uint32_t sf32_udiv64_32(uint32_t hi, uint32_t lo, uint32_t d)
{
#if defined(__sh__)
    // SH-2 64/32 divide: div0u, then 32 rotcl/div1 steps. Needs hi < d. Returns only the quotient (lo).
    // Does not use DIVU (0xFFFFFF00), so it is safe in interrupts and on the slave CPU.
    __asm__(
        "div0u\n\t"
        ".rept 32\n\t"
        "rotcl %1\n\t"
        "div1 %2,%0\n\t"
        ".endr\n\t"
        "rotcl %1"
        : "+r"(hi), "+r"(lo)
        : "r"(d)
        : "t");
    return lo;
#else
    return (uint32_t)((((uint64_t)hi << 32) | lo) / d);
#endif
}

// sig has the integer bit at 30 and 7 round bits below it. exp is biased-1, because sf32_pack
// adds the hidden 1 (bit 23) into the exponent field. A rounding carry out of the fraction bumps the exponent.
static uint32_t sf32_round_pack(uint32_t sign, int32_t exp, uint32_t sig)
{
    if ((uint32_t)exp >= 0xFD)
    {
        if (exp < 0)
        {
            sig = sf32_shift_right_jam(sig, -exp);
            exp = 0;
        }
        else if (exp > 0xFD || sig + 0x40 >= 0x80000000u)
        {
            return sign | SF32_INF;
        }
    }

    uint32_t round_bits = sig & 0x7F;
    sig = (sig + 0x40) >> 7;
    if (round_bits == 0x40)
        sig &= ~1u;
    if (!sig)
        exp = 0;
    return sf32_pack(sign, exp, sig);
}

static uint32_t sf32_norm_round_pack(uint32_t sign, int32_t exp, uint32_t sig)
{
    int32_t shift;
    uint32_t norm = sf32_normalize(sig, &shift) >> 1;
    shift -= 1;
    exp -= shift;
    // Fast path: shift >= 7 leaves the 7 round bits zero, so the value packs without rounding.
    if (shift >= 7 && (uint32_t)exp < 0xFD)
        return sf32_pack(sign, sig ? exp : 0, norm >> 7);
    return sf32_round_pack(sign, exp, norm);
}

static uint32_t sf32_add_mags(uint32_t a, uint32_t b)
{
    uint32_t sign = a & SF32_SIGN;
    int32_t exp_a = sf32_exp(a);
    int32_t exp_b = sf32_exp(b);
    uint32_t sig_a = sf32_frac(a);
    uint32_t sig_b = sf32_frac(b);
    int32_t exp_diff = exp_a - exp_b;
    int32_t exp_z;
    uint32_t sig_z;

    if (!exp_diff)
    {
        // Both exponents 0 (subnormal): adding the bit patterns is exact.
        // A carry into bit 23 enters the normal range.
        if (!exp_a)
            return a + sig_b;
        if (exp_a == 0xFF)
            return (sig_a | sig_b) ? sf32_propagate_nan(a, b) : a;
        exp_z = exp_a;
        sig_z = 0x01000000u + sig_a + sig_b;
        if (!(sig_z & 1) && exp_z < 0xFE)
            return sf32_pack(sign, exp_z, sig_z >> 1);
        sig_z <<= 6;
    }
    else
    {
        sig_a <<= 6;
        sig_b <<= 6;
        if (exp_diff < 0)
        {
            if (exp_b == 0xFF)
                return sig_b ? sf32_propagate_nan(a, b) : (sign | SF32_INF);
            exp_z = exp_b;
            sig_a += exp_a ? 0x20000000u : sig_a;
            sig_a = sf32_shift_right_jam(sig_a, -exp_diff);
        }
        else
        {
            if (exp_a == 0xFF)
                return sig_a ? sf32_propagate_nan(a, b) : a;
            exp_z = exp_a;
            sig_b += exp_b ? 0x20000000u : sig_b;
            sig_b = sf32_shift_right_jam(sig_b, exp_diff);
        }
        sig_z = 0x20000000u + sig_a + sig_b;
        if (sig_z < 0x40000000u)
        {
            --exp_z;
            sig_z <<= 1;
        }
    }
    return sf32_round_pack(sign, exp_z, sig_z);
}

static uint32_t sf32_sub_mags(uint32_t a, uint32_t b)
{
    uint32_t sign = a & SF32_SIGN;
    int32_t exp_a = sf32_exp(a);
    int32_t exp_b = sf32_exp(b);
    uint32_t sig_a = sf32_frac(a);
    uint32_t sig_b = sf32_frac(b);
    int32_t exp_diff = exp_a - exp_b;

    if (!exp_diff)
    {
        if (exp_a == 0xFF)
            return (sig_a | sig_b) ? sf32_propagate_nan(a, b) : SF32_DEFAULT_NAN;
        int32_t sig_diff = (int32_t)sig_a - (int32_t)sig_b;
        if (!sig_diff)
            return 0;
        if (exp_a)
            --exp_a;
        if (sig_diff < 0)
        {
            sign ^= SF32_SIGN;
            sig_diff = -sig_diff;
        }
        int32_t shift;
        uint32_t norm = sf32_normalize((uint32_t)sig_diff, &shift);
        shift -= 8;
        int32_t exp_z = exp_a - shift;
        if (exp_z < 0)
        {
            shift = exp_a;
            exp_z = 0;
            norm = (uint32_t)sig_diff << shift;
        }
        else
        {
            norm >>= 8;
        }
        return sf32_pack(sign, exp_z, norm);
    }

    int32_t exp_z;
    uint32_t sig_x, sig_y;
    sig_a <<= 7;
    sig_b <<= 7;
    if (exp_diff < 0)
    {
        sign ^= SF32_SIGN;
        if (exp_b == 0xFF)
            return sig_b ? sf32_propagate_nan(a, b) : (sign | SF32_INF);
        exp_z = exp_b - 1;
        sig_x = sig_b | 0x40000000u;
        sig_y = sig_a + (exp_a ? 0x40000000u : sig_a);
        exp_diff = -exp_diff;
    }
    else
    {
        if (exp_a == 0xFF)
            return sig_a ? sf32_propagate_nan(a, b) : a;
        exp_z = exp_a - 1;
        sig_x = sig_a | 0x40000000u;
        sig_y = sig_b + (exp_b ? 0x40000000u : sig_b);
    }
    return sf32_norm_round_pack(sign, exp_z, sig_x - sf32_shift_right_jam(sig_y, exp_diff));
}

float sf32_add(float fa, float fb)
{
    uint32_t a = sf32_bits(fa), b = sf32_bits(fb);
    return sf32_float(((a ^ b) & SF32_SIGN) ? sf32_sub_mags(a, b) : sf32_add_mags(a, b));
}

float sf32_sub(float fa, float fb)
{
    uint32_t a = sf32_bits(fa), b = sf32_bits(fb);
    return sf32_float(((a ^ b) & SF32_SIGN) ? sf32_add_mags(a, b ^ SF32_SIGN) : sf32_sub_mags(a, b ^ SF32_SIGN));
}

static inline uint32_t sf32_norm_subnormal(uint32_t sig, int32_t* exp)
{
    int32_t shift;
    sf32_normalize(sig, &shift);
    shift -= 8;
    *exp = 1 - shift;
    return sig << shift;
}

float sf32_mul(float fa, float fb)
{
    uint32_t a = sf32_bits(fa), b = sf32_bits(fb);
    uint32_t sign = (a ^ b) & SF32_SIGN;
    int32_t exp_a = sf32_exp(a);
    int32_t exp_b = sf32_exp(b);
    uint32_t sig_a = sf32_frac(a);
    uint32_t sig_b = sf32_frac(b);

    if (exp_a == 0xFF)
    {
        if (sig_a || (exp_b == 0xFF && sig_b))
            return sf32_float(sf32_propagate_nan(a, b));
        return sf32_float((exp_b | sig_b) ? (sign | SF32_INF) : SF32_DEFAULT_NAN);
    }
    if (exp_b == 0xFF)
    {
        if (sig_b)
            return sf32_float(sf32_propagate_nan(a, b));
        return sf32_float((exp_a | sig_a) ? (sign | SF32_INF) : SF32_DEFAULT_NAN);
    }
    if (!exp_a)
    {
        if (!sig_a)
            return sf32_float(sign);
        sig_a = sf32_norm_subnormal(sig_a, &exp_a);
    }
    if (!exp_b)
    {
        if (!sig_b)
            return sf32_float(sign);
        sig_b = sf32_norm_subnormal(sig_b, &exp_b);
    }

    int32_t exp_z = exp_a + exp_b - 0x7F;
    sig_a = (sig_a | 0x00800000u) << 7;
    sig_b = (sig_b | 0x00800000u) << 8;
    uint64_t product = (uint64_t)sig_a * sig_b;
    uint32_t sig_z = (uint32_t)(product >> 32) | ((uint32_t)product != 0);
    if (sig_z < 0x40000000u)
    {
        --exp_z;
        sig_z <<= 1;
    }
    return sf32_float(sf32_round_pack(sign, exp_z, sig_z));
}

float sf32_div(float fa, float fb)
{
    uint32_t a = sf32_bits(fa), b = sf32_bits(fb);
    uint32_t sign = (a ^ b) & SF32_SIGN;
    int32_t exp_a = sf32_exp(a);
    int32_t exp_b = sf32_exp(b);
    uint32_t sig_a = sf32_frac(a);
    uint32_t sig_b = sf32_frac(b);

    if (exp_a == 0xFF)
    {
        if (sig_a)
            return sf32_float(sf32_propagate_nan(a, b));
        if (exp_b == 0xFF)
            return sf32_float(sig_b ? sf32_propagate_nan(a, b) : SF32_DEFAULT_NAN);
        return sf32_float(sign | SF32_INF);
    }
    if (exp_b == 0xFF)
        return sf32_float(sig_b ? sf32_propagate_nan(a, b) : sign);
    if (!exp_b)
    {
        if (!sig_b)
            return sf32_float((exp_a | sig_a) ? (sign | SF32_INF) : SF32_DEFAULT_NAN);
        sig_b = sf32_norm_subnormal(sig_b, &exp_b);
    }
    if (!exp_a)
    {
        if (!sig_a)
            return sf32_float(sign);
        sig_a = sf32_norm_subnormal(sig_a, &exp_a);
    }

    int32_t exp_z = exp_a - exp_b + 0x7E;
    sig_a |= 0x00800000u;
    sig_b |= 0x00800000u;
    uint32_t hi, lo;
    // Shift the 64-bit dividend (hi:lo) so the quotient's integer bit lands at bit 30.
    if (sig_a < sig_b)
    {
        --exp_z;
        hi = sig_a >> 1;
        lo = sig_a << 31;
    }
    else
    {
        hi = sig_a >> 2;
        lo = sig_a << 30;
    }
    uint32_t sig_z = sf32_udiv64_32(hi, lo, sig_b);
    // Sticky bit, only needed when the low 6 quotient bits are zero. The remainder is below 2^24,
    // so the low 32 bits of the product decide whether it is zero.
    if (!(sig_z & 0x3F))
        sig_z |= (lo != sig_z * sig_b);
    return sf32_float(sf32_round_pack(sign, exp_z, sig_z));
}

float sf32_sqrt(float fa)
{
    uint32_t a = sf32_bits(fa);
    int32_t exp = sf32_exp(a);
    uint32_t sig = sf32_frac(a);

    if (exp == 0xFF)
    {
        if (sig)
            return sf32_float(a | SF32_QUIET);
        return sf32_float((a & SF32_SIGN) ? SF32_DEFAULT_NAN : a);
    }
    if (a & SF32_SIGN)
        return sf32_float((exp | sig) ? SF32_DEFAULT_NAN : a);
    if (!exp)
    {
        if (!sig)
            return fa;
        sig = sf32_norm_subnormal(sig, &exp);
    }

    int32_t e = exp - 0x7F;
    uint32_t radicand = sig | 0x00800000u;
    if (e & 1)
        radicand <<= 1;
    radicand <<= 7;

    uint32_t rem = 0, root = 0;
    // Digit-by-digit root: 2 radicand bits per step, 26 steps, starting from the pair at bits 31..30.
    for (int i = 0; i < 26; i++)
    {
        rem = (rem << 2) | (radicand >> 30);
        radicand <<= 2;
        root <<= 1;
        uint32_t trial = (root << 1) | 1;
        if (rem >= trial)
        {
            rem -= trial;
            root |= 1;
        }
    }
    return sf32_float(sf32_round_pack(0, (e >> 1) + 0x7E, (root << 5) | (rem != 0)));
}

int sf32_compare(float fa, float fb)
{
    uint32_t a = sf32_bits(fa), b = sf32_bits(fb);
    if (sf32_is_nan(a) || sf32_is_nan(b))
        return 2;
    if (a == b || !((a | b) & 0x7FFFFFFFu))
        return 0;
    if ((a ^ b) & SF32_SIGN)
        return (a & SF32_SIGN) ? -1 : 1;
    int less = (a < b) ^ ((a & SF32_SIGN) != 0);
    return less ? -1 : 1;
}

float sf32_from_int(int32_t i)
{
    uint32_t sign = (uint32_t)i & SF32_SIGN;
    if (!(i & 0x7FFFFFFF))
        return sf32_float(sign ? 0xCF000000u : 0);
    uint32_t abs = sign ? 0u - (uint32_t)i : (uint32_t)i;
    // 0x9C = 127 + 30 - 1: exponent of a top bit at 30; normalize adjusts it for smaller values.
    return sf32_float(sf32_norm_round_pack(sign, 0x9C, abs));
}

float sf32_from_uint(uint32_t u)
{
    if (!u)
        return sf32_float(0);
    if (u & 0x80000000u)
        // Top bit is at 31: shift right by 1 with the sticky bit kept in bit 0. 0x9D = 127 + 31 - 1 matches that.
        return sf32_float(sf32_round_pack(0, 0x9D, (u >> 1) | (u & 1)));
    return sf32_float(sf32_norm_round_pack(0, 0x9C, u));
}

int32_t sf32_to_int(float fa)
{
    uint32_t a = sf32_bits(fa);
    int32_t exp = sf32_exp(a);
    int32_t shift = 0x9E - exp;
    if (shift >= 32)
        return 0;
    if (shift <= 0)
    {
        if (sf32_is_nan(a))
            return 0;
        return (a & SF32_SIGN) ? INT32_MIN : INT32_MAX;
    }
    // Sets the hidden bit and drops sign and exponent in one shift. The 0x9E - exp shift
    // computed above then leaves the integer part.
    uint32_t mag = ((a | 0x00800000u) << 8) >> shift;
    return (a & SF32_SIGN) ? -(int32_t)mag : (int32_t)mag;
}

uint32_t sf32_to_uint(float fa)
{
    uint32_t a = sf32_bits(fa);
    int32_t exp = sf32_exp(a);
    int32_t shift = 0x9E - exp;
    if (shift >= 32)
        return 0;
    if (a & SF32_SIGN)
        return 0;
    if (shift < 0)
        return sf32_is_nan(a) ? 0 : 0xFFFFFFFFu;
    return ((a | 0x00800000u) << 8) >> shift;
}

int32_t sf32_to_fxp(float fa)
{
    uint32_t a = sf32_bits(fa);
    int32_t exp = sf32_exp(a);
    int32_t shift = 0x8E - exp;
    if (shift >= 32)
        return 0;
    if (shift <= 0)
    {
        if (sf32_is_nan(a))
            return 0;
        return (a & SF32_SIGN) ? INT32_MIN : INT32_MAX;
    }
    uint32_t mag = ((a | 0x00800000u) << 8) >> shift;
    return (a & SF32_SIGN) ? -(int32_t)mag : (int32_t)mag;
}

float sf32_from_fxp(int32_t raw)
{
    uint32_t sign = (uint32_t)raw & SF32_SIGN;
    if (!(raw & 0x7FFFFFFF))
        return sf32_float(sign ? 0xC7000000u : 0);
    uint32_t abs = sign ? 0u - (uint32_t)raw : (uint32_t)raw;
    return sf32_float(sf32_norm_round_pack(sign, 0x8C, abs));
}
