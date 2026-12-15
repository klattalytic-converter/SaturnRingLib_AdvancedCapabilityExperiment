# softfloat

IEEE-754 single-precision (binary32) arithmetic for the SH-2, which has no FPU. Written for the
Saturn: it works on the raw 32-bit patterns, uses `dmulu.l` for the 24x24-bit mantissa product
and the SH-2 `div1` step instruction for division. It does not touch the on-chip division unit
(DIVU) or any other hardware, so it can run in interrupt handlers and on the slave CPU.

Replaces the earlier `tinyfloat` module (see "Why not tinyfloat" below).

## Enable

In the project makefile, before `include $(SDK_ROOT)/shared.mk`:

    MODULES_EXTRA = softfloat
    SOFTFLOAT_REPLACE_LIBGCC = 1   # optional, 1 is the default

- `SOFTFLOAT_REPLACE_LIBGCC = 1`: the module defines the libgcc soft-float entry points
  `__addsf3 __subsf3 __mulsf3 __divsf3 __negsf2 __cmpsf2 __eqsf2 __nesf2 __ltsf2 __lesf2 __gtsf2
  __gesf2 __unordsf2 __floatsisf __floatunsisf __fixsfsi __fixunssfsi` and `sqrtf`. Every plain
  `float` expression in the project (and in other modules) then uses this code instead of libgcc's
  generic fp-bit routines. No source change is needed.
- `SOFTFLOAT_REPLACE_LIBGCC = 0`: libgcc stays in charge of `float`; only the API below is built.

`double` is not affected in either mode (it stays on libgcc).

Requirements: nothing beyond SRL. No heap, no stdio, no libm.

## API

C (`#include <sf32.h>`), usable from C and C++:

| Function | Notes |
|---|---|
| `sf32_add`, `sf32_sub`, `sf32_mul`, `sf32_div` | correctly rounded, round to nearest even |
| `sf32_sqrt` | correctly rounded |
| `sf32_compare(a, b)` | -1, 0, 1, or 2 if either is NaN; -0 == +0 |
| `sf32_from_int`, `sf32_from_uint` | rounded to nearest even |
| `sf32_to_int`, `sf32_to_uint` | truncate toward zero; out of range saturates; NaN gives 0 |
| `sf32_to_fxp(float)` | to 16.16 raw value, truncates toward zero, saturates |
| `sf32_from_fxp(int32_t raw)` | from 16.16 raw value; exact when the raw value has at most 24 significant bits, else rounded to nearest even |
| `sf32_format(buf, size, value, decimals)` | like `%.Nf` (N = 0..9) for abs(value) < 2^32, else `d.dddddde+XX`; `nan`, `inf`, `-inf`; returns the full length like `snprintf` |

C++ (`#include <srl_softfloat.hpp>`), namespace `SRL::SoftFloat`:
`Sqrt`, `ToFxp(float) -> Fxp`, `FromFxp(Fxp) -> float`, `ToInt`, `FromInt`, `Format`,
`Bits`/`FromBits` (bit_cast), `Abs`, `Negate`, `CopySign`, `IsNaN`, `IsInf`, `IsFinite`
(the last seven are `constexpr` bit operations), and `Text`, a 24-byte buffer for printing:

    SRL::Debug::Print(1, 1, "speed %s", SRL::SoftFloat::Text(speed, 2).c_str());

SRL's own `%f` in `SRL::Debug::Print` is for `Fxp*`, not `float`. newlib's `snprintf("%f")` does not
print floats in this toolchain: libc's `_svfprintf_r` is the same symbol as the integer-only
`_svfiprintf_r` and there is no `_printf_float` in libc.a (symbol inspection, not run).

Use `SRL::SoftFloat::ToFxp` instead of `Fxp::Convert(float)`: `Fxp::Convert` multiplies by the
`double` 65536.0, which costs about 630 cycles; `ToFxp` costs about 44.

## Measured speed (Yabause 0.9.15, cycles per call)

Measured by the sample `Samples/Modules - SoftFloat` with the FRT (CPU clock / 128), 256 calls,
best of 3, loop overhead subtracted. Yabause's SH-2 timing is approximate; treat the ratios as
the result, not the absolute cycle counts.

| Operation | libgcc (fp-bit) | softfloat |
|---|---|---|
| add | 248 | 143 |
| mul | 211 | 101 |
| div | 457 | 168 |
| `a < b` | 143 | 35 |
| int -> float | 136 | 75 |
| float -> int | 84 | 46 |
| float -> Fxp | 634 (`Fxp::Convert`) | 44 |
| Fxp -> float | 345 (`(float)raw / 65536.0f`) | 75 |
| sqrt | 1445 (newlib `sqrtf`, needs libm, which SRL does not link) | 564 |
| format, 3 decimals | n/a | 502 |

With `SOFTFLOAT_REPLACE_LIBGCC = 1` the plain `float` operators run at the softfloat speed.
For comparison: libgcc `double` add 405, mul 354, div 1060 cycles.

Code size (sh2eb-elf-size, -O2): sf32_libgcc.o 3848 bytes, sf32_text.o 2141 bytes (it also pulls
libgcc's 64-bit divide for the exponent format). The libgcc fp-bit members it replaces total
2724 bytes, plus 416 bytes for newlib `sqrtf`.

## Verification

- Host (x86-64, GCC, same C source, `div1` replaced by a 64-bit C division): 20 million random and
  edge-case inputs, results bit-identical to SSE for add, sub, mul, div, sqrt, compare, all
  conversions; `sf32_format` output identical to glibc `%.*f` for abs(value) < 2^32. `sf32_sqrt`
  checked for all 2^32 inputs. `sf32_parse` of `%.8e` strings: within 3 ulp of `strtof`
  (0.5% of cases differ by more than 1 ulp).
- Emulator (Yabause, SH-2 build including the `div1` assembly): the sample compares 2048 random
  pairs against libgcc for add, sub, mul, div, compare, int conversions and Fxp -> float, plus
  fixed cases (ties to even, subnormals, overflow, NaN, signed zero, 1/3, sqrt(2), conversions,
  format, parse). All pass. Also built and run with `SOFTFLOAT_REPLACE_LIBGCC=1`: all pass.
- Not run on real hardware.

NaN results: the payload of an input NaN is kept and made quiet; invalid operations give
0xFFC00000. Only the round-to-nearest-even mode exists, and there are no exception flags.

## Why not tinyfloat

tinyfloat (ssloy/tinyfloat) was measured in the same sample: add 130, mul 128, div 2113 cycles,
plus 28 to 35 cycles for each conversion from and to `float`. It is a separate type, not a
drop-in for `float`, and its division is 12 times slower than this module's. This module covers
its use (integer-only IEEE arithmetic) and also speeds up existing `float` code, so tinyfloat was
removed.

## Licence

MIT (SaturnRingLib). The routine structure follows Berkeley SoftFloat 3 (BSD-3-Clause); its
notice is in LICENSE.txt.

## Role in this environment (2026-12-13)
Opt-in, master-SH-2-only scalar float layer, not enabled by default (add `softfloat` to `MODULES_EXTRA`). Used for exact scalar math and text readout; it is not a fallback for Pseudo-Floats work, which runs on the 68K and DSPs. `sf32_parse` and `Parse` were removed. Set `SOFTFLOAT_REPLACE_LIBGCC = 0` to keep libgcc's float routines.
