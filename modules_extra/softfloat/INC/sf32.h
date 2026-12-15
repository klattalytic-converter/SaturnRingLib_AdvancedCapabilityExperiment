#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

float sf32_add(float a, float b);
float sf32_sub(float a, float b);
float sf32_mul(float a, float b);
float sf32_div(float a, float b);
float sf32_sqrt(float a);
int sf32_compare(float a, float b);

float sf32_from_int(int32_t i);
float sf32_from_uint(uint32_t u);
int32_t sf32_to_int(float a);
uint32_t sf32_to_uint(float a);

int32_t sf32_to_fxp(float a);
float sf32_from_fxp(int32_t raw);

int sf32_format(char* buffer, int size, float value, int decimals);

#ifdef __cplusplus
}
#endif
