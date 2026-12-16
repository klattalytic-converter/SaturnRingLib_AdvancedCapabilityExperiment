# scudsp

New choices for fixed-point numbers, especially 3D math that would usually use floats.
Should make working around the Saturn's lack of any FPU more bearable :)

This is also the place for SCU-DSP tooling (assembler wrapper, readable DSP language, simulator tests)

## Number Formatting

In the project makefile:

```
MODULES_EXTRA = scudsp
SRL_FIXED_FORMAT = 16.16
```

Integer bits and fraction bits always add up to 32. The allowed values, with the default first:

| Available Formats | Max Range | Decimal Accuracy | ? |
| --- | --- | --- | --- |
| 16.16 | ±32768 | 0.000015 | Good for general 3D |
| 24.8 | ±8,388,608 | 0.0039 | Large 3D w/ coarser details |
| 28.4 | ±134,217,728 | 0.0625 | Very large coordinates or scaling |
| 30.2 | ±536,870,912 | 0.25 | Counters & Indices |
| 8.24 | ±128 | 0.00000006 | Normals, small offsets, sound/lighting math |
| 4.28 | ±8 | 0.000000004 | Rotation matrices, unit vector's dot products |
| 2.30 | ±2 | 0.0000000009 | Sine/Cosine tables or unit-length results |

`Q16_16`, `16.16` and `Q16.16` mean the same thing. Any other value won't build, so keep that in mind.

The format will reach code as the compiler define `SCUDSP_FIXED_FRAC_BITS` and as the make variable
`SCUDSP_FRAC_BITS`
(An assembly build step can use the same value)

# C++
```cpp
#include <scudsp/fixed.hpp>
using namespace SRL::ScuDsp::Fixed;

Raw speed = FromDouble(1.5);
Raw next  = Mul(speed, FromInt(3));
```

`Mul` and `Div` use 64-bit intermediates. `Div` is really slow on the SH-2s. 
Values that do not fit will wrap same as the SCU-DSP.

## Tests

`tests/test_fixed.cpp` runs on a host. CI builds and runs it once per format.

## Assembling SCU-DSP programs

`tools/scu-dsp-asm` is buhman's assembler for SEGA-syntax SCU-DSP source (credit and licence note: `NOTICE.md`).
`tools/scudsp-asm.sh` builds it on first use (host g++ with C++20, build files in `$SCUDSP_ASM_CACHE`, default
`/tmp/scudsp-asm`) and runs it:

```
tools/scudsp-asm.sh input.asm output.bin  # raw big-endian words
tools/scudsp-asm.sh -s input.asm output.inc  # "0xXXXXXXXX, // disassembly", 1 line per-word
```

With `MODULES_EXTRA = scudsp` the make variable `SCUDSP_ASM` holds that script's path. `tests/test_asm.sh` checks the
DMAH fix and rebuilds the winder programs. `tools/sega/` has SEGA's `DSPASM.EXE` and `DSPSIM.EXE` for DOSBox.
