#include "sf32.h"
#include "sf32_bits.h"

static const uint32_t sf32_pow10[10] = {
    1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u, 100000000u, 1000000000u
};

typedef struct
{
    char* buffer;
    int size;
    int length;
} sf32_writer;

static void sf32_put(sf32_writer* w, char c)
{
    if (w->length < w->size - 1)
        w->buffer[w->length] = c;
    w->length++;
}

static void sf32_put_text(sf32_writer* w, const char* text)
{
    while (*text)
        sf32_put(w, *text++);
}

static void sf32_put_uint(sf32_writer* w, uint32_t value, int min_digits)
{
    char digits[10];
    int count = 0;
    do
    {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (count < min_digits)
        digits[count++] = '0';
    while (count)
        sf32_put(w, digits[--count]);
}

static void sf32_put_scientific(sf32_writer* w, uint32_t mant, int32_t exp2)
{
    uint64_t m = mant;
    int32_t exp10 = 0;
    // Doubles m in 64 bits until exp2 reaches 0. Once m reaches 2^60 it divides by 10 and counts exp10.
    // Only 7 digits are printed, so the truncation does not show.
    while (exp2 > 0)
    {
        if (m < (1ull << 60))
        {
            m <<= 1;
            exp2--;
        }
        else
        {
            m /= 10;
            exp10++;
        }
    }

    while (m >= 100000000ull)
    {
        m /= 10;
        exp10++;
    }
    if (m >= 10000000ull)
    {
        m = (m + 5) / 10;
        exp10++;
        if (m >= 10000000ull)
        {
            m /= 10;
            exp10++;
        }
    }

    uint32_t digits = (uint32_t)m;
    uint32_t lead = digits / 1000000u;
    exp10 += 6;
    sf32_put(w, (char)('0' + lead));
    sf32_put(w, '.');
    sf32_put_uint(w, digits - lead * 1000000u, 6);
    sf32_put(w, 'e');
    sf32_put(w, '+');
    sf32_put_uint(w, (uint32_t)exp10, 2);
}

static void sf32_put_fixed(sf32_writer* w, uint32_t mant, int32_t exp2, int decimals)
{
    uint32_t ip = 0;
    uint64_t frac = 0;
    if (exp2 >= 0)
    {
        ip = mant << exp2;
    }
    else if (exp2 > -64)
    {
        if (exp2 > -24)
            ip = mant >> -exp2;
        frac = (uint64_t)mant << (64 + exp2);
    }
    else if (exp2 > -88)
    {
        frac = mant >> (-64 - exp2);
    }

    uint32_t scale = sf32_pow10[decimals];
    // frac * scale as two 32x32 products, since there is no 128-bit type.
    // A tie (rem == 2^63) rounds to even.
    uint64_t lo = (uint64_t)(uint32_t)frac * scale;
    uint64_t mid = (uint64_t)(uint32_t)(frac >> 32) * scale + (lo >> 32);
    uint32_t scaled = (uint32_t)(mid >> 32);
    uint64_t rem = (mid << 32) | (uint32_t)lo;
    if (rem > 0x8000000000000000ull || (rem == 0x8000000000000000ull && ((decimals ? scaled : ip) & 1)))
        scaled++;
    if (scaled >= scale)
    {
        ip++;
        scaled -= scale;
    }

    sf32_put_uint(w, ip, 1);
    if (decimals)
    {
        sf32_put(w, '.');
        sf32_put_uint(w, scaled, decimals);
    }
}

int sf32_format(char* buffer, int size, float value, int decimals)
{
    sf32_writer w = { buffer, size, 0 };
    uint32_t u = sf32_bits(value);
    int32_t exp = sf32_exp(u);
    uint32_t mant = sf32_frac(u);

    if (decimals < 0)
        decimals = 0;
    if (decimals > 9)
        decimals = 9;

    if (sf32_is_nan(u))
    {
        sf32_put_text(&w, "nan");
    }
    else
    {
        if (u & SF32_SIGN)
            sf32_put(&w, '-');

        if (exp == 0xFF)
        {
            sf32_put_text(&w, "inf");
        }
        else
        {
            int32_t exp2 = -149;
            if (exp)
            {
                mant |= 0x00800000u;
                exp2 = exp - 150;
            }

            if (exp2 > 8)
                sf32_put_scientific(&w, mant, exp2);
            else
                sf32_put_fixed(&w, mant, exp2, decimals);
        }
    }

    if (size > 0)
        buffer[w.length < size ? w.length : size - 1] = '\0';
    return w.length;
}
