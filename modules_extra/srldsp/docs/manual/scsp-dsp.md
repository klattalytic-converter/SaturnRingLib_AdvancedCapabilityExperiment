# SCSP DSP programmer's manual (srldsp .sdsp dialect, v4 syntax)

This manual explains how to write programs for the Saturn's sound DSP, the effect processor inside the SCSP, with the srldsp `.sdsp` dialect and the `srldspc` tool. It covers the v4 syntax: types pick storage, statements end at a newline, kernels take `let`, `fn`, `|>`, `if` and `match`, and step programs drop `target`, `step` and `;`.

> __Status:__ The repo implements two layers of the dialect. The `steps { }` layer (S1) writes one DSP step per line; `srldspc` checks it, builds EXB images, disassembles EXB images and runs them on a host model. The `kernel` layer (S2) compiles sums of coefficient-times-input terms into a lane that avr's lane builder (`avrKernelBuild`) replicates. The v4 syntax is in commit `bfcefa5` (PR 11); every complete example in this manual was checked with `srldspc.sh` at that commit. Still planned: S2b, the avr driver call that starts a kernel from game code (`avrBeginKernel`), `run` for kernels (`srldspc run` answers "run does not take a kernel yet") and a Saturn sample; S3, audio `effect` blocks (the checker answers "unknown declaration 'effect'"). Nothing in this manual has run on a Saturn.

## Contents

1. [Overview and hardware model](#1-overview-and-hardware-model)
2. [Language design](#2-language-design)
3. [Getting started](#3-getting-started)
4. [Language reference: the steps layer](#4-language-reference-the-steps-layer)
5. [Language reference: the kernel layer](#5-language-reference-the-kernel-layer)
6. [Worked example: fn, pipelines and match](#6-worked-example-fn-pipelines-and-match)
7. [Instruction and bit reference](#7-instruction-and-bit-reference)
8. [Programming guide](#8-programming-guide)
9. [Sound RAM layout and ring placement](#9-sound-ram-layout-and-ring-placement)
10. [SEGA effect modules and SGL's EXB images](#10-sega-effect-modules-and-sgls-exb-images)
11. [Saturn integration and the avr interface](#11-saturn-integration-and-the-avr-interface)
12. [Hardware and simulator status](#12-hardware-and-simulator-status)
13. [Troubleshooting](#13-troubleshooting)
14. [Appendix A: v4 quick reference](#appendix-a-v4-quick-reference)
15. [Appendix B: complete field table](#appendix-b-complete-field-table)
16. [Appendix C: EXB image layout](#appendix-c-exb-image-layout)
17. [Appendix D: migrating from the old syntax](#appendix-d-migrating-from-the-old-syntax)

## 1. Overview and hardware model

### Sources for the hardware facts

SEGA's documents describe the SCSP DSP from the outside. This manual quotes them where they help and marks each quotation as SEGA's, with the document number and section or page. These documents are no longer confidential.

| Document | Title | What it gives this manual |
| --- | --- | --- |
| ST-069 | SCSP/DSP Effect Module Specifications (Tentative), Ver. 1.00, Yamaha, 9/3/93 | The effect modules SEGA planned, with step counts and delay RAM sizes |
| ST-070 | DSP Linker User's Manual | The Linker that joins those modules into one DSP program and writes EXB files |
| ST-TECH-51 | Sega Saturn Technical Bulletin #51, January 22, 1997 | Rules for stopping and resetting the 68000 sound CPU |
| ST-097 | SCU User's Manual | The SH-2 address of the sound region and the SCSP interrupt |
| ST-151 | Sega Saturn Software Development Standards, SOA version 2.0 | Sound requirements a game must meet |

The ST-070 Linker runs on a Macintosh or Windows machine and downloads its program to an SCSP development board over SCSI (ST-070, chapter 1, "Overview" and "Installation"). None of these documents gives the step word layout or register widths. The register-level model in this manual comes from the repo: the bit positions in `tool/scsp.cpp`, which match libavr's `DSP_*_SHIFT` constants, and the host model `modules_extra/avr/test/scspdsp_sim.c`, which follows MAME's `scspdsp.cpp`. Where this manual says "the model", it means that file.

### The program runs once per sample

The DSP holds a program of 128 steps (MPRO). Every sample, at 44.1 kHz, it runs all 128 steps in order, then decrements its ring counter DEC by 1. Each step is one 64-bit word. A step that is all zeros stores nothing, but it still computes a new ACC (see [The ACC and the shifter](#the-acc-and-the-shifter)).

The program, its tables and the ring settings are SCSP registers. The SH-2 and the 68000 see them at different addresses:

| Block | SH-2 address | 68000 address | Size |
| --- | --- | --- | --- |
| Sound RAM | `0x25A00000` | `0x000000` | 512 KB |
| RBC (RBP in bits 0 to 5, RBL in bits 7 and 8) | `0x25B00402` | `0x100402` | 16 bits |
| COEF 0 to 63 | `0x25B00700` | `0x100700` | 128 bytes |
| MADRS 0 to 31 | `0x25B00780` | `0x100780` | 64 bytes |
| MPRO steps 0 to 127 | `0x25B00800` to `0x25B00BFF` | `0x100800` | 1024 bytes |

The SH-2 addresses come from `avr/src/avr_hw.h`, the 68000 base `0x100000` from `avr/68k/avr_68k.c`, and the RBC bit layout from the model. SEGA's SCU manual lists the whole sound region at `0x25A00000` to `0x25B00EE4`, "about 1 Mbyte" (SEGA, ST-097, Figure 1.3). Sound RAM is 512 KB only after the MEM4MB bit (bit 9) of the MVOL register at `0x25B00400` is set, as `avrInit` does.

### Inputs and outputs

![SCSP DSP step block diagram](diagrams/scsp-dsp-blocks.png)
*Figure 1. One DSP step: input select, multiply-add, shifter and stores*

Each step selects one input value (INPUTS) from three buses, multiplies an X operand by a Y operand, adds a B operand into ACC, and can store the previous step's ACC, after the shifter, into several destinations.

| Resource | Count | Width in the model | Role |
| --- | --- | --- | --- |
| MIXS | 16 | 20 bits, scaled by 16 to 24 bits | Sound slots sent to the DSP. Cleared after every sample |
| EXTS | 2 | 16 bits, scaled by 256 to 24 bits | External inputs |
| MEMS | 32 | 24 bits | Values read from sound RAM, stored with `mems[n] = mem` |
| TEMP | 128 | 24 bits | Scratch registers, addressed relative to DEC |
| EFREG | 16 | 16 bits | DSP outputs to the mixer. Cleared at the start of every sample, written with `+=` only |
| COEF | 64 | 13 bits used of 16 | Coefficients the CPU sets |
| MADRS | 32 | 16 bits | Sound RAM word offsets the CPU sets |

The input select field (IRA) picks MEMS 0 to 31, MIXS 0 to 15 or EXTS 0 or 1. Sound slots reach MIXS through each slot's DSP send; calypone exposes this as `pcm_set_dsp_send(n, mixer_input, level)`, with `mixer_input` 0 to 15 and `level` 0 to 7. `dsp_set_effect_level(output, level, pan)` routes EFREG `output` (0 to 15) to the mix, with `level` 0 to 7 and `pan` 0 to 31.

MIXS can also carry a control signal. The Linker calls this the modulator input buffer: "a buffer used for incorporating the wave forms created by the SCSP sound source (SoundSlotEG/LFO) or sound CPU (SoftwareEG/LFO) into the DSP as LFO or EG" (SEGA, ST-070, chapter 4, "Specifying the Modulator Input Buffer", page 20). SEGA's `VC_PS.EXB` reads MIXS 6 to 9 that way.

The avr README calls EXTS the CD-DA input, and SEGA's `VC_PS.EXB`, `SURROUND.EXB` and `3BANDANA.EXB` read EXTS 0 and 1 as a stereo source. None of the SEGA documents listed earlier states it.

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

RBP (6 bits, 4K-word units) places the ring in sound RAM; RBL (2 bits) sets its size to 8K, 16K, 32K or 64K words. Because DEC counts down, a word written at `DEC + a` is read at `DEC + b` exactly `b - a` samples later. With TABLE set, the address no longer follows DEC; avr's programs use that to read arrays at fixed addresses. [Chapter 9](#9-sound-ram-layout-and-ring-placement) covers where to put the ring.

### Memory steps and the read latch

Memory steps work only on odd step numbers; the model ignores MRD and MWT on even steps. An MRD fills a read latch at the end of its step. A later step copies the latch into MEMS with `mems[k] = mem` (the IWT bit), and only then can a step select the value as INPUTS.

![MRD to IWT timing](diagrams/scsp-step-timing.png)
*Figure 2. An MRD on an odd step, the latched read, and the MEMS write at least 2 steps later*

srldspc asks for at least 2 steps between an MRD and its `mems[k] = mem`, as Figure 2 shows. The model delivers the word 1 step after the MRD; see [Timing rules](#timing-rules) for why the checker keeps 2.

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

In the float format a zero word unpacks to +0.5 of full scale, not to silence. Which MPRO bit is NOFL is not settled: bit 8 in Mednafen, Yabause and libavr (the default here), bit 15 in MAME. See [The NOFL bit question](#the-nofl-bit-question).

## 2. Language design

srldsp makes one promise: you can read the cost of a program from its source. Every construct either becomes a fixed set of DSP steps or disappears before the scheduler sees it. Nothing allocates behind your back, and `report` and the `.lst` file show every step, COEF, MADRS and MEMS slot a program uses. The rules in this chapter come from the v4 design (`docs/syntax.md`, section 1).

### What folds at compile time and what costs steps

In a steps program the rule is short: one line is one step. In a kernel, cost follows from terms, inputs and outputs:

| Construct | At compile time | On the DSP, per lane |
| --- | --- | --- |
| `const`, `-D NAME=VALUE` | Folds to a number | Nothing |
| `for i in a..b { }` | Unrolls, at most 4,096 iterations in a file | The steps of each copy |
| `let x = e` | Binds `x` to a number or a sum of terms | Nothing by itself. Each use of `x` emits its terms again |
| `fn f(...) = e`, `x \|> f(a)` | Inlines the body at each call | The terms of the body |
| `if`, `match` | Picks one branch; the other is never checked | The terms of the chosen branch |
| `\|> x2clamp` (last stage) | Sets the output's shift mode | Nothing extra: SHIFT is a field of the output's MWT step |
| A term, `c * x` | A literal `c` takes one shared COEF slot per distinct value | One multiply-add step |
| A `coef` alone | Becomes the coef times avr's constant word | One multiply-add step |
| An input element | | One MRD and one `mems[k] = mem`, one MADRS, one MEMS |
| An output element | | One MWT step, one MADRS |
| A `coef` element | | One COEF |
| A `shared coef` element | | One COEF for all lanes together |

Two consequences follow. A `let` is a name, not a register: `h + h` with `let h = 0.25 * x` costs two multiply-add steps. And a parameter the body never uses still costs its MADRS, MEMS or COEF slots, because the signature, not the body, sets the lane's memory layout.

### A type says where the data lives

`i16` is a stream element in sound RAM, `coef` is a COEF slot set per lane, and `shared coef` is one COEF slot for all lanes. Because the type says this, a kernel needs no `in`, `out` or `uniform` keyword: parameters are inputs, and outputs follow `->`. A `let` takes its type from the right side, since a local value is always a number or a sum of terms.

`shared coef` plays the part of the DSP Linker's global coefficients, "coefficient data (data stored in the coefficient RAM on the DSP) that may be shared among multiple Effect modules" (SEGA, ST-070, chapter 4, "Definition / Use / Cancellation of Global Coefficients", page 18). In srldsp the lanes of one kernel share them.

### Every name is bound once

`let` is immutable and each output element is assigned exactly once. There is no `mut` and no reassignment, so you can find the one line that defines any value. The DSP has no variables to reassign in any case: a value lives in ACC for one step, then in TEMP, MEMS or sound RAM.

### Data flows left to right

`x |> f(a)` means `f(x, a)`, and a pipeline may end in a shift mode (`|> x2clamp`) that sets how the result is stored. The pipe is an inline call and costs nothing. srldsp has no function values at run time, so it has no `>>` composition, currying or partial application.

### Choices happen at compile time

`if` and `match` are expressions, and a block `{ let ...; e }` has a value. All of them fold before scheduling, because the SCSP DSP has no branches: every step runs every sample. The four shifter modes are the one built-in enumeration.

### Little ceremony, one spelling

A newline ends a statement, commands take arguments without parentheses (`ring 16k`, `nop 2`, `align odd`), and blocks use braces. Each bit has one spelling, so a source, its listing and `disasm` output read the same. The text `disasm` prints for a step is the text you write in `steps { }`.

### What the language leaves out

- Traits and generics. The SCSP dialect has two element types and one coefficient type, so there is nothing to dispatch on.
- Mutation and loops that run on the DSP. A step program has no jumps; a `for` loop always unrolls.
- Recursion. A `fn` is inlined, so a call to itself is refused.
- User enumerations and records. SCSP data is flat arrays and COEF slots; records arrive with the SCU vector types in a later stage.
- Nonlinear operations (`abs`, `min`, `max`). The shifter only saturates or wraps, and a step has no compare or select.

## 3. Getting started

### The srldspc tool

`modules_extra/srldsp/tool/srldspc.sh` builds `srldspc` on first use into `$SRLDSPC_CACHE` (default `/tmp/srldspc`) and runs it. It needs a host `g++` with C++20 and `gcc`. A Saturn project that lists `MODULES_EXTRA = srldsp` gets `$(SRLDSPC)` and a pattern rule that turns `room.sdsp` into `room.sdsp.h`.

![srldspc toolchain](diagrams/toolchain.png)
*Figure 3. The srldspc toolchain: sources, commands and outputs*

The extension picks the dialect: `.sdsp` is SCSP, `.udsp` and `.asm` are SCU. A `.sdsp` file holds one step program or one kernel, never both.

#### COMMAND: check
__Syntax:__ `srldspc.sh check FILE.sdsp|FILE.exb [-D NAME=VALUE] [--nofl-bit 8|15] [-q]`

__Description:__ Parses and checks a source, or reads and checks an EXB image. Prints `FILE: ok, N of 128 steps` for a step program, or `FILE: ok, kernel NAME, N steps per lane, up to M lanes` for a kernel. `-q` hides warnings. Returns 1 on errors.

#### COMMAND: build
__Syntax:__ `srldspc.sh build FILE.sdsp -o DIR [-D NAME=VALUE] [--nofl-bit 8|15]`

__Description:__ For a step program, writes `DIR/STEM.exb` (1344 bytes), `DIR/STEM.lst` (step number, word and text of every non-zero step, with its source line) and `DIR/STEM.sdsp.h`. The header holds `SRLDSP_STEM_DATA[1344]`, `SRLDSP_STEM_STEPS` and a `SrlDspImage` named `SRLDSP_STEM`. STEM is the file name without its extension, in capitals for the C names. For a kernel, writes `STEM.lst` and `STEM.sdsp.h` with an `AvrKernel` named after the kernel.

#### COMMAND: report
__Syntax:__ `srldspc.sh report FILE.sdsp [-D NAME=VALUE]`

__Description:__ Kernels only. Prints steps, MADRS, MEMS and COEF per lane, the fixed cost of avr's counter, the lane count and the resource that stops one more lane.

#### COMMAND: run
__Syntax:__ `srldspc.sh run FILE.sdsp|FILE.exb [--in in.wav] [--out out.wav] [--impulse] [--tail SECONDS]`

__Description:__ Runs a step program on the host model. WAV channels go to MIXS 0 and 1 (a mono file feeds both); EFREG 0 and 1 come out as a 2-channel WAV, clamped to 16 bits. A 16-bit WAV sample reaches the DSP as `sample << 8`. Without `--in`, or with `--impulse`, the input is 1 second of silence with one sample of 32767 at the start and no tail. After a WAV input, `run` appends 1 second of silence unless `--tail` says otherwise. The default output is `STEM.out.wav`.

> __Note:__ `run` clears ACC, FRC_REG, Y_REG, ADRS_REG and the read latch at the start of every sample, as MAME does. If any memory step lacks `nofl`, `run` first fills sound RAM with the float encoding of zero. `run` feeds only MIXS 0 and 1, so a program that reads EXTS produces silence.

#### COMMAND: disasm
__Syntax:__ `srldspc.sh disasm FILE.exb [-o FILE.sdsp]`

__Description:__ Writes a step source for an EXB image. Steps that no field list reproduces exactly come out as `raw` words, and the tool prints how many. Disassembly then `build` gives the same bytes for all 7 SEGA images in `modules/sgl/DSP/` and for avr's geometry programs (`tests/run_tests.sh`).

### Your first effect program

`tests/good/gain.sdsp` halves MIXS 0 and sends it to EFREG 0:

```
// Halves MIXS[0] and sends it to EFREG[0]. An impulse of 32767 must come out as 16383.
coef half = 0.5
steps {
    @0 in = mixs[0], acc = in * half
    @1 efreg[0] += out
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

The first sample of `/tmp/gain.wav` is 16383; the test suite checks that value. `/tmp/out/gain.lst` reads:

```
; gain.EXB  ring 8k words  NOFL bit 8
; 2 steps used of 128
  0  0000A80000020000  in = mixs[0], acc = in * coef[0]  ; line 4
  1  0000000010000000  efreg[0] += out  ; line 5
```

On the Saturn, the generated header gives the EXB bytes:

```
#include "gain.sdsp.h"     /* SRLDSP_GAIN_DATA[1344], SRLDSP_GAIN (SrlDspImage) */
```

Two loaders in the repo read this format, and neither takes the header array straight into the running DSP today:

- `avrEffectFromExb(&fx, SRLDSP_GAIN_DATA, 1344)` reads the image into an `AvrEffect` and measures it, so `avrCompose` can place it beside avr's geometry program. It is declared in `avr/src/avr_effect.h`, not in `INC/`, and the avr README says the composer is host-tested and not wired into `avrInit` yet.
- calypone's `load_dsp_effect("NAME.EFF")` loads a 1280-byte file from CD. It returns `SDRV_ERR_DSP_MEMORY` for any program with MRD or MWT (calypone leaves RBC unset, so there is no ring), and `SDRV_ERR_DSP_OWNER` when avr is in the build.

> __Note:__ The srldsp README and the generated header say to pass `SRLDSP_NAME_DATA` to `load_dsp_effect`. The code disagrees: `load_dsp_effect` takes a CD file name and expects 1280 bytes with no header. Bytes 64 to 1343 of an EXB image have the same layout as calypone's file (COEF, MADRS, gap, MPRO), so `tail -c 1280 gain.exb > GAIN.EFF` should produce a file it accepts. That conversion is untested.

## 4. Language reference: the steps layer

A step file is a header followed by one `steps { }` block. These rules hold in both layers:

- A newline ends a statement when the statement is complete and no `(` or `[` is open. After a binary operator, `,`, `=` or `|>`, a newline is white space. `;` also ends a statement, so `nop 2; align odd` fits on one line.
- Comments are `//` to the end of the line and `/* */`.
- Numbers are decimal or `0x` hex. A number with a decimal point is a fraction where a COEF is meant: an integer is a raw register value, and `0.5` is raw `0x4000` (value x 32768).
- Constant expressions take `| ^ & == != < <= > >= << >> + - * / %`, unary `- ~ !`, parentheses, earlier `const` names, `if` and `match`. Comparisons give 1 or 0. Bit operators need whole numbers. So `@(N * 2 + 1)` and `coef g = if MODE == 1 { 0.5 } else { 0.25 }` both work.

### File header

#### DIRECTIVE: name
__Syntax:__ `name "TEXT"`

__Encoding:__ EXB header bytes 0 to 31.

__Description:__ At most 32 bytes. Strings take `\"`, `\\` and `\xNN`. Without `name`, the image is named after the file (`gain.EXB`).

#### DIRECTIVE: ring
__Syntax:__ `ring 8k | 16k | 32k | 64k`

__Encoding:__ EXB header byte 32 = RBL code 0 to 3.

__Description:__ Ring size in words. Other sizes are refused. A program whose memory steps use the ring (TABLE clear) without a `ring` line gets a warning and an 8K ring.

#### DIRECTIVE: const
__Syntax:__ `const NAME = expr`

__Description:__ A compile-time number. `-D NAME=VALUE` on the command line defines one too, and overrides a `const` of the same name in the source.

> __Note:__ A `const` or `-D` value that is a whole number loses its decimal point. `const G = -1.0` then `coef a = G` stores raw `0xFFFF` (with a low-bits warning), not -1.0 (`0x8000`), and `const H = 0.5 + 0.5` then `coef c = H` stores raw 1 instead of refusing 1.0. `-D G=-1.0` gives the same result. Write such values directly in the `coef` line (`coef a = -1.0`). The fault is in srldspc, not in the hardware. The kernel layer is not affected, because a literal coefficient there is always a fraction.

#### DIRECTIVE: coef
__Syntax:__ `coef NAME = value` or `coef NAME @n = value` or `coef[n] = value`

__Encoding:__ COEF[n], 16 bits, big-endian at EXB offset 64 + 2n.

__Description:__ Sets a coefficient slot (0 to 63). Without `@n` or `[n]`, the lowest free slot is used. A name can then stand for `coef[n]` in a Y operand. Decimal values must be in [-1, 1) and round to steps of 1/4096; integer values must fit 16 bits.

__Flags:__ Warnings: "COEF 0.3 stored as 0.300049 (13-bit steps of 1/4096)" and "COEF low 3 bits are not stored by the hardware".

> __Note:__ The largest COEF is 4095/4096 (0.999755859375). For a gain of 1, use 0.5 and `shift x2clamp`.

#### DIRECTIVE: madrs
__Syntax:__ `madrs NAME = value` or `madrs NAME @n = value` or `madrs[n] = value`

__Encoding:__ MADRS[n], 16 bits, big-endian at EXB offset 192 + 2n.

__Description:__ Sets a memory address slot (0 to 31) to a word offset 0 to `0xFFFF`. Names work in `mrd` and `mwt`.

#### DIRECTIVE: hdr
__Syntax:__ `hdr[n] = value`

__Encoding:__ EXB header byte n, for n = 33 to 63.

__Description:__ Keeps header bytes that `disasm` found, so an image rebuilds byte for byte. Bytes 0 to 32 belong to `name` and `ring`.

#### DIRECTIVE: steps
__Syntax:__ `steps { line... }`

__Description:__ The program. Each line is a step line, `nop` or `align odd`. One file holds one `steps` block and no kernel.

### Statements in the steps block

#### STATEMENT: step line
__Syntax:__ `[@n] field {, field}`

__Description:__ Writes one step. `@n` pins the step number (0 to 127) and takes a constant expression; without it the step follows the previous line. Each field may appear once. Writing the same step number twice is an error.

__Example:__ `@7 mems[3] = mem, acc = temp[2] * quarter - acc, shift x2clamp`

#### STATEMENT: nop
__Syntax:__ `nop [count]`

__Description:__ Skips `count` steps (default 1). Skipped steps stay zero.

#### STATEMENT: align
__Syntax:__ `align odd`

__Description:__ Skips one step if the next step number is even, so that the next memory step falls on an odd step.

#### FIELD: raw
__Syntax:__ `[@n] raw 0xWORD`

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
__Syntax:__ `mrd ADDR [table] [nofl] [adreb] [nxadr]` and the same for `mwt`. ADDR is `madrs[n]` or a MADRS name.

__Encoding:__ MRD (bit 29) or MWT (bit 30), MASA (bits 2 to 6) = n, TABLE (bit 31), NOFL (bit 8, or 15 with `--nofl-bit 15`), ADREB (bit 1), NXADR (bit 0).

__Description:__ One sound RAM read or write per step, on odd steps only. `mrd` latches the word; `mems[n] = mem` stores it later. `mwt` writes the shifter output. The flags follow ADDR on the same line, in any order.

__Flags:__ `table`: do not add DEC, wrap at 64K words. `nofl`: raw 16-bit words instead of floats. `adreb`: add ADRS_REG. `nxadr`: add 1.

#### FIELD: mems[n] = mem
__Syntax:__ `mems[n] = mem`

__Encoding:__ IWT (bit 37), IWA (bits 32 to 36) = n.

__Description:__ Stores the latched read in MEMS n (0 to 31). Put it at least 2 steps after its `mrd` (Figure 2). If the same step selects `in = mems[n]`, INPUTS is the new value.

#### FIELD: shift
__Syntax:__ `shift clamp | x2clamp | x2wrap | wrap`

__Encoding:__ SHIFT (bits 20 and 21) = 0, 1, 2, 3.

__Description:__ The shifter mode for this step. It applies to every store in the step: `temp`, `efreg`, `frc`, `adrs = out` and `mwt`. The default is `clamp`.

### A complete step program

`tests/good/readme.sdsp` uses every kind of line:

```
// The example from the README. It must keep building.
name "demo"                     // EXB header text, up to 32 bytes
ring 16k                        // 8k, 16k, 32k or 64k words (RBL)
const GAIN = 0.5
coef half = GAIN                // lowest free COEF slot; coef[7] = 0.25 and coef q @7 = 0.25 pick the slot
madrs tap = 0x1000              // integers are raw; a decimal point means a fraction (COEF only)

steps {
    @0 in = mixs[0], acc = in * half              // X * Y; no B means + 0
    @1 temp[2] = out                              // store the previous step's ACC through the shifter
    @5 mrd tap adreb nxadr                        // memory operations only on odd steps
    @7 mems[3] = mem, acc = temp[2] * coef[7] - acc, shift x2clamp
    @9 efreg[1] += out, mwt madrs[9] table nofl
    nop 2; align odd                              // skip 2 steps, then to the next odd step
    raw 0x0000A80000020000                        // a whole word, for anything the fields cannot say
}
```

`disasm` prints the same shape: `name`, `ring`, `hdr[n] = v`, `coef[n] = 0xHHHH   // 0.xxxx`, `madrs[n] = 0xHHHH`, then `steps { }` with one `@N fields` line per non-zero word.

## 5. Language reference: the kernel layer

### What a kernel is

A kernel says what each output element is, as a sum of terms. `srldspc` schedules the steps of one lane: read one element of every input from sound RAM, compute every output, write each one back. avr places as many lanes side by side as the DSP has room for, behind its 10-step counter preamble, so each sample processes one element per lane.

```
// 3x4 matrix transform of one vertex: o = M * (v, 1). Each lane has its own matrix, as avr's geometry program does.
// COEF is value * 32768 (so 0x4000 is 0.5); the translation column is in output units * 128.
kernel transform(v: i16[3], m: coef[3][4]) -> o: i16[3] {
    for r in 0..3 {
        o[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3]
    }
}
```

`std/transform.sdsp` compiles to 18 steps per lane; 5 lanes fit, and MADRS stops the sixth.

### File layout

A kernel file holds `const` and `fn` declarations, then one `kernel`. A `fn` must come before the kernel that calls it. A file is a kernel file when it has `kernel` at the top level; such a file cannot hold a `steps` block.

#### STATEMENT: kernel
__Syntax:__ `kernel NAME(param {, param}) -> output { statement... }` or `kernel NAME(param {, param}) -> (output {, output}) { statement... }`

__Description:__ One kernel per file. A `param` is `NAME: TYPE` with an `i16`, `coef` or `shared coef` type; an `output` is `NAME: i16` or `NAME: i16[n]`. Statements in the body are output assignments, `let`, `for` and `const`. Every output element must be assigned exactly once.

__Example:__ `kernel k(x: i16[2]) -> (o: i16[2], w: i16) { ... }`

#### TYPE: i16
__Syntax:__ `NAME: i16` or `NAME: i16[n]`

__Description:__ A stream in sound RAM, one 16-bit element per lane per sample, read and written raw (NOFL). `n` is 1 to 31. As a parameter it is an input; after `->` it is an output. Each input element costs one MADRS and one MEMS per lane; each output element costs one MADRS per lane.

> __Note:__ `f16` is refused ("f16 elements are not supported yet; use i16").

#### TYPE: coef
__Syntax:__ `NAME: coef`, `NAME: coef[a]`, `NAME: coef[a][b]`

__Description:__ COEF values the game sets at run time, one set per lane, row-major. Each element costs one COEF per lane. Dimensions are 1 to 64.

#### TYPE: shared coef
__Syntax:__ `NAME: shared coef`, `NAME: shared coef[a]`, `NAME: shared coef[a][b]`

__Description:__ One set of COEF values for all lanes. It costs its COEF slots once, whatever the lane count. Only a coef can be shared; `x: shared i16` is refused.

### Terms and output stages

#### EXPRESSION: term
__Syntax:__ `coefficient * input`, `input * coefficient`, or a coef element alone

__Description:__ A coefficient is a coef element or a number (a literal, a `const` or a loop variable). Literals must be in [-1, 1) and round to 1/4096; they go into the shared COEF area, one slot per distinct value. A coef alone multiplies avr's constant word (256 in sound RAM), which adds raw / 128 output units: a translation. Terms join with `+` and `-`.

__Example:__ `o = 0.375 * x - 0.25 * y |> x2clamp` (`std/half.sdsp`)

> __Note:__ Negate a literal (`-0.5 * x`), not an input or a coef. For a negative coef term, store a negative value in the coef.

#### EXPRESSION: shift stage
__Syntax:__ `OUTPUT = expr |> clamp | x2clamp | x2wrap | wrap`

__Description:__ The shifter mode for this output's write, default `clamp`. A shift mode can only end the expression of an output, and nothing may follow it. Since COEF stays below 1.0, use `x2clamp` for gains up to 2.

### Names, functions and choices

#### STATEMENT: let
__Syntax:__ `let NAME = expr`

__Description:__ Binds NAME to a number or a sum of terms. It costs nothing until you use it, and each use emits its terms again. A `let` inside a `for` body lives for one iteration; a name can be bound only once in its scope, and cannot reuse the name of a parameter or `const`.

__Example:__ `let key = n |> dot3(l0)`

#### DECLARATION: fn
__Syntax:__ `fn NAME(param {, param}) = expr`

__Description:__ An inline function. Each call is replaced by the body with the parameters bound to the arguments. A parameter is `NAME: i16` or `NAME: i16[n]` (an input element or input array), `NAME: coef` or `NAME: coef[a]...` (a coef element or a coef array of the same shape), or `NAME: val` (any sum of terms). The body sees its parameters, the file's `const` names and other `fn`s, but not the kernel's names. A `fn` cannot call itself, and its body cannot hold a shift stage.

__Example:__ `fn dot3(v: i16[3], w: coef[3]) = w[0] * v[0] + w[1] * v[1] + w[2] * v[2]`

#### EXPRESSION: pipeline
__Syntax:__ `expr |> f [ ( args ) ] { |> g [ ( args ) ] } [ |> shiftmode ]`

__Description:__ `x |> f(a, b)` is `f(x, a, b)`, and `x |> f` is `f(x)`. A pipeline reads left to right and costs only the terms of the inlined bodies.

__Example:__ `shade = n |> dot3(l) |> bias(ambient) |> x2clamp` (`tests/good/bright.sdsp`)

#### EXPRESSION: if
__Syntax:__ `if cexpr { block } else { block }` or `if cexpr { block } else if ...`

__Description:__ The condition must fold to a constant. Only the chosen branch is checked and lowered, so the other branch may hold terms that would not build. `else` is required.

__Example:__ `let pose = if MODE == 1 { 0.5 * a[i] } else { a[i] |> mix2(b[i], s, t) }`

#### EXPRESSION: match
__Syntax:__ `match cexpr { pattern => expr, ..., _ => expr }`

__Description:__ The selector must fold to a whole number. A pattern is a number, a range `lo..hi` (the end is exclusive, as in `for`) or `_`. The first matching arm wins. A `match` needs a `_` arm. Patterns cannot be negative numbers; match on `X + 1` if you need that. An arm is an expression or a block, and a trailing comma before `}` is fine.

__Example:__ `o = match TAPS { 1 => 0.5 * a, _ => 0.25 * a + 0.25 * b }`

#### EXPRESSION: block
__Syntax:__ `{ let NAME = expr ... expr }`

__Description:__ The value of a block is its last expression. Its `let` names end with the block.

#### STATEMENT: for, const
__Syntax:__ `for i in a..b { ... }`, `const NAME = expr`

__Description:__ Loops unroll at compile time, from `a` up to `b - 1`, at most 4096 iterations in total. The loop variable works in indexes and as a literal coefficient. `-D NAME=VALUE` overrides a `const`.

### What the kernel layer refuses, and why

Each term is one coefficient times one input. The kernel layer does not accept:

- `abs`, `min`, `max` and `clamp0`. The shifter can only saturate or wrap, and a step has no compare or select. The checker answers "unknown function" or "unknown name" for them. Do them on the SH-2.
- `f16` elements. Only raw 16-bit arrays work.
- A product of two inputs ("two inputs cannot be multiplied"). The hardware can do it through Y_REG at 13 bits; use the steps layer.
- A literal times a coef, an input alone, a bare number, and a subtracted or negated coef.

This file is refused on purpose:

```
// Refused: a literal times a coef is not a term.
kernel tint(c: i16[3], off: coef[3]) -> o: i16[3] {
    for i in 0..3 {
        o[i] = 0.5 * off[i] + 0.25 * c[i]
    }
}
```

The checker answers `tint_bad.sdsp:4:16: error: each term is one coefficient times one input`. `tests/bad_kernel/` holds one refused source per rule.

### The lane model and the lane count

The scheduler places, for input element k, an MRD on step 1 + 2k (TABLE, ADREB, NOFL) and its `mems[k] = mem` on step 3 + 2k, so MEMS k is ready at step 4 + 2k. Each output is a chain of multiply-adds; its first term sets ZERO, the rest add to ACC. Terms run in the order their inputs arrive, with the constant word first. The MWT of each output goes on the odd step right after its chain, and the next chain starts in that same step. No MWT can come before step 2 x inputs + 1, so a lane with many inputs starts with a run of reads. Lanes have an even number of steps, so odd steps stay odd when avr stacks them after the 10-step preamble.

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

This kernel passes the checker and shows a shared and a per-lane coef:

```
// Each lane scales an RGB triple by one shared gain and adds its own offset. Gains up to 2 with x2clamp.
kernel tint(c: i16[3], g: shared coef, off: coef[3]) -> o: i16[3] {
    for i in 0..3 {
        o[i] = g * c[i] + off[i] |> x2clamp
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

`build` writes `tint.lst` (the lane with canonical slot numbers) and `tint.sdsp.h`, which defines `SRLDSP_TINT` (an `AvrKernel`), `SRLDSP_TINT_STEPS_PER_LANE` and one `SRLDSP_TINT_UNIFORM_<NAME>` index per coef parameter, in parameter order: `SRLDSP_TINT_UNIFORM_G 0`, `SRLDSP_TINT_UNIFORM_OFF 1`. The C names keep the word UNIFORM from the old syntax, so code written against older headers still compiles.

## 6. Worked example: fn, pipelines and match

This chapter builds one kernel with every v4 construct, then reads its cost from `report` and the listing.

### The task

A game animates a mesh by blending two key poses, `a` and `b`, with weights `s` and `t` that change each frame. Each lane also adds its own offset `d`, and the result is doubled and saturated so that the weights can sum to more than 1. A cheaper build skips the blend and copies pose `a`.

```
// Blends two key poses of a vertex and adds a per-lane offset, doubled and saturated.
// MODE picks the blend at compile time: srldspc build -D MODE=1 copies pose a and skips the blend.
const MODE = 2

fn mix2(x: i16, y: i16, s: coef, t: coef) = s * x + t * y
fn offset(v: val, d: coef) = v + d

kernel morph(a: i16[3], b: i16[3], s: shared coef, t: shared coef, d: coef[3]) -> o: i16[3] {
    for i in 0..3 {
        let pose = match MODE {
            1 => 0.5 * a[i],
            _ => a[i] |> mix2(b[i], s, t),
        }
        o[i] = pose |> offset(d[i]) |> x2clamp
    }
}
```

### Line by line

`const MODE = 2` is the default variant; `-D MODE=1` on the command line replaces it in `check`, `build` and `report`.

`mix2` takes two input elements and two coef elements, and its body is two terms. `offset` takes `v: val`, any sum of terms, and adds one more term: a coef alone, which multiplies avr's constant word. Neither `fn` costs anything by itself.

The signature says where every value lives. `a` and `b` are 3-element streams in sound RAM. `s` and `t` are shared coefs, one COEF slot each for all lanes, because every vertex of the mesh uses the same blend weights. `d` is a per-lane coef array, 3 COEF slots per lane.

`for i in 0..3` unrolls into 3 copies. In each copy, `let pose` binds a sum of terms. `match MODE` picks one arm before scheduling; the other arm is skipped and never checked. In the default arm, `a[i] |> mix2(b[i], s, t)` is `mix2(a[i], b[i], s, t)`, which expands to `s * a[i] + t * b[i]`.

The last line pipes `pose` through `offset` and ends with `|> x2clamp`, so each output is `2 * (s * a[i] + t * b[i] + d[i])`, saturated. The doubling applies to the whole sum, so the offset `d` doubles too.

### The cost, from report

```
srldspc.sh report morph.sdsp
kernel morph: 6 in, 3 out, 9 multiply-adds per lane
resource  per lane  fixed  limit  lanes
steps     22        10     128    5
MADRS     9         2      32     3
MEMS      6         2      32     5
COEF      3         4      64     20
lanes: 3 (MADRS stops the next one)
elements per sample: 3, or 132300 per second at 44.1 kHz, before the SH-2's batch start and wait
```

The numbers follow from the table in [chapter 2](#what-folds-at-compile-time-and-what-costs-steps). Three outputs of three terms each give 9 multiply-adds. Six input elements and three output elements take 9 MADRS per lane, so 3 lanes use 29 of 32 and a fourth would need 38. The shared COEF count of 4 is `s`, `t` and avr's 2 counter increments.

With `-D MODE=1`:

```
srldspc.sh report morph.sdsp -D MODE=1
kernel morph: 6 in, 3 out, 6 multiply-adds per lane
resource  per lane  fixed  limit  lanes
steps     18        10     128    6
MADRS     9         2      32     3
MEMS      6         2      32     5
COEF      3         5      64     19
lanes: 3 (MADRS stops the next one)
elements per sample: 3, or 132300 per second at 44.1 kHz, before the SH-2's batch start and wait
```

The lane drops to 6 multiply-adds and 18 steps, and the literal 0.5 takes one more shared COEF. The lane count does not change: `b`, `s` and `t` are still parameters, so each lane still reads all 6 input elements. To gain lanes, the cheap variant needs its own kernel without `b`.

### The listing

`srldspc.sh build morph.sdsp -o out` writes `out/morph.lst`. The default variant reads:

```
; kernel morph: lane of 22 steps, canonical slot numbers (lane 0)
; MADRS in 0..5, out 6..8; MEMS in 0..5, const 6; COEF: 3 per lane, 2 shared (numbered from 3)
; uniform s (shared): 1 element(s) at shared slot 0
; uniform t (shared): 1 element(s) at shared slot 1
; uniform d: 3 element(s) at lane slot 0
  1  00000000A0000102  mrd madrs[0] table nofl adreb
  3  00000020A0000106  mrd madrs[1] table nofl adreb, mems[0] = mem
  5  00000021A000010A  mrd madrs[2] table nofl adreb, mems[1] = mem
  7  00000022A000010E  mrd madrs[3] table nofl adreb, mems[2] = mem
  9  00000023A0000112  mrd madrs[4] table nofl adreb, mems[3] = mem
 10  0000A18000020000  in = mems[6], acc = in * coef[0]
 11  0000A024A0010716  in = mems[0], acc = in * coef[3] + acc, mrd madrs[5] table nofl adreb, mems[4] = mem
 12  0000A0C000010800  in = mems[3], acc = in * coef[4] + acc
 13  00000025C010011A  mwt madrs[6] table nofl adreb, mems[5] = mem, shift x2clamp
 14  0000A18000020200  in = mems[6], acc = in * coef[1]
 15  0000A04000010600  in = mems[1], acc = in * coef[3] + acc
 16  0000A10000010800  in = mems[4], acc = in * coef[4] + acc
 17  00000000C010011E  mwt madrs[7] table nofl adreb, shift x2clamp
 18  0000A18000020400  in = mems[6], acc = in * coef[2]
 19  0000A08000010600  in = mems[2], acc = in * coef[3] + acc
 20  0000A14000010800  in = mems[5], acc = in * coef[4] + acc
 21  00000000C0100122  mwt madrs[8] table nofl adreb, shift x2clamp
```

Each output is three multiply-add steps and one MWT. Step 10 is `d[0]` times the constant word in MEMS 6. Step 12 reads `b[0]` (MEMS 3), whose MRD sits at step 7 and whose `mems[3] = mem` sits at step 9. The MWT at step 13 stores the ACC of step 12 through the shifter in `x2clamp` mode.

### fn and pipelines cost nothing

The same kernel with the functions written out builds to the same lane words:

```
// morph.sdsp with MODE = 2 and the fns written out.
kernel morph(a: i16[3], b: i16[3], s: shared coef, t: shared coef, d: coef[3]) -> o: i16[3] {
    for i in 0..3 {
        o[i] = s * a[i] + t * b[i] + d[i] |> x2clamp
    }
}
```

`tests/good/bright.sdsp` and `tests/good/bright_explicit.sdsp` make the same check in the test suite. So does `std/transform.sdsp` written with one `fn` per matrix row; a `coef[4]` parameter takes one row of `m: coef[3][4]`:

```
// std/transform.sdsp with one fn per matrix row.
fn row(v: i16[3], w: coef[4]) = w[0] * v[0] + w[1] * v[1] + w[2] * v[2] + w[3]

kernel transform(v: i16[3], m: coef[3][4]) -> o: i16[3] {
    for r in 0..3 {
        o[r] = v |> row(m[r])
    }
}
```

### match or if

An `if` expresses the same two-way choice. This line in place of the `match` gives the same lane:

```
let pose = if MODE == 1 { 0.5 * a[i] } else { a[i] |> mix2(b[i], s, t) }
```

Use `match` when a constant picks among several variants, and `if` for a yes-or-no test.

## 7. Instruction and bit reference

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
| 1 | ADREB | `adreb` |
| 0 | NXADR | `nxadr` |

The SCSP holds each step as four 16-bit registers, most significant first; an EXB image stores the same word as 8 big-endian bytes. For example, `@7 mems[3] = mem, acc = temp[2] * quarter - acc, shift x2clamp` with `quarter` in COEF 7 encodes as `0x0200202300150E00` (`tests/good/names.lst`).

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

## 8. Programming guide

### Timing rules

The shifter output of step N is the ACC of step N - 1, so store a result in the step right after the one that computed it; any step in between replaces it.

`mrd` at step N makes the word available to `mems[k] = mem` at step N + 2 or later (Figure 2). The checker warns at N + 1: "step 2: IWT is 1 step after the MRD at step 1; the manual needs 2". In the model, the latch changes at the end of the MRD step, so a `mems[k] = mem` in the same step as an MRD stores the previous read. SEGA's images use this to overlap reads: `@7 ... mrd madrs[2], mems[1] = mem` in `DLY.EXB` stores the word that the MRD at step 5 read.

> __Note:__ The checker's 2-step rule cites "the manual", which is not among the SEGA documents used here. The model, after MAME, already delivers the word at N + 1. srldspc keeps 2 until hardware says otherwise, and every SEGA image in the repo keeps 2.

For kernels, these rules decide the lane schedule (see [The lane model and the lane count](#the-lane-model-and-the-lane-count)).

A `mems[k] = mem` with no earlier MRD in the program stores whatever the latch held from the previous sample. The checker warns about it. Don't rely on that value: MAME clears the latch each sample.

### Sample rate and timing arithmetic

All figures follow from 128 steps per sample at 44,100 samples per second.

| Quantity | Value |
| --- | --- |
| Steps per second | 128 x 44,100 = 5,644,800 |
| One step | 1 / 5,644,800 s = 177.2 ns |
| One sample | 22.68 µs |
| Samples per 60 Hz frame | 735 (882 per 50 Hz frame) |
| Delay in samples | milliseconds x 44.1, so 200 ms = 8,820 and 300 ms = 13,230 |
| COEF step | 1/4096 = 0.000244, or -72.2 dB |
| Gain of COEF 0.5, 0.25, 0.125 | -6.0 dB, -12.0 dB, -18.1 dB |
| Kernel throughput | lanes x 44,100 elements per second, or lanes x 735 per 60 Hz frame |

Ring sizes set the longest delay:

| `ring` | RBL | Words | Bytes | Longest delay |
| --- | --- | --- | --- | --- |
| `8k` | 0 | 8,192 | 16 KB | 185.8 ms |
| `16k` | 1 | 16,384 | 32 KB | 371.5 ms |
| `32k` | 2 | 32,768 | 64 KB | 743.0 ms |
| `64k` | 3 | 65,536 | 128 KB | 1,486.1 ms |

A stereo delay needs one ring region per channel. SEGA's echo module shows the arithmetic: 300 ms on each of two channels is 2 x 13,230 = 26,460 words, which matches the module's "26 [kwords]" of delay RAM (ST-069, page 4) and needs a 32K ring.

With feedback `fb`, each repeat of an echo is `fb` times the last, so the echo falls by 60 dB after `60 / (-20 log10 fb)` repeats. For `fb` = 0.375 that is 60 / 8.52 = 7 repeats, or about 1.4 s at 200 ms per repeat.

### The ring buffer and delay lines

A delay line needs one write and one read per sample, both relative to DEC. Write at `DEC + a`, read at `DEC + b`, and the delay is `b - a` samples. This echo writes at offset 0 and reads 8820 samples (200 ms) back:

```
// Mono echo: 200 ms delay with feedback. MIXS[0] in, EFREG[0] out.
name "echo"
ring 16k

coef dry = 0.5
coef fb = 0.375
coef wet = 0.5
madrs now = 0                   // write position: DEC + 0
madrs tap = 8820                // read position: 8820 samples (200 ms) behind the write

steps {
    @0 in = mixs[0], acc = in * dry             // ACC = 0.5 * x
    @1 temp[0] = out, mrd tap                   // TEMP[0] = 0.5 * x; read the delayed word
    @3 mems[0] = mem                            // MEMS[0] = d, 2 steps after the MRD
    @4 in = mems[0], acc = in * fb + temp[0]    // ring input = 0.5 * x + 0.375 * d
    @5 mwt now                                  // store it at DEC + 0
    @6 in = mems[0], acc = in * wet + temp[0]   // output = 0.5 * x + 0.5 * d
    @7 efreg[0] += out
}
```

With `--impulse`, `run` gives 16383 at sample 0, 8190 at sample 8820, 3071 at 17640, 1151 at 26460 and 431 at 35280. Each repeat is 0.375 times the last. The ring must hold the longest delay: 8820 words fit the 16K ring.

SEGA's `DLY.EXB` uses the same pattern with taps at `0x2FFE` and `0x2BFF`; the tests check its echoes at samples 12286 (left, 278.6 ms) and 11263 (right, 255.4 ms).

### Modulated taps with ADRS and FRC

A tap that moves needs a whole-sample offset and a fraction. One `shift wrap` step splits a value into both: `adrs = out` takes bits 12 to 23 and `frc = out` takes bits 0 to 11. Two reads at `adreb` and `adreb nxadr` then interpolate:

```
// Modulated delay tap with linear interpolation. MIXS[0] is the audio, MIXS[1] the delay modulator
// (keep it positive), EFREG[0] the output.
name "vibrato"
ring 8k

coef one = 0.999755859375       // 4095/4096, the largest COEF
coef depth = 0.25
madrs now = 0
madrs base = 400                // shortest delay, in samples

steps {
    @0 in = mixs[0], acc = in * one
    @1 mwt now                                      // ring[DEC] = x
    @2 in = mixs[1], acc = in * depth               // delay offset in 1/4096 sample units
    @3 frc = out, adrs = out, shift wrap            // FRC = fraction, ADRS = whole samples
    @5 mrd base adreb                               // d0 = ring[DEC + 400 + ADRS]
    @7 mrd base adreb nxadr, mems[0] = mem          // d1 = the next word; MEMS[0] = d0
    @8 in = mems[0], acc = in * frc                 // d0 * f
    @9 in = mems[0], acc = in * one - acc, mems[1] = mem   // d0 * (1 - f); MEMS[1] = d1
    @10 in = mems[1], acc = in * frc + acc          // + d1 * f
    @11 efreg[0] += out
}
```

A constant 6432 on MIXS 1 reaches the DSP as 6432 x 256 = 1,646,592; times 0.25 that is 411,648, so ADRS = 411,648 >> 12 = 100 and FRC = 2048 (one half). The tap sits 100.5 samples past `base`. Fed a stereo WAV with an impulse on the left and 6432 on the right, `run` gives 16368 at sample 500 and 16376 at sample 501. `VC_PS.EXB` builds its pitch shifter from the same idiom, with modulators on MIXS 6 to 9.

### Coefficient slots

COEF is the only per-step constant, and the CPU can rewrite it while the program runs. SEGA's filter module relies on that: "This module can be used as a dynamic filter by dynamically rewriting the filter coefficients with the sound CPU" (SEGA, ST-069, "Filter", page 9). The Linker could also attach coefficient table files to an executable: "data files containing binary data of the A00H size, and their extension is '.TBL'. They are used by the dynamic filter module" (SEGA, ST-070, chapter 2, "CoefTables", page 8). An EXB image has no room for them.

Name slots with `coef NAME = value` and let the parser pick numbers, or pin them with `@n` when the CPU side needs fixed indexes. `disasm` prints slots by number, since an EXB image doesn't keep names.

### Fixed point and gain

Full scale is 24-bit: -0x800000 to 0x7FFFFF stands for -1.0 to just under 1.0. MIXS arrives multiplied by 16 and EXTS by 256, so both reach 24 bits. A raw 16-bit sound RAM word reads as `word << 8`.

A COEF value is raw / 32768 with 13 significant bits, so the multiply is `X * (raw >> 3) >> 12`. Gains at or above 1.0 need the shifter: compute half the gain, then store with `x2clamp` (saturates) or `x2wrap` (wraps). EFREG receives the shifted value divided by 256, a 16-bit sample. In a kernel, a term gives `input * raw / 32768` output units, and a coef alone adds `raw / 128`, because it multiplies the constant word 256.

### The zero word and float rings

In the float format the word 0 means +0.5 of full scale, so a cleared ring plays as a DC step until the program overwrites it. `run` avoids this by filling sound RAM with the float encoding of zero (`scspdsp_pack(0)` in the model); on the Saturn, fill the ring the same way before you start the program. Rings read with `nofl` start at silence. SEGA's images use the float format throughout, and none of them sets NOFL or TABLE.

## 9. Sound RAM layout and ring placement

Sound RAM is 512 KB, 262,144 words, at `0x25A00000` on the SH-2 and `0x000000` on the 68000. The DSP, the 68000 sound driver, the sample data and avr all share it, and nothing in the hardware keeps them apart. The ring is the part the DSP writes.

### Where the ring sits

RBP is 6 bits in units of 4K words (8 KB), so it can start the ring at any of 64 positions, from byte offset 0 to `0x7E000`. The ring covers byte offsets `RBP x 0x2000` to `RBP x 0x2000 + ring bytes - 1`. Because the address is masked to the ring size before RBP is added, the ring doesn't need to be aligned to its own size; any 8 KB boundary works. Keep the whole ring inside the 512 KB. In the model an address past the end reads 0 and drops writes; the hardware behaviour is not known.

A TABLE address is masked to 16 bits instead, so table reads and writes reach up to 64K words (128 KB) from RBP whatever the ring size. avr's engine 2 depends on this, and it is unverified on hardware ([chapter 12](#12-hardware-and-simulator-status)).

The EXB image holds RBL but not RBP. The loader chooses RBP and writes RBC.

### Rules for placing a ring

1. Pick the ring size from the longest delay ([Sample rate and timing arithmetic](#sample-rate-and-timing-arithmetic)).
2. Find a free region of that size on an 8 KB boundary, away from the 68000 vectors and program at the bottom of sound RAM, the driver's work area and the sample data.
3. Write RBC with RBP = byte offset / `0x2000` and RBL = the size code from the image.
4. Fill the ring with the float encoding of zero if the program reads it without `nofl`.
5. Clear MPRO, load COEF and MADRS, then load MPRO, as calypone and avr do.

### How the repo's drivers use sound RAM

| Owner | Region (byte offsets) | Notes |
| --- | --- | --- |
| avr engine 1 | `0x000` to `0x3FF` 68000 vectors, `0x400` to `0x587` avr's 68000 program, `0x600` to `0x61B` shared block, `0x61C` to `0xFFF` stack | Main ring at `0x4000`, `0x8000`, `0x10000` or `0x20000` for `AVR_RING_RBL` 0 to 3, with a parking ring right after it |
| avr engine 2 | A 128 KB window at `AVR_WINDOW_BASE`, default `0x5E000` to `0x7E000` (RBP 47) | Takes only the DSP and the window. Its programs use TABLE addresses |
| calypone | Samples up to `0x7F000` by default | `pcm_reserve_top(offset)` lowers the end. calypone leaves RBC unset and refuses effect programs with MRD or MWT |

Beside calypone, call `pcm_reserve_top(avrWindowBase())` before you load samples, so samples stop below avr's window. A ring for your own effect needs the same treatment: reserve the top of sound RAM, then place the ring there.

### SEGA's rule for loading sound RAM

Stopping the sound CPU is allowed only while you load its program into sound RAM, through the SMPC's SNDOFF and SNDON commands. SEGA's bulletin adds to the SNDON entry: "Issue this command immediately (within 0.5 seconds) after loading of Sound CPU execution program is completed. If the Sound CPU is stopped and access to the sound RAM from the main system is delayed, the operation of the sound RAM and the SCSP is not guaranteed" (SEGA, ST-TECH-51, Restriction 2). Don't stop the 68000 for a ring fill or a sample load: SEGA prohibits stopping it at any other time.

## 10. SEGA effect modules and SGL's EXB images

### The effect module catalogue

Yamaha's effect module specification lists the modules SEGA planned for the DSP Linker, each a fixed program fragment with its own step count and delay RAM. The table below is SEGA's (ST-069, section 2.0, pages 3 to 9). Values in parentheses are for the subset edition of a module, and SEGA marks every figure as tentative: "The values indicated in the following specifications for number of steps and Delay buffer RAM size are tentative and may be changed during the module development and evaluation stages" (SEGA, ST-069, section 2.0, note 2).

| Module | Effect (SEGA's text) | Steps | Delay RAM (K words) | Page |
| --- | --- | --- | --- | --- |
| Reverb | Generates reverb. | 34 (28) | 15 | 3 |
| Early Reflection | Generates Reverb-type effects using early reflection. | 100 (60) | 13 | 3 |
| Echo (Delay) | Generates echo sounds. | 20 (10) | 26 (13) | 4 |
| Pitch Shifter | Generates three independently pitch-shifted sounds in addition to the direct sound. | 64 (32) | 15 (2) | 5 |
| Chorus | Generates a chorus effect. | 22 | 1 | 6 |
| Flanger | Generates a flanging effect. | 20 | 2 | 6 |
| Symphonic | Generates complex chorus-type pitch changes. | 21 | 1 | 7 |
| Surround | Generates reverb. | 23 | 15 | 7 |
| Voice Cancel | Reduces the volume level of the vocal band that is normally positioned in the center pan position. | 36 | 0 | 7 |
| Auto Pan | Moves sound image to the left/right. | 4 | 0 | 8 |
| Phaser | Generates rotary speaker-type effect. | 22 | 2 | 8 |
| Distortion | Distorts the original sound. | 20 | 0 | 8 |
| Filter | Cuts the specified frequency band. | 5 | 0 | 9 |
| Parametric EQ | Boosts or cuts frequencies around the specified frequency. | 5 | 0 | 9 |

Some of SEGA's parameter ranges from the same pages: Echo delay time 0.1 to 300 ms per channel and feedback -99 to +99%; Reverb time 0.3 s to several tens of seconds; Filter low pass, high pass or band pass from about 30 Hz to 15 kHz; Parametric EQ gain -12 to +12 dB. The Echo module is stereo in full and "mono (simulated stereo)" in the subset; the Early Reflection module is stereo in full and mono in the subset.

Read the table as a budget. 128 steps hold a Reverb, an Echo, a Chorus and a Parametric EQ (34 + 20 + 22 + 5 = 81 steps) with 47 to spare, but their delay RAM (15 + 26 + 1 = 42K words) needs a 64K ring, 128 KB of sound RAM. The Early Reflection module alone takes 100 steps.

### What the DSP Linker did

The Linker joined modules into one DSP program in the order of their IDs: "Linking is performed in the order of module IDs" (SEGA, ST-070, chapter 4, "Module ID Reassignment", page 17). IDs had to increase from input to output; SEGA warns that otherwise "erroneous operations such as oscillation and changes in the sound quality could occur" (ST-070, chapter 4, "Module ID Assignment", page 15). The same rule holds for a hand-written step program: a step that reads TEMP or MEMS must come after the step that writes it in the same sample, or it reads last sample's value.

Two more Linker rules apply to srldsp. The Link command "Checks the number of program steps and whether the available internal memory under the current algorithm structure exceeds the limitations imposed by hardware" (ST-070, chapter 2, "Process Menu", page 9), which is what `srldspc check` and `report` do. And mixing several outputs into one input needed a Mixer module (ST-070, chapter 4, "Connections", page 13); in a step program, that is a chain of `acc = ... + acc` steps.

When you save, the Linker writes the link file (`.YLI`), the expanded executable (`.EXL`, with the program, ring size and coefficient tables) and the binary executable (`.EXB`) (ST-070, chapter 3, page 11). [Appendix C](#appendix-c-exb-image-layout) gives the EXB layout.

### SGL's EXB images

SGL ships 7 EXB images in `modules/sgl/DSP/`. Each disassembles without `raw` steps and rebuilds byte for byte (`tests/run_tests.sh`):

| File | Header name | Steps | Ring | Memory steps | Reads | Writes EFREG | What it does |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `DLY.EXB` | `dly.EXB` | 26 | 16K | 5 | MIXS 0 | 0, 1 | Stereo echo: taps at 12,286 and 11,263 samples (278.6 ms, 255.4 ms) with feedback, TEMP as one-sample delays |
| `REVERB01.EXB` | `Reverb01.EXB` | 36 | 16K | 12 | MIXS 0 | 0, 1 | Reverb; the first echo of an impulse comes at sample 3,719 (84.3 ms) |
| `REVERB02.EXB` | `REVERB.EXB` | 84 | 32K | 33 | MIXS 0 | 0, 1 | Longer reverb; the first echo of an impulse comes at sample 949 (21.5 ms) |
| `3BANDANA.EXB` | `DSP - 3 Band Ana.EXB` | 58 | none | 0 | EXTS 0, 1 | 9, 10, 11, 14, 15 | No memory steps; three outputs besides the stereo pair |
| `BOOTSE.EXB` | `DSP - Jingle.EXB` | 76 | 32K | 17 | MIXS 0 | 0 to 4 | Delay network with five outputs |
| `SURROUND.EXB` | `DSP - StereoSurround.EXB` | 84 | 32K | 32 | EXTS 0, 1 | 14, 15 | Stereo surround on the external input |
| `VC_PS.EXB` | `DSP - VC+PitchS.EXB` | 98 | 32K | 10 | EXTS 0, 1, MIXS 6 to 9 | 12 to 15 | Voice cancel and pitch shift; interpolated taps with `frc`, `adrs = out`, `y = in` and `yhi` |

Steps is the last used step plus 1. The echo times come from `srldspc run FILE.exb --impulse`; `run` feeds only MIXS, so the three images that read EXTS stay silent there. The "What it does" column for `3BANDANA.EXB`, `BOOTSE.EXB` and `VC_PS.EXB` is inferred from the header name and the inputs and outputs; no SEGA document used here describes these files.

```
./srldspc.sh disasm ../../../modules/sgl/DSP/VC_PS.EXB -o /tmp/vc_ps.sdsp
```

The shipped images run longer than the catalogue's tentative figures: `DLY.EXB` takes 26 steps against the Echo module's 20, and `REVERB01.EXB` takes 36 against the Reverb module's 34.

## 11. Saturn integration and the avr interface

### What avr does for you

avr (`modules_extra/avr`) owns the DSP in engine 2 and runs kernels as lanes:

- The counter preamble. Steps 0 to 9 read the constant word and the counter word, compute the element index, load it into ADRS_REG and write the counter back, clamped. The counter starts at `(2047 - n) * 16` for a batch of n elements and parks at index 2047, so the program stops itself after n samples.
- `avrKernelBuild(k, nLanes, mpro, coef)` writes the preamble and nLanes copies of the lane into `mpro[128]`, moves each lane's MADRS, MEMS and COEF numbers, fixes the NOFL bit, and fills the shared and counter COEF values.
- `avrKernelMaxLanes(k, &limiting)` gives the largest lane count and the resource that stops the next one.
- `avrKernelCoefSlot(k, nLanes, uniform, lane, element)` gives the COEF index for one coef element. Pass `SRLDSP_NAME_UNIFORM_X` as `uniform`.
- `avrKernelMadrs(k, nLanes, n, inRegion, outRegion, constWord, counterWord, madrs)` fills the MADRS table so that element i of every region sits at region + i. Each region needs n + 1 words; the last is the pad the parked program keeps rewriting.
- `avrEffectFromExb` and `avrCompose` read an EXB image and place it after the geometry program, with its COEF, MADRS and MEMS numbers moved up.

These functions have no hardware access; the host tests link them. `tests/kernel_test.c` runs every std kernel at its largest lane count on the model through this path and compares each output with a C reference.

### What avr leaves to you

Until S2b adds `avrBeginKernel`, avr has no public call that loads a kernel program into the SCSP. `avrInit` loads its own geometry program. So the kernel path is host-tested only. After S2b, the game will still have to:

- Write sound RAM: the input arrays, the constant word (256) and the start value of the counter word, in avr's window.
- Set every per-lane coef with `avrKernelCoefSlot`, and keep each value in [-1, 1).
- Wait for the batch: one element per lane per sample, so 735 elements take one 60 Hz frame.
- Do anything nonlinear (clamps, absolute values, divides) on the SH-2.

For effect programs, avr's composer runs on the host only. The avr README lists what fits beside the geometry: `DLY.EXB` leaves room for 4 streams, `REVERB01.EXB` for 3, `3BANDANA.EXB` for 2, `BOOTSE.EXB` for 1, and the 84 to 98-step images for none.

Getting EFREG to the speakers is also yours. `avrInit` leaves MVOL at 0 and doesn't key any slots; the caller sets MVOL and the EFSDL and EFPAN of the slots that match the EFREG outputs it writes.

### Rules from SEGA

The 68000 sound CPU has its own restrictions. "The following instructions codes cannot be used in programs for the 68000 Sound CPU installed in the Sega Saturn" lists two: RESET and TAS. To reset the sound CPU and the SCSP, "always have the SMPC issue the reset command from the main system" (SEGA, ST-TECH-51, Restriction 1). Stopping the sound CPU is allowed only during a program load, through SNDOFF and SNDON, as [chapter 9](#segas-rule-for-loading-sound-ram) describes (ST-TECH-51, Restriction 2). avr engine 1 stops and restarts the 68000 this way in `avrInit`; engine 2 doesn't touch the 68000.

The SCSP can interrupt the SH-2 through the SCU: the Sound Request interrupt is bit 6 of the SCU interrupt registers, vector 0x46, level 9 (SEGA, ST-097, section 2.2, Table 2.1). SEGA's example use: "to display the volume level meter on the screen when a CD (Compact Disk) is connected, interrupt from SCSP is used and reported to the main" (ST-097, section 2.2, "Sound-Request Interrupt").

SEGA's development standards set three sound requirements that affect a DSP effect:

- "Always include a sound output setting to switch between stereo and mono audio output" (SEGA, ST-151, section 7.2). An effect that writes a stereo pair must still sound right when the mix is mono, so check that the left and right outputs don't cancel.
- "Sound must be disabled during pause" (ST-151, section 8.3.4). A reverb or echo tail keeps sounding from the ring after the slots stop; set the effect level to 0, or clear the ring, when the game pauses.
- "Audio should be present during the demonstration" (ST-151, section 5.3).

## 12. Hardware and simulator status

### What the model covers

`scspdsp_sim.c` follows MAME's `scspdsp.cpp` (BSD-3, ElSemi and R. Belmont): step order, 24-bit arithmetic, the float PACK and UNPACK, TABLE, ADREB and NXADR addressing, odd-step memory operations, TEMP and ring addressing relative to DEC, EFREG cleared each sample and MIXS cleared after each sample. It differs from MAME in two ways, on purpose: the NOFL bit is selectable, and by default it keeps ACC, FRC_REG, Y_REG, ADRS_REG and the read latch across samples. `srldspc run` turns that off to match MAME. Programs must not rely on either behaviour.

The model does not cover slot output into MIXS, EFREG mixing into the output, or sound RAM timing against other bus masters. Its `pre_step` hook lets tests model an SH-2 write in the middle of a sample.

### What is unverified on hardware

- The NOFL bit position, 8 or 15.
- Whether a TABLE address wraps at 64K words from RBP and ignores RBL.
- The MRD to IWT latency: 2 steps in the checker, 1 in the model.
- Whether ACC and the other registers keep their values from one sample to the next.
- What a ring address past the end of sound RAM does.
- Every srldsp program and kernel: none has run on a Saturn or an emulator with a DSP model.
- avr engine 2's start write race, and the composer's output on real hardware.

The avr README adds that its DSP arithmetic and pipeline timing were checked against the Mednafen and Yabause DSP sources only.

### The NOFL bit question

Mednafen, Yabause and libavr put NOFL at bit 8; MAME puts it at bit 15. The `Samples/Modules - AVR Probe` sample answers the question on a Saturn: it copies one sound RAM word through an MRD, a multiply by about 1.0 and an MWT, once with NOFL at each position, and shows which position gives the raw word back. If it reports 15, build with `--nofl-bit 15` and change `DSP_NOFL_SHIFT` in avr. Kernel headers record their bit, and `avrKernelBuild` moves it, so old headers keep working. SEGA's images never set NOFL, so their round trips don't depend on the answer.

## 13. Troubleshooting

### Debugging checklist

Work through these in order when a program builds but sounds wrong.

1. Run `srldspc.sh check FILE.sdsp` without `-q` and read every warning. A warning about IWT timing, unused bits or a missing `ring` line often names the fault.
2. Build and read the `.lst` file. Each line shows the step number, the word and the canonical text; compare it with what you meant, step by step.
3. Check every store: the step that stores a result must come right after the step that computed it.
4. Check every memory step: odd step number, and its `mems[k] = mem` at least 2 steps later.
5. Check that every step that reads INPUTS has its own `in =` field. Without one, it reads MEMS 0.
6. Check the shift mode of every step with `adrs = out`: `wrap` applies to every store in that step.
7. Run `srldspc.sh run FILE.sdsp --impulse` and look at the first non-zero samples of EFREG 0 and 1. The sample number of each echo gives the delay in samples; divide by 44.1 for milliseconds.
8. For a ring read without `nofl`, make sure the ring starts filled with the float encoding of zero; `run` does this, the Saturn does not.
9. For a program that reads EXTS, test the logic with MIXS first: `run` feeds only MIXS 0 and 1.
10. For a kernel, run `report` and compare the steps and lanes with what you expect from the cost table in [chapter 2](#what-folds-at-compile-time-and-what-costs-steps). Build it with the functions written out and compare the listings.
11. On the Saturn, check RBC (RBP and RBL), MVOL, and the effect send and pan of the slots that play your EFREG outputs before you suspect the program.

### Checker messages

Diagnostics print as `FILE:LINE:COL: error: TEXT` or `FILE:LINE:COL: warning: TEXT`. Warnings don't stop a build; `-q` hides them. The text comes from `tool/lexer.cpp`, `tool/scsp.cpp`, `tool/kernel_scsp.cpp` and `tool/main.cpp`; capitals stand for values.

#### Both layers

| Message | Cause | Fix |
| --- | --- | --- |
| `'target' is gone: the file extension picks the dialect` | A `target scsp` line from the old syntax | Delete the line |
| `unterminated comment`, `unterminated string`, `unknown escape in string`, `unexpected character 'C'` | Lexer | Close the comment or string; strings take `\"`, `\\`, `\xNN` |
| `expected end of line or ';'` | Extra words after a complete statement, such as `mrd tap +adrs +1` | Remove the extra words |
| `unknown name 'X'` | A name that is not a `const`, loop variable, `let`, parameter or COEF name in scope | Declare it, or pass `-D X=VALUE` |
| `bit operators need whole numbers`, `remainder by zero`, `shift count must be 0..62` | Constant expression | Use whole numbers and a valid count |
| `X must be a whole number`, `X N is out of range LO..HI` | An index, step number, array size or value | Use a whole number in the range shown |
| `match needs a '_' arm`, `expected a number, a range or '_'`, `expected a number after '..'` | `match` | Add `_ => ...`; patterns are numbers or `lo..hi` |
| `expected 'else'` | `if` without `else` | Add an `else` branch |

#### Steps layer errors

| Message | Cause | Fix |
| --- | --- | --- |
| `'step' is gone: write '@N fields', or just the fields for the next step` | Old `step` keyword | Delete `step` |
| `asm { } holds SCU code: .sdsp files target the SCSP; move it to a .udsp file` | An `asm` block in a `.sdsp` file | Move it to a `.udsp` file |
| `unknown declaration 'X'` | Unknown top-level word, including `effect` and `fn` | Use `name`, `ring`, `hdr`, `const`, `coef`, `madrs` or `steps` |
| `EXB name is longer than 32 bytes` | `name` | Shorten it |
| `ring size must be 8k, 16k, 32k or 64k words` | `ring` | Use one of the four sizes |
| `header bytes 0..32 are set with name and ring` | `hdr[n]` with n below 33 | Use `name` or `ring` |
| `COEF V is outside [-1, 1); scale the result with 'shift x2clamp' or split the gain` | Decimal COEF | Halve it and store with `shift x2clamp` |
| `COEF raw value out of 16-bit range` | Integer COEF | Use -32768 to 65535 |
| `COEF N is already set`, `MADRS N is already set` | Two declarations for one slot | Pick another slot |
| `no free COEF slot`, `no free MADRS slot` | All 64 COEF or 32 MADRS slots taken | Share values or reuse slots |
| `unknown MADRS name 'X'`, `unknown field 'X'`, `unknown shift mode 'X'` | Undefined word; `shift x2` is no longer accepted | Declare the name; write `shift x2clamp` |
| `X is set twice in step N (first at column C)` | A repeated field (`in`, `acc`, `memory operation`, `mems write`, `shift` and others) | One of each per step |
| `TRA: temp[A] and temp[B] in one step (X and B share the TEMP read address); first at column C` | Two TEMP reads | Use the same `temp[n]` for X and B, or split the step |
| `X must be 'in' or temp[n]`, `Y must be frc, coef[n], a COEF name, yhi or ylo`, `B must be acc, temp[n] or 0`, `'- 0' is not a valid B operand` | `acc` operands | Use an operand from the list |
| `mrd on even step N: memory operations run only on odd steps` (or `mwt`) | Memory field on an even step | Pin the step with an odd `@n` or put `align odd` before it |
| `adrs = out needs 'shift wrap' (...)`, `adrs = in cannot use 'shift wrap' (...)` | ADRS source | Add or remove `shift wrap` |
| `raw must be the only field of a step`, `expected a 64-bit hex word` | `raw` | Put `raw` alone on its line, with a hex word |
| `step N is beyond the 128 steps of the DSP`, `step N is already written (line L)` | Step numbers | Fix `@n` or the `nop` count |
| `step N: IRA 0xNN is not a valid input`, `step N: MRD and MWT in one step` | Words from `raw` or an image | Fix the word |
| `expected '@N', a field, nop or align`, `expected a field`, `expected mems[n], mixs[n] or exts[n]`, `expected madrs[n] or a MADRS name`, `expected 'in' or 'out'`, `expected clamp, x2clamp, x2wrap or wrap`, `missing '}' for steps block` | Syntax inside `steps { }` | Compare the line with the field's entry in chapter 4 |

#### Steps layer warnings

| Message | Cause | Fix |
| --- | --- | --- |
| `COEF V stored as Q (13-bit steps of 1/4096)` | Decimal COEF rounded | Accept it, or pick a multiple of 1/4096 |
| `COEF low 3 bits are not stored by the hardware` | Integer COEF with bits 0 to 2 set, or a whole-number `const` used as a fraction | Clear the bits; write fractions directly (see the `const` Note in chapter 4) |
| `step N sets bits that no field uses (0xMASK)` | Bit 63, 44, 7 or the free NOFL position | Check the `raw` word and `--nofl-bit` |
| `step N: memory operation on an even step does nothing` | From `raw` or an image | Move it to an odd step |
| `step N: IWT with no earlier MRD in this program (...)` | `mems[n] = mem` before any `mrd` | Add or move the `mrd` |
| `step N: IWT is 1 step after the MRD at step M; the manual needs 2` | IWT too close | Move `mems[n] = mem` 1 step later |
| `memory operations use the ring (TABLE = 0) but no 'ring' size is declared; the ring is 8k words` | Missing `ring` | Add a `ring` line |

#### Kernel layer errors

| Message | Cause | Fix |
| --- | --- | --- |
| `'in' is gone: the type says where a value lives. ...` (also `'out'`, `'uniform'`, `'shared'`) | An old parameter keyword | Write `x: i16`, `m: coef[3][4]` or `l: shared coef[3]`, and name outputs after `->`. For `shared uniform l: coef`, the message names `shared`, but only its position changed: write `l: shared coef` |
| `expected '->': a kernel names its outputs after the parameters, as in '-> o: i16[3]'` | No outputs | Add `-> NAME: i16...` |
| `a kernel and a steps block cannot share a file: move the steps block to its own .sdsp file` | Both in one file | Split the file |
| `expected 'kernel'`, `one kernel per file` | File shape; a `fn` after the kernel also gives `one kernel per file` | One kernel, with every `fn` before it |
| `shared on a stream: only a coef can be shared`, `an output is a stream: i16 or i16[n]`, `expected i16, i16[n] or coef`, `f16 elements are not supported yet; use i16` | Types | Use `i16` for streams and `coef` or `shared coef` for coefficients |
| `'X' is declared twice` | A parameter, `let` or `fn` name used twice | Rename one |
| `a kernel needs at least one in array` (or `out array`) | No `i16` parameter, or no output | Add one |
| `'X' is an input and cannot be written`, `'X' is an output and cannot be read`, `unknown output 'X'` | Direction | Assign only outputs; read only parameters |
| `X[N] is assigned twice`, `output 'X' is never assigned`, `output X[N] is never assigned` | Assignments | Assign each output element once |
| `'X' is an array: index every element`, `this is not an array` | Indexing | Index every dimension of an array, and nothing else |
| `two inputs cannot be multiplied: each term is one coefficient times one input` | Input times input | Use a steps program with `y = in` |
| `each term is one coefficient times one input` | For example, a literal times a coef | Pass the product as one coef |
| `an input alone needs a coefficient: COEF cannot reach 1.0, so write 0.5 * x \|> x2clamp` | `o = x` | Write `0.5 * x \|> x2clamp` |
| `a bare number is not a term: use a uniform for a translation, or number * input` | `+ 3` | Use a coef for a translation |
| `a uniform cannot be negated here: ...`, `a subtracted uniform is not supported: ...`, `negate the coefficient, not the input: write -0.5 * x` | Signs | Store the negative value in the coef; negate literals only |
| `'OP' needs constants: a term is one coefficient times one input`, `'!' needs a constant`, `expected a constant` | An operator other than `+ - *` on terms | Fold the value to a constant first |
| `coefficient V is outside [-1, 1): COEF cannot reach 1.0; scale with '\|> x2clamp' or split the term` | Literal out of range | Halve it and end with `\|> x2clamp` |
| `a shift mode can only end the expression of an output` | A shift stage inside a `let`, `fn`, argument or branch | Move it to the end of the output's line |
| `a shift mode ends the pipeline: put '\|> NAME' last` | A stage after the shift mode | Put the shift mode last |
| `'shift' is gone: end the pipeline with '\|> x2clamp'` | Old `shift` suffix | Write `\|> x2clamp` |
| `unknown function 'X'` | No `fn` of that name before this point, or a call to `abs`, `min` or `max` | Declare the `fn` before the kernel |
| `fn 'X' calls itself: fns are inlined and cannot recurse` | Recursion | Unroll by hand or with `for` |
| `fn 'X' takes N argument(s), not M` | Argument count; in a pipeline the left side is the first argument | Count the piped value |
| `argument 'P' of 'F' must be ...` (an `i16[N]` input, an `i16` input element, a coef element, a coef array of the same shape, or a value) | Argument type | Pass a value of the declared shape |
| `fn 'X' is declared twice`, `expected i16, coef or val`, `expected the body of the fn`, `expected the end of the fn body` | `fn` declaration | Check the parameter types and the `=` body |
| `match needs a whole number` | Selector | Fold the selector to an integer |
| `expected 'in'`, `loop start N is out of range -1000..100000`, `loops unroll to more than 4096 iterations` | `for` | Fix the loop |
| `expected an output name` | A kernel statement that doesn't start with an output, `let`, `for` or `const`, such as a line that starts with `+` | Join the line to the one before, with the operator at the end of that line |
| `the lane needs more than 64 steps`, `the kernel needs more COEF slots than the DSP has` | Size | Split the kernel |
| `the kernel does not fit the DSP even with one lane` | Printed by the command, with the resource table | Reduce inputs, outputs or terms |

The kernel layer has one warning: `coefficient V stored as Q (13-bit steps of 1/4096)`.

#### Command messages

| Message | Cause |
| --- | --- |
| `srldspc: run does not take a kernel yet`, `srldspc: disasm does not take a kernel yet` | Planned for S2b |
| `srldspc: report reads an .sdsp file with a kernel` | `report` on a step program |
| `srldspc: build takes an .sdsp source (use check or run for .exb)` | `build` on an EXB image |
| `srldspc: disasm reads an .exb image` | `disasm` on a source |
| `an EXB image is 1344 bytes, this file is N`, `EXB ring byte (offset 32) is above 3` | Not an EXB image |
| `FILE: N step(s) have no field form and are written as raw` | `disasm` note, not an error |
| `srldspc: --nofl-bit must be 8 or 15` | Option value |

### Pitfalls and questions

- Every step writes ACC, including steps with no `acc` field and all-zero steps. Store a result in the very next step.
- Without an `in` field, INPUTS is MEMS 0. Name the input in every step that reads it.
- Memory steps run only on odd steps. Pin them with `@n` or put `align odd` before them.
- TEMP rotates with DEC: a value written to `temp[n]` is `temp[n + 1]` one sample later.
- A float ring that starts at zero plays +0.5 of full scale. Fill it with the float encoding of zero, or use `nofl`.
- SHIFT is one field per step, so `adrs = out` forces `wrap` on every store in its step, including `temp`, `efreg` and `mwt`.
- COEF stops at 4095/4096. For a gain of 1, use 0.5 with `shift x2clamp`, or `|> x2clamp` in a kernel.
- A line that starts with `+` or `-` starts a new statement. Break a long sum after the operator, not before it.
- A `let` used twice costs its terms twice.

#### How do I multiply two signals?
Load one into Y_REG with `y = in`, then use `yhi` or `ylo` as Y in a later step. Y keeps 13 bits. The kernel layer refuses this, so write it in a steps block.

#### Why doesn't the kernel layer have `abs`, `min` or `max`?
The shifter only saturates or wraps, and a step has no compare or select. The plan lists nonlinear helpers for S2b "if the hardware allows".

#### What limits the lane count?
For all 5 std kernels it's MADRS: each input and output element takes one MADRS per lane, out of 32 with 2 reserved. Fewer elements per lane give more lanes.

#### Can I load my effect with calypone?
Only if no step uses MRD or MWT, avr is not in the build, and you write the last 1280 bytes of the EXB image to a CD file. See [Building, running and loading](#building-running-and-loading).

#### Where did the names go after `disasm`?
EXB images keep numbers only. `disasm` writes `coef[n]` and `madrs[n]` and leaves out zero COEF and MADRS slots.

## Appendix A: v4 quick reference

| Form | Layer | Meaning |
| --- | --- | --- |
| `// text`, `/* text */` | both | Comments |
| newline or `;` | both | Ends a statement; a newline after an operator, `,`, `=` or `\|>`, or inside `(` `[`, continues it |
| `const NAME = expr` | both | Compile-time number; `-D NAME=VALUE` overrides it |
| `if c { a } else { b }`, `match c { 1 => a, 2..4 => b, _ => d }` | both | Compile-time choice; only the chosen branch counts |
| `name "TEXT"` | steps | EXB name, 32 bytes at most |
| `ring 8k \| 16k \| 32k \| 64k` | steps | Ring size (RBL) |
| `hdr[n] = v` | steps | Header byte 33 to 63 |
| `coef NAME = v`, `coef NAME @n = v`, `coef[n] = v` | steps | COEF slot; `0.5` is a fraction, `0x4000` is raw |
| `madrs NAME = v`, `madrs NAME @n = v`, `madrs[n] = v` | steps | MADRS slot, 0 to `0xFFFF` |
| `steps { ... }` | steps | The program, one line per step |
| `@n fields` or `fields` | steps | One step: pinned, or after the previous one |
| `nop [n]`, `align odd` | steps | Skip n steps; skip to an odd step |
| `raw 0xWORD` | steps | A whole 64-bit word, alone on its step |
| `in = mems[n] \| mixs[n] \| exts[n]` | steps | INPUTS (IRA) |
| `acc = X * Y [+ B \| - B]` | steps | X `in`, `temp[n]`; Y `frc`, `coef[n]`, COEF name, `yhi`, `ylo`; B `acc`, `temp[n]`, `0` |
| `y = in` | steps | Y_REG = INPUTS |
| `temp[n] = out`, `efreg[n] += out`, `frc = out` | steps | Stores of the shifter output |
| `adrs = in`, `adrs = out` | steps | ADRS_REG; `out` needs `shift wrap` |
| `mrd ADDR [table] [nofl] [adreb] [nxadr]`, `mwt ...` | steps | Sound RAM read or write, odd steps only |
| `mems[n] = mem` | steps | Latched read into MEMS, 2 or more steps after `mrd` |
| `shift clamp \| x2clamp \| x2wrap \| wrap` | steps | Shifter mode for every store in the step |
| `fn NAME(p: TYPE, ...) = expr` | kernel | Inline function; types `i16`, `i16[n]`, `coef`, `coef[a]...`, `val` |
| `kernel NAME(p: TYPE, ...) -> o: i16[n] { }` | kernel | One per file; several outputs as `-> (o: i16[3], w: i16)` |
| `x: i16`, `x: i16[n]` | kernel | Stream in sound RAM, n 1 to 31 |
| `m: coef`, `m: coef[a][b]` | kernel | COEF per lane, dimensions 1 to 64 |
| `l: shared coef[a]` | kernel | COEF shared by all lanes |
| `o[i] = expr` | kernel | Output element, assigned once |
| `let NAME = expr` | kernel | Name for a number or sum of terms; costs per use |
| `for i in a..b { }` | kernel | Unrolled; `b` is exclusive |
| `c * x`, `x * c`, a coef alone | kernel | One term, one multiply-add step |
| `x \|> f(a)` | kernel | `f(x, a)` |
| `expr \|> x2clamp` | kernel | Output shift mode; last stage only; default `clamp` |
| `{ let a = e; expr }` | kernel | Block with a value |
| `srldspc.sh check \| build \| report \| run \| disasm FILE` | tool | `-D NAME=VALUE`, `--nofl-bit 8\|15`, `-q`, `-o DIR`, `--in`, `--out`, `--impulse`, `--tail` |

## Appendix B: complete field table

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
| `adreb` | | ADREB = 1 | with `mrd` or `mwt` |
| `nxadr` | | NXADR = 1 | with `mrd` or `mwt` |
| `mems[n] = mem` | n 0 to 31 | IWT = 1, IWA = n | 2 or more steps after its `mrd` (warning) |
| `shift clamp` | | SHIFT = 0 | one per step |
| `shift x2clamp` | | SHIFT = 1 | one per step |
| `shift x2wrap` | | SHIFT = 2 | one per step |
| `shift wrap` | | SHIFT = 3 | one per step |
| `raw 0xWORD` | 64 bits | all | only field in its step |

## Appendix C: EXB image layout

An EXB image is 1344 bytes, all values big-endian. The DSP Linker writes it on every save, as "a binary file in the format used for outputting the executable file to a spare program area on the target board" (SEGA, ST-070, chapter 3, "Binary Executable File (EXB)", page 11); SEGA doesn't document the byte layout. This table is the layout that `tool/scsp.cpp` and `avr_effect.c` read and write, confirmed by byte-exact round trips of the 7 SEGA images.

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

## Appendix D: migrating from the old syntax

The v4 syntax changes the front end only. The scheduler, encoder, checker rules, EXB format and generated C names stay the same, so a converted source builds to the same bytes. The parser doesn't accept the old forms; each one gets an error that names the fix.

| Old | v4 | What the checker says to the old form |
| --- | --- | --- |
| `target scsp;` | delete it; the extension picks the dialect | `'target' is gone: the file extension picks the dialect` |
| `name "x";`, `ring 16k;`, `hdr[40] = 1;` | `name "x"`, `ring 16k`, `hdr[40] = 1` | accepted; `;` still ends a statement |
| `const N = e;` | `const N = e` | accepted; `-D N=V` now overrides a source `const` in `.sdsp` too |
| `coef half = 0.5;`, `coef q @7 = 0.25;`, `coef[7] = 0.25;` | same, no `;` | accepted |
| `madrs tap = 0x1000;`, `madrs t @9 = ...;`, `madrs[9] = ...;` | same, no `;` | accepted |
| `step @N fields;`, `step fields;` | `@N fields`, `fields` | `'step' is gone: write '@N fields', or just the fields for the next step` |
| `in = mixs[n]`, `acc = X * Y + B`, `temp[n] = out`, `efreg[n] += out`, `frc = out`, `adrs = in`, `adrs = out`, `mems[n] = mem` | same | accepted |
| `mrd m +adrs +1` | `mrd m adreb nxadr` | `expected end of line or ';'` |
| `shift x2` | `shift x2clamp` | `unknown shift mode 'x2'` |
| `nop 2;`, `align odd;` | `nop 2`, `align odd` | accepted |
| `step raw 0x...;` | `raw 0x...` | `'step' is gone: ...` |
| `kernel k(in v: i16[3], out o: i16[3], uniform m: coef[3][4])` | `kernel k(v: i16[3], m: coef[3][4]) -> o: i16[3]` | `'in' is gone: the type says where a value lives. ...` |
| `in x: i16` | `x: i16` | as above |
| `out o: i16[3]` | `-> o: i16[3]`; several as `-> (o: i16[3], w: i16)` | as above, with `'out'` |
| `uniform m: coef[3][4]` | `m: coef[3][4]` | `'uniform' is gone: ...` |
| `shared uniform l: coef[3]` | `l: shared coef[3]` | `'shared' is gone: ...` (only its position changed) |
| `o = sum shift x2clamp;` | `o = sum \|> x2clamp` | `'shift' is gone: end the pipeline with '\|> x2clamp'` |
| `for i in 0..n { }` | same | accepted |
| none | `let`, `fn`, `\|>`, `if`, `match` | new; all fold at compile time |

To convert a file:

1. Delete `target scsp;` and every `;` at the end of a line.
2. In `steps { }`, delete the word `step` and replace `+adrs` with `adreb`, `+1` with `nxadr` and `shift x2` with `shift x2clamp`.
3. In a kernel signature, drop `in`, `uniform` and the `out` parameters from the list, write `shared coef` for `shared uniform ... coef`, and list the outputs after `->`.
4. Replace a `shift MODE` suffix on an output with `|> MODE`.
5. Run `srldspc.sh check` and `build`, and compare the new `.exb` or `.lst` with the old one; they should match byte for byte.

The generated headers don't change: `SRLDSP_NAME_UNIFORM_X` still numbers coef parameters in order, so C code that uses them doesn't change.
