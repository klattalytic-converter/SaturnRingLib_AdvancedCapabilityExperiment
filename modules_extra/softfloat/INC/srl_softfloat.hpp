#pragma once

#include <srl_base.hpp>
#include <bit>
#include "sf32.h"

namespace SRL::SoftFloat
{
    inline float Sqrt(float value) { return sf32_sqrt(value); }

    inline Math::Types::Fxp ToFxp(float value) { return Math::Types::Fxp::BuildRaw(sf32_to_fxp(value)); }

    inline float FromFxp(Math::Types::Fxp value) { return sf32_from_fxp(value.RawValue()); }

    inline int32_t ToInt(float value) { return sf32_to_int(value); }

    inline float FromInt(int32_t value) { return sf32_from_int(value); }

    constexpr uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

    constexpr float FromBits(uint32_t bits) { return std::bit_cast<float>(bits); }

    constexpr float Abs(float value) { return FromBits(Bits(value) & 0x7FFFFFFFu); }

    constexpr float Negate(float value) { return FromBits(Bits(value) ^ 0x80000000u); }

    constexpr float CopySign(float magnitude, float sign)
    {
        return FromBits((Bits(magnitude) & 0x7FFFFFFFu) | (Bits(sign) & 0x80000000u));
    }

    constexpr bool IsNaN(float value) { return (Bits(value) & 0x7FFFFFFFu) > 0x7F800000u; }

    constexpr bool IsInf(float value) { return (Bits(value) & 0x7FFFFFFFu) == 0x7F800000u; }

    constexpr bool IsFinite(float value) { return (Bits(value) & 0x7F800000u) != 0x7F800000u; }

    inline int Format(char* buffer, int size, float value, int decimals = 3)
    {
        return sf32_format(buffer, size, value, decimals);
    }


    struct Text
    {
        char Buffer[24];

        explicit Text(float value, int decimals = 3) { sf32_format(Buffer, sizeof(Buffer), value, decimals); }

        const char* c_str() const { return Buffer; }

        operator const char*() const { return Buffer; }
    };
}
