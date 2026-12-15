// Host test for INC/scudsp/fixed.hpp. Build and run once per format:
//   g++ -std=c++17 -I../INC -DSCUDSP_FIXED_FRAC_BITS=<n> test_fixed.cpp -o test_fixed && ./test_fixed
#include <scudsp/fixed.hpp>
#include <stdio.h>

using namespace SRL::ScuDsp::Fixed;

static int failures = 0;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

int main()
{
    static_assert(IntBits + FracBits == 32, "bits add up");
    static_assert(One == (1 << FracBits), "one");

    CHECK(ToInt(FromInt(1)) == 1);
    CHECK(ToInt(FromInt(-1)) == -1);
    CHECK(FromInt(1) == One);

    // 1.0 is representable in every format, so these hold in all of them
    CHECK(Mul(One, One) == One);
    CHECK(Mul(One, -One) == -One);
    CHECK(Div(One, One) == One);

    // 0.5 and 0.25 are representable in every format (the smallest has 2 fraction bits)
    const Raw half = FromDouble(0.5);
    CHECK(half == One / 2);
    CHECK(Mul(half, half) == One / 4);
    CHECK(Mul(half, -half) == -(One / 4));
    CHECK(FromDouble(-0.5) == -half);
    CHECK(ToDouble(FromDouble(0.25)) == 0.25);
    CHECK(ToInt(FromDouble(-0.5)) == -1);

    // 1 / 0.5 = 2 needs two integer bits plus sign, so formats with IntBits <= 2 cannot hold it
    if (IntBits > 2)
    {
        CHECK(Div(One, half) == FromInt(2));
        CHECK(Mul(FromInt(2), half) == One);
    }

    if (failures == 0)
    {
        printf("ok: %d.%d\n", IntBits, FracBits);
    }

    return failures;
}
