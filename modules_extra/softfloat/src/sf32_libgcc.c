#include "sf32_core.h"

float __addsf3(float a, float b) __attribute__((alias("sf32_add")));
float __subsf3(float a, float b) __attribute__((alias("sf32_sub")));
float __mulsf3(float a, float b) __attribute__((alias("sf32_mul")));
float __divsf3(float a, float b) __attribute__((alias("sf32_div")));
float __floatsisf(int32_t i) __attribute__((alias("sf32_from_int")));
float __floatunsisf(uint32_t u) __attribute__((alias("sf32_from_uint")));
int32_t __fixsfsi(float a) __attribute__((alias("sf32_to_int")));
uint32_t __fixunssfsi(float a) __attribute__((alias("sf32_to_uint")));
float sqrtf(float a) __attribute__((alias("sf32_sqrt")));

float __negsf2(float a)
{
    return sf32_float(sf32_bits(a) ^ SF32_SIGN);
}

// NaN: the __cmpsf2 aliases (eq, ne, lt, le) return 1; __gtsf2 and __gesf2 return -1.
int __cmpsf2(float a, float b)
{
    int c = sf32_compare(a, b);
    return c == 2 ? 1 : c;
}

int __eqsf2(float a, float b) __attribute__((alias("__cmpsf2")));
int __nesf2(float a, float b) __attribute__((alias("__cmpsf2")));
int __ltsf2(float a, float b) __attribute__((alias("__cmpsf2")));
int __lesf2(float a, float b) __attribute__((alias("__cmpsf2")));

int __gtsf2(float a, float b)
{
    int c = sf32_compare(a, b);
    return c == 2 ? -1 : c;
}

int __gesf2(float a, float b) __attribute__((alias("__gtsf2")));

int __unordsf2(float a, float b)
{
    return sf32_is_nan(sf32_bits(a)) || sf32_is_nan(sf32_bits(b));
}
