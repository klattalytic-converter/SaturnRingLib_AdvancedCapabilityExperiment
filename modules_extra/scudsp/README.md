# scudsp

Build-time choice of fixed-point format for 3D math that would otherwise use floats, plus the place where the SCU-DSP
tooling will live (assembler wrapper, readable DSP language, simulator tests). This first version has the format option
and a C++ header.

## Pick a format

In the project makefile:

```
MODULES_EXTRA = scudsp
SRL_FIXED_FORMAT = 16.16
```

Integer bits and fraction bits always add up to 32. The allowed values, with the default first:

| Format | Range | Step | Use it for |
| --- | --- | --- | --- |
| 16.16 (default) | ±32768 | 0.000015 | general 3D work |
| 24.8 | ±8,388,608 | 0.0039 | large worlds, coarse detail |
| 28.4 | ±134,217,728 | 0.0625 | very large coordinates |
| 30.2 | ±536,870,912 | 0.25 | counters and indices |
| 8.24 | ±128 | 0.00000006 | normals, small offsets |
| 4.28 | ±8 | 0.000000004 | rotation matrices, dot products of unit vectors |
| 2.30 | ±2 | 0.0000000009 | sine/cosine tables, unit-length results |

`Q16_16`, `16.16` and `Q16.16` mean the same thing. Any other value stops the build with a message.

The format reaches your code as `SCUDSP_FIXED_FRAC_BITS` (a compiler define) and as the make variable
`SCUDSP_FRAC_BITS`, so an assembly build step can use the same value.

## C++

```cpp
#include <scudsp/fixed.hpp>
using namespace SRL::ScuDsp::Fixed;

Raw speed = FromDouble(1.5);          // constants only: the SH-2 has no FPU
Raw next  = Mul(speed, FromInt(3));
```

`Mul` and `Div` use 64-bit intermediates. `Div` is slow on the SH-2. Values that do not fit wrap, like on the SCU-DSP.

## Tests

`tests/test_fixed.cpp` runs on a host. CI builds and runs it once per format.
