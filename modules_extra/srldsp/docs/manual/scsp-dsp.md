# SCSP DSP programmer's manual (srldsp .sdsp dialect)

This manual explains how to write programs for the Saturn's sound DSP (the effect processor inside the SCSP) with the srldsp `.sdsp` dialect and the `srldspc` tool.

> __Status:__ The repo implements two layers of the dialect. The `steps { }` layer (S1) writes one DSP step per statement; `srldspc` checks it, builds EXB images, disassembles EXB images and runs them on a host model. The `kernel` layer (S2) compiles sums of coefficient-times-input terms into a lane that avr's lane builder (`avrKernelBuild`) replicates. Both layers are merged (commits `3af3b17` and `5daf701`). Still planned: S2b, the avr driver call that starts a kernel from game code (`avrBeginKernel`, not in the repo yet), `run` for kernels (`srldspc run` answers "run does not take a kernel yet") and a Saturn sample; S3, audio `effect` blocks (the checker answers "unknown declaration 'effect'"). Nothing in this manual has run on a Saturn.

## Contents

1. [Overview and hardware model](#overview-and-hardware-model)
2. [Getting started](#getting-started)
3. [Language reference: the steps layer](#language-reference-the-steps-layer)
4. [Language reference: the kernel layer](#language-reference-the-kernel-layer)
5. [Instruction and bit reference](#instruction-and-bit-reference)
6. [Programming guide](#programming-guide)
7. [Saturn integration and the avr interface](#saturn-integration-and-the-avr-interface)
8. [Hardware and simulator status](#hardware-and-simulator-status)
9. [Pitfalls and FAQ](#pitfalls-and-faq)
10. [Appendix A: complete field table](#appendix-a-complete-field-table)
11. [Appendix B: checker errors and warnings](#appendix-b-checker-errors-and-warnings)
12. [Appendix C: EXB image layout](#appendix-c-exb-image-layout)

## Overview and hardware model

### Sources for the hardware facts

The SEGA documents used for this manual describe the DSP from the outside. The SCSP/DSP Effect Module Specifications (ST-069) list the effect modules SEGA planned, with their step counts and delay RAM sizes. The DSP Linker User's Manual (ST-070) covers the SCSP DSP, not the SCU DSP: it is a Macintosh or Windows tool that links those effect modules into one DSP microprogram and downloads it to an SCSP development board over SCSI (DSP Linker User's Manual 1). Neither document gives the step word layout or register widths.

The register-level model in this manual therefore comes from the repo: the bit positions in `tool/scsp.cpp` (which match libavr's `DSP_*_SHIFT` constants) and the host model `modules_extra/avr/test/scspdsp_sim.c`, which follows MAME's `scspdsp.cpp`. Where this manual says "the model", it means that file.

### The program runs once per sample

The DSP holds a program of 128 steps (MPRO). Every sample, at 44.1 kHz, it runs all 128 steps in order, then decrements its ring counter DEC by 1. Each step is one 64-bit word. A step that is all zeros stores nothing, but it still computes a new ACC (see [the ACC and the shifter](#the-acc-and-the-shifter)).

On the SH-2 side the program and its tables are SCSP registers: COEF at `0x25B00700`, MADRS at `0x25B00780` and MPRO at `0x25B00800` to `0x25B00BFF` (`avr/src/avr_hw.h`). The ring buffer settings are in the RBC register at `0x25B00402`.

### Inputs and outputs

![SCSP DSP step block diagram](diagrams/scsp-dsp-blocks.png)

The diagram is schematic and not to scale. Its SVG source is `diagrams/scsp-dsp-blocks.svg`. In words, each step selects one input value (INPUTS) from three buses, multiplies an X operand by a Y operand, adds a B operand into ACC, and can store the previous step's ACC, after the shifter, into several destinations.

| Resource | Count | Width in the model | Role |
| --- | --- | --- | --- |
| MIXS | 16 | 20 bits, scaled by 16 to 24 bits | Sound slots sent to the DSP. Cleared after every sample |
| EXTS | 2 | 16 bits, scaled by 256 to 24 bits | External inputs |
| MEMS | 32 | 24 bits | Values read from sound RAM, stored with `mems[n] = mem` |
| TEMP | 128 | 24 bits | Scratch registers, addressed relative to DEC |
| EFREG | 16 | 16 bits | DSP outputs to the mixer. Cleared at the start of every sample, written with `+=` only |
| COEF | 64 | 13 bits used of 16 | Coefficients the CPU sets |
| MADRS | 32 | 16 bits | Sound RAM word offsets the CPU sets |

The input select field (IRA) picks MEMS 0 to 31, MIXS 0 to 15 or EXTS 0 or 1. Sound slots reach MIXS through each slot's DSP send; calypone exposes this as `pcm_set_dsp_send(n, mixer_input, level)`, and `dsp_set_effect_level(output, level, pan)` routes EFREG to the mix. MIXS can also hold a control signal: the Linker's "modulator input buffer" feeds a slot's EG or LFO waveform into a DSP input so an effect can use it as a modulator (DSP Linker User's Manual 4). SEGA's `VC_PS.EXB` reads MIXS 6 to 9 that way.

SEGA's `VC_PS.EXB` (by its name, voice cancel and pitch shift) reads EXTS 0 and 1 as its stereo source. That fits the usual description of EXTS as the CD audio input, but no SEGA source used here states it.

### TEMP rotates once per sample

The model addresses TEMP as `(n + DEC) & 0x7F`. Within one sample, `temp[n]` is one fixed register. Across samples it moves: the value written to `temp[n]` is read as `temp[n + 1]` one sample later. SEGA's `DLY.EXB` uses this to get one-sample delays for free.

### Sound RAM, the ring buffer and ADRS

Memory steps (MRD to read, MWT to write) reach sound RAM. The word address is:

1. MADRS[n].
2. Plus DEC, unless the step sets TABLE.
3. Plus the low 12 bits of ADRS_REG, if the step sets ADREB.
4. Plus 1, if the step sets NXADR.
5. Masked to the ring size if TABLE is 0, or to 16 bits (64K words) if TABLE is 1.
6. Plus RBP x 4096 words.

RBP (6 bits, 4K-word units) places the ring in sound RAM; RBL (2 bits) sets its size to 8K, 16K, 32K or 64K words. Because DEC counts down, a word written at `DEC + a` is read at `DEC + b` exactly `b - a` samples later. With TABLE set, the address no longer follows DEC; avr's programs use that to read arrays at fixed addresses.

Memory steps work only on odd step numbers. The model ignores MRD and MWT on even steps.

### The ACC and the shifter

Every step computes `ACC = X * Y >> 12 + B`:

- X is INPUTS or `temp[n]`.
- Y is FRC_REG, a COEF (its top 13 bits), the high 13 bits of Y_REG (`yhi`) or bits 4 to 15 of Y_REG (`ylo`, unsigned).
- B is the previous ACC, `temp[n]` or 0, and can be negated.

The shifter turns the ACC of the step before into the value that stores use. It has 4 modes: `clamp` (saturate to 24 bits), `x2clamp` (double, then saturate), `x2wrap` (double, keep the low 24 bits) and `wrap` (keep the low 24 bits). A result exists for exactly one step: if the next step does not store it, the next step's ACC replaces it.

### FRC_REG and Y_REG

`frc = out` loads FRC_REG from the shifter: bits 11 to 23 (13 bits) in the clamp and x2 modes, or the low 12 bits in `wrap` mode. `y = in` loads Y_REG with INPUTS. In the model, a step that loads FRC_REG or Y_REG still multiplies by the old value; the new one is used from the next step on.

### Sample formats and the NOFL bit

Sound RAM words are 16 bits; the DSP works in 24 bits. A memory step converts in one of two ways:

- With NOFL set, the word is raw: a read gives `word << 8`, a write stores the top 16 bits of the shifter output.
- With NOFL clear, the word is a 16-bit float (sign, 4-bit exponent, 11-bit mantissa) that covers the 24-bit range.

In the float format a zero word unpacks to +0.5 of full scale, not to silence. Which MPRO bit is NOFL is not settled: bit 8 in Mednafen, Yabause and libavr (the default here), bit 15 in MAME. See [the NOFL bit question](#the-nofl-bit-question).

## Getting started

### The srldspc tool

`modules_extra/srldsp/tool/srldspc.sh` builds `srldspc` on first use into `$SRLDSPC_CACHE` (default `/tmp/srldspc`) and runs it. It needs a host `g++` with C++20 and `gcc`. A Saturn project that lists `MODULES_EXTRA = srldsp` gets `$(SRLDSPC)` and a pattern rule that turns `room.sdsp` into `room.sdsp.h`.

#### COMMAND: check
__Syntax:__ `srldspc.sh check FILE.sdsp|FILE.exb [-D NAME=VALUE] [--nofl-bit 8|15] [-q]`

__Description:__ Parses and checks a source, or reads and checks an EXB image. Prints `FILE: ok, N of 128 steps` for a steps program, or the lane size and lane count for a kernel. `-q` hides warnings. Returns 1 on errors.

#### COMMAND: build
__Syntax:__ `srldspc.sh build FILE.sdsp -o DIR`

__Description:__ For a steps program, writes `DIR/NAME.exb` (1344 bytes), `DIR/NAME.lst` (step number, word and canonical text of every non-zero step, with its source line) and `DIR/NAME.sdsp.h`. The header holds `SRLDSP_NAME_DATA[1344]`, `SRLDSP_NAME_STEPS` and a `SrlDspImage` named `SRLDSP_NAME`. For a kernel, writes `NAME.lst` and `NAME.sdsp.h` with an `AvrKernel`.

#### COMMAND: report
__Syntax:__ `srldspc.sh report FILE.sdsp`

__Description:__ Kernels only. Prints steps, MADRS, MEMS and COEF per lane, the fixed cost of avr's counter, the lane count and the resource that stops one more lane.

#### COMMAND: run
__Syntax:__ `srldspc.sh run FILE.sdsp|FILE.exb [--in in.wav] [--out out.wav] [--impulse] [--tail SECONDS]`

__Description:__ Runs a steps program on the host model. WAV channels go to MIXS 0 and 1 (a mono file feeds both); EFREG 0 and 1 come out as a 2-channel WAV, clamped to 16 bits. Without `--in`, or with `--impulse`, the input is 1 second of silence with one sample of 32767 at the start. The default output is `NAME.out.wav`.

> __Note:__ `run` clears ACC, FRC_REG, Y_REG, ADRS_REG and the read latch at the start of every sample, as MAME does. If any memory step lacks `nofl`, `run` first fills sound RAM with the float encoding of zero.

#### COMMAND: disasm
__Syntax:__ `srldspc.sh disasm FILE.exb [-o FILE.sdsp]`

__Description:__ Writes a steps source for an EXB image. Steps that no field list reproduces exactly come out as `raw` words, and the tool prints how many. Disassembly then `build` gives the same bytes for all 7 SEGA images in `modules/sgl/DSP/` and for avr's geometry programs (`tests/run_tests.sh`).

### Your first effect program

`tests/good/gain.sdsp` halves MIXS 0 and sends it to EFREG 0:

```sdsp
// Halves MIXS[0] and sends it to EFREG[0]. An impulse of 32767 must come out as 16383.
target scsp;
coef half = 0.5;
steps {
    step @0 in = mixs[0], acc = in * half;
    step @1 efreg[0] += out;
}
```

Step 0 selects MIXS 0 as INPUTS and computes `ACC = INPUTS * 0.5`. Step 1 adds the shifted ACC of step 0 to EFREG 0. The `coef` line takes the lowest free COEF slot (0) and stores 0.5 as raw `0x4000`.

### Building, running and loading

```
cd modules_extra/srldsp/tool
./srldspc.sh check ../tests/good/gain.sdsp       # gain.sdsp: ok, 2 of 128 steps
./srldspc.sh build ../tests/good/gain.sdsp -o /tmp/out
./srldspc.sh run   ../tests/good/gain.sdsp --impulse --out /tmp/gain.wav
```

The first sample of `/tmp/gain.wav` is 16383; the test suite checks that value.

On the Saturn, the generated header gives the EXB bytes:

```c
#include "gain.sdsp.h"     /* SRLDSP_GAIN_DATA[1344], SRLDSP_GAIN (SrlDspImage) */
```

Two loaders in the repo read this format, and neither takes the header array straight into the running DSP today:

- `avrEffectFromExb(&fx, SRLDSP_GAIN_DATA, 1344)` reads the image into an `AvrEffect` and measures it, so `avrCompose` can place it beside avr's geometry program. It is declared in `avr/src/avr_effect.h`, not in `INC/`, and the README says the composer is host-tested and not wired into `avrInit` yet.
- calypone's `load_dsp_effect("NAME.EFF")` loads a 1280-byte file from CD, refuses any program with MRD or MWT (calypone doesn't reserve a ring), and returns `SDRV_ERR_DSP_OWNER` when avr is in the build.

> __Note:__ The srldsp README and the generated header say to pass `SRLDSP_NAME_DATA` to `load_dsp_effect`. The code disagrees: `load_dsp_effect` takes a CD file name and expects 1280 bytes with no header. Bytes 64 to 1343 of an EXB image have the same layout as calypone's file (COEF, MADRS, gap, MPRO), so `tail -c 1280 gain.exb > GAIN.EFF` should produce a file it accepts. That conversion is untested.

## Language reference: the steps layer

A steps file is a header followed by one `steps { }` block. Comments are `//` and `/* */`. Numbers are decimal or `0x` hex. Expressions take `+ - * /`, `<< >>`, parentheses and earlier `const` names, so `step @(N * 2 + 1)` works.

Integers and decimals mean different things in COEF values: an integer is a raw register value, and a number with a decimal point is a fraction of full scale (raw = value x 32768).

### File header

#### DIRECTIVE: target
__Syntax:__ `target scsp;`

__Description:__ Optional. Any other name is refused: "this file says target 'udsp', srldspc reads .sdsp files as scsp".

#### DIRECTIVE: name
__Syntax:__ `name "TEXT";`

__Encoding:__ EXB header bytes 0 to 31.

__Description:__ At most 32 bytes. Strings take `\"`, `\\` and `\xNN`. Without `name`, the image is named after the file (`gain.EXB`).

#### DIRECTIVE: ring
__Syntax:__ `ring 8k | 16k | 32k | 64k;`

__Encoding:__ EXB header byte 32 = RBL code 0 to 3.

__Description:__ Ring size in words. Other sizes are refused. A program whose memory steps use the ring (TABLE clear) without a `ring` line gets a warning and an 8K ring.

#### DIRECTIVE: const
__Syntax:__ `const NAME = expr;`

__Description:__ A compile-time number. `-D NAME=VALUE` on the command line defines one too.

#### DIRECTIVE: coef
__Syntax:__ `coef NAME = value;` or `coef NAME @n = value;` or `coef[n] = value;`

__Encoding:__ COEF[n], 16 bits, big-endian at EXB offset 64 + 2n.

__Description:__ Sets a coefficient slot (0 to 63). Without `@n` or `[n]`, the lowest free slot is used. A name can then stand for `coef[n]` in a Y operand. Decimal values must be in [-1, 1) and round to steps of 1/4096; integer values must fit 16 bits.

__Flags:__ Warnings: "COEF 0.3 stored as 0.300049 (13-bit steps of 1/4096)" and "COEF low 3 bits are not stored by the hardware".

> __Note:__ The largest COEF is 4095/4096 (0.999755859375). For a gain of 1, use 0.5 and `shift x2clamp`.

#### DIRECTIVE: madrs
__Syntax:__ `madrs NAME = value;` or `madrs NAME @n = value;` or `madrs[n] = value;`

__Encoding:__ MADRS[n], 16 bits, big-endian at EXB offset 192 + 2n.

__Description:__ Sets a memory address slot (0 to 31) to a word offset 0 to `0xFFFF`. Names work in `mrd` and `mwt`.

#### DIRECTIVE: hdr
__Syntax:__ `hdr[n] = value;`

__Encoding:__ EXB header byte n, for n = 33 to 63.

__Description:__ Keeps header bytes that `disasm` found, so an image rebuilds byte for byte. Bytes 0 to 32 belong to `name` and `ring`.

### Statements in the steps block

#### STATEMENT: step
__Syntax:__ `step [@n] field {, field};`

__Description:__ Writes one step. `@n` pins the step number (0 to 127); without it the step follows the previous statement. Each field may appear once. Writing the same step number twice is an error.

#### STATEMENT: nop
__Syntax:__ `nop [count];`

__Description:__ Skips `count` steps (default 1). Skipped steps stay zero.

#### STATEMENT: align
__Syntax:__ `align odd;`

__Description:__ Skips one step if the next step number is even, so that the next memory step falls on an odd step.

#### FIELD: raw
__Syntax:__ `step [@n] raw 0xWORD;`

__Encoding:__ The whole 64-bit word.

__Description:__ For words that no field list can express. `raw` must be the only field, and the checker still checks the word.

### Fields

#### FIELD: in =
__Syntax:__ `in = mems[n] | mixs[n] | exts[n]`

__Encoding:__ IRA (bits 38 to 43): MEMS n = `n`, MIXS n = `0x20 + n`, EXTS n = `0x30 + n`.

__Description:__ Selects INPUTS for this step. `acc = in`, `y = in` and `adrs = in` all read it.

> __Note:__ Without an `in` field, IRA is 0, so `in` means `mems[0]`.

#### FIELD: acc =
__Syntax:__ `acc = X * Y [+ B | - B]`

__Encoding:__ X: XSEL (bit 47) = 1 for `in`, 0 for `temp[n]` with TRA (bits 56 to 62) = n. Y: YSEL (bits 45 and 46) = 0 `frc`, 1 `coef[n]` or a COEF name with COEF (bits 9 to 14) = n, 2 `yhi`, 3 `ylo`. B: `acc` sets BSEL (bit 16); `temp[n]` clears BSEL and sets TRA; no B or `+ 0` sets ZERO (bit 17); `-` sets NEGB (bit 18).

__Operation:__ `ACC = X * Y >> 12 + B`

__Description:__ The multiply-add. X and B share TRA, so they can name the same `temp[n]` but not two different ones.

> __Note:__ A step without `acc` still computes `ACC = temp[0] * frc + temp[0]` (all those bits are zero), which replaces the previous ACC.

#### FIELD: y = in
__Syntax:__ `y = in`

__Encoding:__ YRL (bit 19).

__Description:__ Loads Y_REG with INPUTS. Later steps read it as `yhi` (bits 11 to 23, signed) or `ylo` (bits 4 to 15, unsigned). Y_REG is the only way to use a value from sound RAM or MIXS as the Y operand.

#### FIELD: temp[n] = out
__Syntax:__ `temp[n] = out`

__Encoding:__ TWT (bit 55), TWA (bits 48 to 54) = n.

__Description:__ Stores the shifter output (the previous step's ACC) in TEMP n, 0 to 127.

#### FIELD: efreg[n] += out
__Syntax:__ `efreg[n] += out`

__Encoding:__ EWT (bit 28), EWA (bits 24 to 27) = n.

__Description:__ Adds the shifter output, shifted right by 8, to EFREG n (0 to 15).

#### FIELD: frc = out
__Syntax:__ `frc = out`

__Encoding:__ FRCL (bit 22).

__Description:__ Loads FRC_REG: shifter bits 11 to 23, or bits 0 to 11 with `shift wrap`.

#### FIELD: adrs =
__Syntax:__ `adrs = in` or `adrs = out`

__Encoding:__ ADRL (bit 23). The source follows SHIFT: mode 3 (`wrap`) takes the shifter, any other mode takes INPUTS.

__Description:__ Loads ADRS_REG. `adrs = out` takes shifter bits 12 to 23. `adrs = in` takes INPUTS shifted right by 16. A memory step with ADREB adds the low 12 bits.

__Flags:__ `adrs = out` needs `shift wrap`; `adrs = in` cannot have it.

#### FIELD: mrd, mwt
__Syntax:__ `mrd ADDR [table] [nofl] [adreb | +adrs] [nxadr | +1]` and the same for `mwt`. ADDR is `madrs[n]` or a MADRS name.

__Encoding:__ MRD (bit 29) or MWT (bit 30), MASA (bits 2 to 6) = n, TABLE (bit 31), NOFL (bit 8, or 15 with `--nofl-bit 15`), ADREB (bit 1), NXADR (bit 0).

__Description:__ One sound RAM read or write per step, on odd steps only. `mrd` latches the word; `mems[n] = mem` stores it later. `mwt` writes the shifter output.

__Flags:__ `table`: do not add DEC, wrap at 64K words. `nofl`: raw 16-bit words instead of floats. `adreb`: add ADRS_REG. `nxadr`: add 1.

#### FIELD: mems[n] = mem
__Syntax:__ `mems[n] = mem`

__Encoding:__ IWT (bit 37), IWA (bits 32 to 36) = n.

__Description:__ Stores the latched read in MEMS n (0 to 31). Put it at least 2 steps after its `mrd`. If the same step selects `in = mems[n]`, INPUTS is the new value.

#### FIELD: shift
__Syntax:__ `shift clamp | x2clamp | x2wrap | wrap` (`x2` is an alias for `x2clamp`)

__Encoding:__ SHIFT (bits 20 and 21) = 0, 1, 2, 3.

__Description:__ The shifter mode for this step. It applies to every store in the step: `temp`, `efreg`, `frc`, `adrs = out` and `mwt`. The default is `clamp`.

## Language reference: the kernel layer

### What a kernel is

A kernel says what each output element is, as a sum of terms. `srldspc` schedules the steps of one **lane**: read one element of every input from sound RAM, compute every output, write each one back. avr places as many lanes side by side as the DSP has room for, behind its 10-step counter preamble, so each sample processes one element per lane.

```sdsp
// 3x4 matrix transform of one vertex: o = M * (v, 1). Each lane has its own matrix, as avr's geometry program does.
// COEF is value * 32768 (so 0x4000 is 0.5); the translation column is in output units * 128.
kernel transform(in v: i16[3], out o: i16[3], uniform m: coef[3][4]) {
    for r in 0..3 {
        o[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3];
    }
}
```

`std/transform.sdsp` compiles to 18 steps per lane; 5 lanes fit, and MADRS stops the sixth.

### Kernel syntax

#### STATEMENT: kernel
__Syntax:__ `[target scsp;] {const NAME = expr;} kernel NAME(param {, param}) { statement... }`

__Description:__ One kernel per file. A file is treated as a kernel when it has `kernel` at the top level. Statements are assignments, `for` loops and `const` lines.

#### DECLARATION: in
__Syntax:__ `in NAME: i16` or `in NAME: i16[n]`

__Description:__ An input array in sound RAM, one 16-bit element per lane per sample, read raw (NOFL). `n` is 1 to 31. Each input element costs one MADRS and one MEMS per lane.

#### DECLARATION: out
__Syntax:__ `out NAME: i16` or `out NAME: i16[n]`

__Description:__ An output array, written raw. Each output element costs one MADRS per lane. Every output element must be assigned exactly once.

#### DECLARATION: uniform
__Syntax:__ `uniform NAME: coef`, `uniform NAME: coef[a]`, `uniform NAME: coef[a][b]`

__Description:__ COEF values the game sets at run time, one set per lane, row-major. Each element costs one COEF per lane. Dimensions are 1 to 64.

#### DECLARATION: shared uniform
__Syntax:__ `shared uniform NAME: coef[...]`

__Description:__ One set of COEF values for all lanes. A shared uniform costs its COEF slots once, whatever the lane count. Only a uniform can be shared.

### Terms

#### EXPRESSION: term
__Syntax:__ `coefficient * input`, `input * coefficient`, or a uniform element alone

__Description:__ A coefficient is a uniform element or a number (a literal, a `const` or a loop variable). Literals must be in [-1, 1) and round to 1/4096; they go into the shared COEF area, one slot per distinct value. A uniform alone multiplies avr's constant word (256 in sound RAM), which adds raw / 128 output units: a translation. Terms join with `+` and `-`.

__Example:__ `o = 0.375 * x - 0.25 * y shift x2clamp;` (`std/half.sdsp`)

> __Note:__ Negate a literal (`-0.5 * x`), not an input or a uniform. For a negative uniform term, store a negative value in the uniform.

#### EXPRESSION: shift
__Syntax:__ `OUTPUT = terms shift clamp | x2clamp | x2wrap | wrap;`

__Description:__ The shifter mode for this output's write, default `clamp`. Since COEF stays below 1.0, use `x2clamp` for gains up to 2.

#### STATEMENT: for, const
__Syntax:__ `for i in a..b { ... }`, `const NAME = expr;`

__Description:__ Loops unroll at compile time, from `a` up to `b - 1`, at most 4096 iterations in total. The loop variable works in indexes and as a literal coefficient.

### What the S2 layer refuses, and why

Each term is one coefficient times one input. The S2 layer does not accept:

- `abs`, `min`, `max` and `clamp0`. The shifter can only saturate or wrap; a step has no compare or select, so these would need sign tricks across several steps. They are "unknown name" today. Do them on the SH-2.
- `f16` elements ("f16 elements are not supported yet; use i16"). Only raw 16-bit arrays work.
- A product of two inputs ("two inputs cannot be multiplied"). The hardware can do it through Y_REG at 13 bits; use the steps layer.
- A literal times a uniform, an input alone, a bare number, and a subtracted or negated uniform.

This file is refused on purpose:

```sdsp
// refused: "each term is one coefficient times one input" (a literal times a uniform)
kernel tint(in c: i16[3], out o: i16[3], uniform off: coef[3]) {
    for i in 0..3 {
        o[i] = 0.5 * off[i] + 0.25 * c[i];
    }
}
```

`tests/bad_kernel/` holds one refused source per rule.

### The lane model and the lane count

The scheduler places, for input element k, an MRD on step 1 + 2k (TABLE, ADREB, NOFL) and its `mems[k] = mem` on step 3 + 2k. Each output is a chain of multiply-adds; its first term sets ZERO, the rest add to ACC. The MWT of each output goes on the odd step right after its chain, and the next chain starts in that same step. Lanes have an even number of steps, so odd steps stay odd when avr stacks them after the 10-step preamble.

A lane count n fits when all four hold:

| Resource | Use for n lanes | Limit |
| --- | --- | --- |
| Steps | 10 + n x steps per lane | 128 |
| MADRS | n x (inputs + outputs) + 2 | 32 |
| MEMS | n x inputs + 2 | 32 |
| COEF | n x per-lane COEF + shared COEF + 2 | 64 |

The 2 fixed MADRS and MEMS are avr's constant word and counter word; the 2 fixed COEF are the counter's increments. avr's builder stops at 16 lanes. A lane may take at most 64 steps.

The std kernels show the spread (from `srldspc report`):

| Kernel | Steps per lane | Lanes | Stopped by |
| --- | --- | --- | --- |
| `transform` | 18 | 5 | MADRS |
| `light` | 10 | 7 | MADRS |
| `scale_bias` | 12 | 5 | MADRS |
| `lerp` | 18 | 3 | MADRS |
| `half` | 8 | 10 | MADRS |

> __Note:__ The plan (`docs/dsp-language-plan.md`) expects 20 steps per lane for `transform`, as in avr's hand-built program. The compiler produces 18.

### Report and build

This kernel passes the checker and shows a shared and a per-lane uniform:

```sdsp
// Each lane scales an RGB triple by one shared gain and adds its own offset. Gains up to 2 with x2clamp.
kernel tint(in c: i16[3], out o: i16[3], shared uniform g: coef, uniform off: coef[3]) {
    for i in 0..3 {
        o[i] = g * c[i] + off[i] shift x2clamp;
    }
}
```

`srldspc.sh report tint.sdsp` prints:

```
kernel tint: 3 in, 3 out, 6 multiply-adds per lane
resource  per lane  fixed  limit  lanes
steps     12        10     128    9
MADRS     6         2      32     5
MEMS      3         2      32     10
COEF      3         3      64     20
lanes: 5 (MADRS stops the next one)
elements per sample: 5, or 220500 per second at 44.1 kHz, before the SH-2's batch start and wait
```

`build` writes `tint.lst` (the lane with canonical slot numbers) and `tint.sdsp.h`, which defines `SRLDSP_TINT` (an `AvrKernel`), `SRLDSP_TINT_STEPS_PER_LANE` and one `SRLDSP_TINT_UNIFORM_<NAME>` index per uniform, in declaration order.

## Instruction and bit reference

### The MPRO word

| Bits | Field | Set by |
| --- | --- | --- |
| 63 | unused | `raw` only (warning) |
| 62 to 56 | TRA | `acc = temp[n] * ...` or `... + temp[n]` |
| 55 | TWT | `temp[n] = out` |
| 54 to 48 | TWA | `temp[n] = out` |
| 47 | XSEL | `acc = in * ...` |
| 46 to 45 | YSEL | the Y operand of `acc` |
| 44 | unused | `raw` only (warning) |
| 43 to 38 | IRA | `in = ...` |
| 37 | IWT | `mems[n] = mem` |
| 36 to 32 | IWA | `mems[n] = mem` |
| 31 | TABLE | `table` |
| 30 | MWT | `mwt` |
| 29 | MRD | `mrd` |
| 28 | EWT | `efreg[n] += out` |
| 27 to 24 | EWA | `efreg[n] += out` |
| 23 | ADRL | `adrs = in` or `adrs = out` |
| 22 | FRCL | `frc = out` |
| 21 to 20 | SHIFT | `shift` |
| 19 | YRL | `y = in` |
| 18 | NEGB | `acc = ... - B` |
| 17 | ZERO | `acc` with no B, or `+ 0` |
| 16 | BSEL | `acc = ... + acc` |
| 15 | NOFL with `--nofl-bit 15`, else unused | `nofl` |
| 14 to 9 | COEF | `coef[n]` or a COEF name as Y |
| 8 | NOFL by default, else unused | `nofl` |
| 7 | unused | `raw` only (warning) |
| 6 to 2 | MASA | the address of `mrd` or `mwt` |
| 1 | ADREB | `adreb` or `+adrs` |
| 0 | NXADR | `nxadr` or `+1` |

The SCSP holds each step as four 16-bit registers, most significant first; an EXB image stores the same word as 8 big-endian bytes. For example, `step @7 mems[3] = mem, acc = temp[2] * quarter - acc, shift x2;` with `quarter` in COEF 7 encodes as `0x0200202300150E00` (`tests/good/names.lst`).

### The NOFL bit

NOFL sits in the low 16 bits of the word, in one of the two places the other fields leave free. `srldspc` encodes it at bit 8 unless you pass `--nofl-bit 15`, and it warns about any word that sets the other free bit. `avrKernelBuild` moves NOFL from the bit a kernel was compiled with to avr's `DSP_NOFL_SHIFT`.

### Fields that conflict

The syntax already prevents two inputs (IRA), two coefficients (COEF and YSEL) or two shift modes (SHIFT) in one step: each of `in`, `acc` and `shift` may appear once ("in is set twice in step 0"). The checker catches the rest:

| Conflict | Shared bits | Checker result |
| --- | --- | --- |
| `temp[a]` as X and `temp[b]` as B, a != b | TRA | Error: "TRA: temp[3] and temp[5] in one step (X and B share the TEMP read address)" |
| `adrs = out` without `shift wrap` | ADRL, SHIFT | Error |
| `adrs = in` with `shift wrap` | ADRL, SHIFT | Error |
| `mrd` and `mwt` in one step | MASA | Error: "memory operation is set twice" (from `raw`: "MRD and MWT in one step") |
| A memory step on an even step | MRD, MWT | Error for fields; warning for `raw` ("does nothing") |
| `- 0` as B | ZERO, NEGB | Error |
| `raw` with other fields | all | Error |

## Programming guide

### Timing rules

The shifter output of step N is the ACC of step N - 1, so store a result in the step right after the one that computed it; any step in between replaces it.

`mrd` at step N makes the word available to `mems[k] = mem` at step N + 2 or later. The checker warns at N + 1: "IWT is 1 step after the MRD at step 1; the manual needs 2". In the model, the latch changes at the end of the MRD step, so a `mems[k] = mem` in the same step as an MRD stores the previous read. SEGA's images use this to overlap reads: `step @7 ... mrd madrs[2], mems[1] = mem;` in `DLY.EXB` stores the word that the MRD at step 5 read.

> __Note:__ The checker's 2-step rule cites "the manual", which is not among the SEGA documents used here. The model, after MAME, already delivers the word at N + 1. srldspc keeps 2 until hardware says otherwise, and every SEGA image in the repo keeps 2.

For kernels, these rules decide the lane schedule. The first MRD sits on step 1, MEMS k is ready at step 4 + 2k, and no MWT can come before step 2 x inputs + 1, which is why a lane with many inputs starts with a run of reads.

A `mems[k] = mem` with no earlier MRD in the program stores whatever the latch held from the previous sample. The checker warns about it. Don't rely on that value: MAME clears the latch each sample.

### The ring buffer and delay lines

A delay line needs one write and one read per sample, both relative to DEC. Write at `DEC + a`, read at `DEC + b`, and the delay is `b - a` samples. This echo writes at offset 0 and reads 8820 samples (200 ms) back:

```sdsp
// Mono echo: 200 ms delay with feedback. MIXS[0] in, EFREG[0] out.
target scsp;
name "echo";
ring 16k;

coef  dry = 0.5;
coef  fb  = 0.375;
coef  wet = 0.5;
madrs now = 0;                  // write position: DEC + 0
madrs tap = 8820;               // read position: 8820 samples (200 ms) behind the write

steps {
    step @0 in = mixs[0], acc = in * dry;            // ACC = 0.5 * x
    step @1 temp[0] = out, mrd tap;                  // TEMP[0] = 0.5 * x; read the delayed word
    step @3 mems[0] = mem;                           // MEMS[0] = d (2 steps after the MRD)
    step @4 in = mems[0], acc = in * fb + temp[0];   // ring input = 0.5 * x + 0.375 * d
    step @5 mwt now;                                 // store it at DEC + 0
    step @6 in = mems[0], acc = in * wet + temp[0];  // output = 0.5 * x + 0.5 * d
    step @7 efreg[0] += out;
}
```

With `--impulse`, `run` gives 16383 at sample 0, 8190 at sample 8820, 3071 at 17640 and 1151 at 26460. The ring must hold the longest delay: 8820 words fit the 16K ring.

SEGA's `DLY.EXB` uses the same pattern with taps at `0x2FFE` and `0x2BFF`; the tests check its echoes at samples 12286 (left) and 11263 (right).

### Modulated taps with ADRS and FRC

A tap that moves needs a whole-sample offset and a fraction. One `shift wrap` step splits a value into both: `adrs = out` takes bits 12 to 23 and `frc = out` takes bits 0 to 11. Two reads at `+adrs` and `+adrs +1` then interpolate:

```sdsp
// Modulated delay tap with linear interpolation. MIXS[0] is the audio, MIXS[1] the delay modulator
// (keep it positive), EFREG[0] the output.
target scsp;
name "vibrato";
ring 8k;

coef  one   = 0.999755859375;   // 4095/4096, the largest COEF
coef  depth = 0.25;
madrs now   = 0;
madrs base  = 400;              // shortest delay, in samples

steps {
    step @0 in = mixs[0], acc = in * one;
    step @1 mwt now;                                   // ring[DEC] = x
    step @2 in = mixs[1], acc = in * depth;            // delay offset in 1/4096 sample units
    step @3 frc = out, adrs = out, shift wrap;         // FRC = fraction, ADRS = whole samples
    step @5 mrd base adreb;                            // d0 = ring[DEC + 400 + ADRS]
    step @7 mrd base adreb nxadr, mems[0] = mem;       // d1 = the next word; MEMS[0] = d0
    step @8 in = mems[0], acc = in * frc;              // d0 * f
    step @9 in = mems[0], acc = in * one - acc, mems[1] = mem;   // d0 * (1 - f); MEMS[1] = d1
    step @10 in = mems[1], acc = in * frc + acc;       // + d1 * f
    step @11 efreg[0] += out;
}
```

With a constant 6432 on MIXS 1 the offset is 100.5 samples: an impulse comes out as 16368 at sample 500 and 16376 at sample 501. `VC_PS.EXB` builds its pitch shifter from the same idiom, with modulators on MIXS 6 to 9.

### Coefficient slots

COEF is the only per-step constant, and the CPU can rewrite it while the program runs. SEGA's filter and parametric EQ modules rely on that for sweeping filters (SCSP/DSP Effect Module Specifications 2). The Linker could also attach coefficient table files (`.TBL`, 0xA00 bytes) for its dynamic filter module (DSP Linker User's Manual 2); an EXB image has no room for them.

Name slots with `coef NAME = value;` and let the parser pick numbers, or pin them with `@n` when the CPU side needs fixed indexes. `disasm` prints slots by number, since an EXB image doesn't keep names.

### Fixed point and gain

Full scale is 24-bit: -0x800000 to 0x7FFFFF stands for -1.0 to just under 1.0. MIXS arrives multiplied by 16 and EXTS by 256, so both reach 24 bits. A raw 16-bit sound RAM word reads as `word << 8`.

A COEF value is raw / 32768 with 13 significant bits, so the multiply is `X * (raw >> 3) >> 12`. Gains at or above 1.0 need the shifter: compute half the gain, then store with `x2clamp` (saturates) or `x2wrap` (wraps). EFREG receives the shifted value divided by 256, a 16-bit sample. In a kernel, a term gives `input * raw / 32768` output units, and a uniform alone adds `raw / 128`, because it multiplies the constant word 256.

### The zero word and float rings

In the float format the word 0 means +0.5 of full scale, so a cleared ring plays as a DC step until the program overwrites it. `run` avoids this by filling sound RAM with the float encoding of zero (`scspdsp_pack(0)` in the model); on the Saturn, fill the ring the same way before you start the program. Rings read with `nofl` start at silence. SEGA's images use the float format throughout, and none of them sets NOFL or TABLE.

### SEGA images as examples

The 7 SEGA images in `modules/sgl/DSP/` disassemble without `raw` steps, and the tests rebuild them byte for byte:

| Image | Steps | Ring | Shows |
| --- | --- | --- | --- |
| `DLY.EXB` | 26 | 16K | Two ring delays with feedback, TEMP as one-sample delays |
| `REVERB01.EXB` | 36 | 16K | 12 memory steps: ring taps combined in TEMP |
| `REVERB02.EXB` | 84 | 32K | 33 memory steps |
| `3BANDANA.EXB` | 58 | none | EXTS input, no memory steps |
| `BOOTSE.EXB` | 76 | 32K | 17 memory steps |
| `SURROUND.EXB` | 84 | 32K | EXTS input, 32 memory steps |
| `VC_PS.EXB` | 98 | 32K | EXTS input; interpolated taps with `frc`, `adrs = out`, `y = in`, `yhi` |

```
./srldspc.sh disasm ../../../modules/sgl/DSP/VC_PS.EXB -o /tmp/vc_ps.sdsp
```

SEGA's module list gives a sense of cost: echo 20 steps, chorus 22, a full reverb 34, a full pitch shifter 64, a filter or parametric EQ 5 (SCSP/DSP Effect Module Specifications 2). The document marks these figures as tentative, and the shipped `DLY.EXB` and `REVERB01.EXB` take 26 and 36 steps.

## Saturn integration and the avr interface

### What avr does for you

avr (`modules_extra/avr`) owns the DSP in engine 2 and runs kernels as lanes:

- The counter preamble. Steps 0 to 9 read the constant word and the counter word, compute the element index, load it into ADRS_REG and write the counter back, clamped. The counter starts at `(2047 - n) * 16` for a batch of n elements and parks at index 2047, so the program stops itself after n samples.
- `avrKernelBuild(k, nLanes, mpro, coef)` writes the preamble and nLanes copies of the lane into `mpro[128]`, moves each lane's MADRS, MEMS and COEF numbers, fixes the NOFL bit, and fills the shared and counter COEF values.
- `avrKernelMaxLanes(k, &limiting)` gives the largest lane count and the resource that stops the next one.
- `avrKernelCoefSlot(k, nLanes, uniform, lane, element)` gives the COEF index for one uniform element. Pass `SRLDSP_NAME_UNIFORM_X` as `uniform`.
- `avrKernelMadrs(k, nLanes, n, inRegion, outRegion, constWord, counterWord, madrs)` fills the MADRS table so that element i of every region sits at region + i. Each region needs n + 1 words; the last is the pad the parked program keeps rewriting.
- `avrEffectFromExb` and `avrCompose` read an EXB image and place it after the geometry program, with its COEF, MADRS and MEMS numbers moved up.

These functions have no hardware access; the host tests link them. `tests/kernel_test.c` runs every std kernel at its largest lane count on the model through this path and compares each output with a C reference.

### What avr leaves to you

Until S2b adds `avrBeginKernel`, avr has no public call that loads a kernel program into the SCSP. `avrInit` loads its own geometry program. So the kernel path is host-tested only. After S2b, the game will still have to:

- Write sound RAM: the input arrays, the constant word (256) and the start value of the counter word, in avr's window.
- Set every per-lane uniform with `avrKernelCoefSlot`, and keep each value in [-1, 1).
- Wait for the batch: one element per lane per sample, so 735 elements take one 60 Hz frame.
- Do anything nonlinear (clamps, absolute values, divides) on the SH-2.

For effect programs, avr's composer runs on the host only. The README lists what fits beside the geometry: `DLY.EXB` leaves room for 4 streams, `REVERB01.EXB` for 3, and the 84 to 98-step images for none.

### Loading rules from SEGA

Stopping the sound CPU is allowed only while you load its program into sound RAM, through the SMPC's SNDOFF and SNDON commands. SNDON must follow within 0.5 seconds of the end of the load, or SEGA does not guarantee sound RAM and SCSP operation. To reset the sound CPU and the SCSP, also go through the SMPC (Sega Saturn Technical Bulletin 51, Restrictions 1 and 2). avr engine 1 stops and restarts the 68K this way in `avrInit`; engine 2 doesn't touch the 68K.

## Hardware and simulator status

### What the model covers

`scspdsp_sim.c` follows MAME's `scspdsp.cpp` (BSD-3, ElSemi and R. Belmont): step order, 24-bit arithmetic, the float PACK and UNPACK, TABLE, ADREB and NXADR addressing, odd-step memory operations, TEMP and ring addressing relative to DEC, EFREG cleared each sample and MIXS cleared after each sample. It differs from MAME in two ways, on purpose: the NOFL bit is selectable, and by default it keeps ACC, FRC_REG, Y_REG, ADRS_REG and the read latch across samples. `srldspc run` turns that off to match MAME. Programs must not rely on either behaviour.

The model does not cover slot output into MIXS, EFREG mixing into the output, or sound RAM timing against other bus masters. Its `pre_step` hook lets tests model an SH-2 write in the middle of a sample.

### What is unverified on hardware

- The NOFL bit position, 8 or 15.
- Whether a TABLE address wraps at 64K words from RBP and ignores RBL.
- The MRD to IWT latency: 2 steps in the checker, 1 in the model.
- Whether ACC and the other registers keep their values from one sample to the next.
- Every srldsp program and kernel: none has run on a Saturn or an emulator with a DSP model.
- avr engine 2's start write race, and the composer's output on real hardware.

The avr README adds that its DSP arithmetic and pipeline timing were checked against the Mednafen and Yabause DSP sources only.

### The NOFL bit question

Mednafen, Yabause and libavr put NOFL at bit 8; MAME puts it at bit 15. The `Samples/Modules - AVR Probe` sample answers the question on a Saturn: it copies one sound RAM word through an MRD, a multiply by about 1.0 and an MWT, once with NOFL at each position, and shows which position gives the raw word back. If it reports 15, build with `--nofl-bit 15` and change `DSP_NOFL_SHIFT` in avr. Kernel headers record their bit, and `avrKernelBuild` moves it, so old headers keep working. SEGA's images never set NOFL, so their round trips don't depend on the answer.

## Pitfalls and FAQ

- Every step writes ACC, including steps with no `acc` field and all-zero steps. Store a result in the very next step.
- Without an `in` field, INPUTS is MEMS 0. Name the input in every step that reads it.
- Memory steps run only on odd steps. Pin them with `@n` or put `align odd;` before them.
- TEMP rotates with DEC: a value written to `temp[n]` is `temp[n + 1]` one sample later.
- A float ring that starts at zero plays +0.5 of full scale. Fill it with the float encoding of zero, or use `nofl`.
- SHIFT is one field per step, so `adrs = out` forces `wrap` on every store in its step, including `temp`, `efreg` and `mwt`.
- COEF stops at 4095/4096. For a gain of 1, use 0.5 with `shift x2clamp`.

#### How do I multiply two signals?
Load one into Y_REG with `y = in`, then use `yhi` or `ylo` as Y in a later step. Y keeps 13 bits. The kernel layer refuses this, so write it in a steps block.

#### Why doesn't the kernel layer have `abs`, `min` or `max`?
The shifter only saturates or wraps, and a step has no compare or select. The plan lists nonlinear helpers for S2b "if the hardware allows".

#### What limits the lane count?
For all 5 std kernels it's MADRS: each input and output element takes one MADRS per lane, out of 32 with 2 reserved. Fewer elements per lane give more lanes.

#### Can I load my effect with calypone?
Only if no step uses MRD or MWT, avr is not in the build, and you write the last 1280 bytes of the EXB image to a CD file. See [building, running and loading](#building-running-and-loading).

#### Where did the names go after `disasm`?
EXB images keep numbers only. `disasm` writes `coef[n]` and `madrs[n]` and leaves out zero COEF and MADRS slots.

## Appendix A: complete field table

| Field | Values | Bits set | Constraints |
| --- | --- | --- | --- |
| `in = mems[n]` | n 0 to 31 | IRA = n | one per step |
| `in = mixs[n]` | n 0 to 15 | IRA = 0x20 + n | one per step |
| `in = exts[n]` | n 0 or 1 | IRA = 0x30 + n | one per step |
| `acc = in * Y` | | XSEL = 1 | |
| `acc = temp[n] * Y` | n 0 to 127 | XSEL = 0, TRA = n | X and B share TRA |
| `... * frc` | | YSEL = 0 | |
| `... * coef[n]`, `... * NAME` | n 0 to 63 | YSEL = 1, COEF = n | |
| `... * yhi` | | YSEL = 2 | |
| `... * ylo` | | YSEL = 3 | |
| no B, `+ 0` | | ZERO = 1 | `- 0` refused |
| `+ acc`, `- acc` | | BSEL = 1, NEGB for `-` | |
| `+ temp[n]`, `- temp[n]` | n 0 to 127 | BSEL = 0, TRA = n, NEGB for `-` | |
| `y = in` | | YRL = 1 | |
| `temp[n] = out` | n 0 to 127 | TWT = 1, TWA = n | |
| `efreg[n] += out` | n 0 to 15 | EWT = 1, EWA = n | |
| `frc = out` | | FRCL = 1 | |
| `adrs = in` | | ADRL = 1 | not with `shift wrap` |
| `adrs = out` | | ADRL = 1 | needs `shift wrap` |
| `mrd ADDR` | MADRS 0 to 31 | MRD = 1, MASA = n | odd steps, one memory step |
| `mwt ADDR` | MADRS 0 to 31 | MWT = 1, MASA = n | odd steps, one memory step |
| `table` | | TABLE = 1 | with `mrd` or `mwt` |
| `nofl` | | NOFL (bit 8 or 15) | with `mrd` or `mwt` |
| `adreb`, `+adrs` | | ADREB = 1 | with `mrd` or `mwt` |
| `nxadr`, `+1` | | NXADR = 1 | with `mrd` or `mwt` |
| `mems[n] = mem` | n 0 to 31 | IWT = 1, IWA = n | 2 or more steps after its `mrd` (warning) |
| `shift clamp` | | SHIFT = 0 | one per step |
| `shift x2clamp`, `shift x2` | | SHIFT = 1 | one per step |
| `shift x2wrap` | | SHIFT = 2 | one per step |
| `shift wrap` | | SHIFT = 3 | one per step |
| `raw 0xWORD` | 64 bits | all | only field in its step |

## Appendix B: checker errors and warnings

Diagnostics print as `FILE:LINE:COL: error: TEXT` or `warning: TEXT`. Warnings don't stop a build; `-q` hides them. The text below comes from `tool/scsp.cpp`, `tool/kernel_scsp.cpp`, `tool/lexer.cpp` and `tool/main.cpp`; capitals are placeholders.

### Steps layer errors

| Message | Cause |
| --- | --- |
| `this file says target 'X', srldspc reads .sdsp files as scsp` | `target` other than `scsp` |
| `EXB name is longer than 32 bytes` | `name` |
| `ring size must be 8k, 16k, 32k or 64k words` | `ring` |
| `header bytes 0..32 are set with name and ring` | `hdr[n]`, n below 33 |
| `unknown declaration 'X'` | unknown top-level word, including `effect` |
| `COEF V is outside [-1, 1); scale the result with 'shift x2clamp' or split the gain` | decimal COEF |
| `COEF raw value out of 16-bit range` | integer COEF |
| `COEF N is already set`, `MADRS N is already set`, `no free COEF slot`, `no free MADRS slot` | slot use |
| `unknown name 'X'`, `unknown MADRS name 'X'`, `unknown field 'X'`, `unknown shift mode 'X'` | undefined word |
| `X must be a whole number`, `X N is out of range LO..HI` | index, step number or value |
| `X is set twice in step N (first at column C)` | repeated field (`in`, `acc`, `memory operation`, `shift` and others) |
| `TRA: temp[A] and temp[B] in one step (X and B share the TEMP read address); first at column C` | two TEMP reads |
| `X must be 'in' or temp[n]`, `Y must be frc, coef[n], a COEF name, yhi or ylo`, `B must be acc, temp[n] or 0`, `'- 0' is not a valid B operand` | `acc` operands |
| `mrd on even step N: memory operations run only on odd steps` (or `mwt`) | memory field on an even step |
| `adrs = out needs 'shift wrap' (...)`, `adrs = in cannot use 'shift wrap' (...)` | ADRS source |
| `raw must be the only field of a step`, `expected a 64-bit hex word` | `raw` |
| `step N is beyond the 128 steps of the DSP`, `step N is already written (line L)` | step numbers |
| `step N: IRA 0xNN is not a valid input`, `step N: MRD and MWT in one step` | words from `raw` or an image |

Syntax errors start with `expected` or name the problem: `missing '}' for steps block`, `unterminated comment`, `unterminated string`, `unknown escape in string`, `unexpected character 'C'`.

### Steps layer warnings

| Message | Cause |
| --- | --- |
| `COEF V stored as Q (13-bit steps of 1/4096)` | decimal COEF rounded |
| `COEF low 3 bits are not stored by the hardware` | integer COEF with bits 0 to 2 set |
| `step N sets bits that no field uses (0xMASK)` | bit 63, 44, 7 or the free NOFL position |
| `step N: memory operation on an even step does nothing` | from `raw` or an image |
| `step N: IWT with no earlier MRD in this program (...)` | `mems[n] = mem` before any `mrd` |
| `step N: IWT is 1 step after the MRD at step M; the manual needs 2` | IWT too close |
| `memory operations use the ring (TABLE = 0) but no 'ring' size is declared; the ring is 8k words` | missing `ring` |

### Kernel layer errors

| Message | Cause |
| --- | --- |
| `kernels in .sdsp files are for target scsp`, `expected 'kernel'`, `one kernel per file` | file shape |
| `a uniform has type coef`, `element type must be i16`, `f16 elements are not supported yet; use i16` | types |
| `only a uniform can be shared`, `'X' is declared twice`, `a kernel needs at least one in array` (or `out`) | parameters |
| `'X' is an input and cannot be written`, `'X' is an output and cannot be read`, `unknown output 'X'` | direction |
| `X[N] is assigned twice`, `output 'X' is never assigned`, `'X' is an array: index every dimension` | assignments |
| `two inputs cannot be multiplied: each term is one coefficient times one input` | input times input |
| `each term is one coefficient times one input` | for example a literal times a uniform |
| `an input alone needs a coefficient: ...`, `a bare number is not a term: ...` | incomplete term |
| `a uniform cannot be negated here: ...`, `a subtracted uniform is not supported: ...`, `negate the coefficient, not the input: write -0.5 * x` | signs |
| `coefficient V is outside [-1, 1): COEF cannot reach 1.0; ...` | literal out of range |
| `loops unroll to more than 4096 iterations`, `the lane needs more than 64 steps`, `the kernel needs more COEF slots than the DSP has` | size |
| `the kernel does not fit the DSP even with one lane` | printed by the command, with the resource table |
| `run does not take a kernel yet`, `disasm does not take a kernel yet` | command |

The kernel layer has one warning: `coefficient V stored as Q (13-bit steps of 1/4096)`.

## Appendix C: EXB image layout

An EXB image is 1344 bytes, all values big-endian. The DSP Linker writes EXB files together with its link file (`.YLI`) and expanded executable (`.EXL`) when you save (DSP Linker User's Manual 2 and 3); it doesn't document the byte layout. This table is the layout that `tool/scsp.cpp` and `avr_effect.c` read and write, confirmed by byte-exact round trips of the 7 SEGA images.

| Offset | Bytes | Contents |
| --- | --- | --- |
| 0 | 32 | Name, padded with zeros (`name`) |
| 32 | 1 | Ring size code RBL, 0 to 3 (`ring`) |
| 33 | 31 | Other header bytes, normally zero (`hdr[33]` to `hdr[63]`) |
| 64 | 128 | COEF 0 to 63, 2 bytes each |
| 192 | 64 | MADRS 0 to 31, 2 bytes each |
| 256 | 64 | Not used, zero |
| 320 | 1024 | MPRO steps 0 to 127, 8 bytes each, most significant byte first |

Bytes 64 to 1343 match the SCSP register block from `0x25B00700` to `0x25B00BFF`, which is also the layout of calypone's 1280-byte effect files. The image doesn't hold RBP; the loader chooses where the ring sits in sound RAM.
