#pragma once

// Fixed-point format chosen at build time with SRL_FIXED_FORMAT (see module.mk).
// This header does not include SRL, so host tests can compile it on their own.

#include <stdint.h>

#ifndef SCUDSP_FIXED_FRAC_BITS
#define SCUDSP_FIXED_FRAC_BITS 16
#endif

namespace SRL::ScuDsp::Fixed
{
    /** @brief Number of fraction bits of the selected format */
    constexpr int FracBits = SCUDSP_FIXED_FRAC_BITS;

    /** @brief Number of integer bits, sign included */
    constexpr int IntBits = 32 - FracBits;

    static_assert(FracBits == 4 || FracBits == 28 || FracBits == 16 || FracBits == 8 || FracBits == 24 ||
                  FracBits == 2 || FracBits == 30,
                  "SCUDSP_FIXED_FRAC_BITS must be one of 4, 28, 16, 8, 24, 2, 30");

    /** @brief A raw 32-bit fixed-point value */
    using Raw = int32_t;

    /** @brief The value 1.0 */
    constexpr Raw One = Raw(1) << FracBits;

    /** @brief Largest value */
    constexpr Raw Max = INT32_MAX;

    /** @brief Smallest value */
    constexpr Raw Min = INT32_MIN;

    /** @brief Smallest step, 2^-FracBits */
    constexpr Raw Epsilon = 1;

    /** @brief Convert an integer, the caller keeps it within the integer range of the format */
    constexpr Raw FromInt(int32_t value)
    {
        return static_cast<Raw>(static_cast<uint32_t>(value) << FracBits);
    }

    /** @brief Integer part, rounded toward negative infinity */
    constexpr int32_t ToInt(Raw value)
    {
        return value >> FracBits;
    }

    /** @brief Convert a constant, rounding to nearest. Use it for constants only: the SH-2 has no FPU */
    constexpr Raw FromDouble(double value)
    {
        const double scaled = value * static_cast<double>(One);
        return static_cast<Raw>(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
    }

    /** @brief Value as a double, for tests and tools running on a host */
    constexpr double ToDouble(Raw value)
    {
        return static_cast<double>(value) / static_cast<double>(One);
    }

    /** @brief a * b, truncated toward negative infinity. Wraps like the SCU-DSP when the result does not fit */
    constexpr Raw Mul(Raw a, Raw b)
    {
        return static_cast<Raw>((static_cast<int64_t>(a) * static_cast<int64_t>(b)) >> FracBits);
    }

    /** @brief a / b, b not zero. Uses a 64-bit division, which is slow on the SH-2 */
    constexpr Raw Div(Raw a, Raw b)
    {
        return static_cast<Raw>((static_cast<int64_t>(a) << FracBits) / b);
    }
}
