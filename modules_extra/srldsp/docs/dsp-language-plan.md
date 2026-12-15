# srldsp: detailed plan for the DSP language (v3)

Builds on `plans/dsp-language-design.md`. History of decisions, all from Sir on 2026-12-15:

- The "two versions" are split by chip (decision card, 13:02).
- The SCSP version is mainly for AVR-style maths and acceleration on the SCSP DSP. The SCU version is built around fast 3D acceleration and maths. One language with several dialects is fine where it makes sense (13:07).

So v3 is **one language, `srldsp`, with a dialect per chip**. Audio effects stay possible on the SCSP, but as a secondary part that comes last. Written with Opus, then pressure-tested (section 12).

## 1. What Sir gets

| | **SCSP dialect** (`.sdsp`) | **SCU dialect** (`.udsp`) |
| --- | --- | --- |
| Main job | AVR-style stream maths: one element per sample per lane, running beside the SH-2s | Fast 3D: transform, project, light, clip, cull, matrix stacks |
| Main unit | `kernel` over arrays in sound RAM, driven by avr | `kernel` over batches in work RAM, moved by DMA |
| Types | `i16` and `f16` elements, `coef` uniforms, 24-bit working values | `fixed` (`SRL_FIXED_FORMAT`, 16.16 default), `vec3`, `vec4`, `mat3x4`, `mat4` |
| Compiler does | lane replication, avr counter plumbing, odd-step memory ops, COEF/MADRS/MEMS/TEMP allocation, lane and throughput report | bus packing (ALU, X, Y, D1 in one word), double-buffered DMA, data RAM banks, loops, cycle report |
| Escape | `steps { }`: raw DSP steps | `asm { }`: `scu-dsp-asm` source with names |
| Secondary | `effect`: audio effects with delays and filters (last PR) | none |

Both dialects share the front end, `const`/`let`/`fn`/`for`/`param`, error format, listings and one host tool, `srldspc`, which picks the dialect from the file extension:

```
srldspc check  light.sdsp
srldspc build  light.sdsp -o build/       # light.sdsp.h, light.lst
srldspc report light.sdsp                 # steps per lane, lanes per avr mode, elements per second
srldspc run    light.sdsp --in verts.bin --uniform l=0,0.6,0.8   # SCSP simulator, prints outputs
srldspc build  xform.udsp -o build/       # xform.udsp.h, xform.asm, xform.lst
srldspc run    xform.udsp --in verts.bin  # SCU simulator, prints results and cycles
srldspc disasm REVERB01.EXB               # any SCSP image to `steps` source
```

`run` checks a kernel against expected numbers on the PC before it goes near a Saturn.

## 2. Where it lives

New module `modules_extra/srldsp/`, a plain folder like the others:

| Path | Contents |
| --- | --- |
| `tool/` | `srldspc` source, C++20, no third-party libraries. Built on first use by `tool/srldspc.sh` into a cache, as `scudsp-asm.sh` does. |
| `std/` | Standard kernels and functions in the language itself: `std/stream.sdsp` (transform, light, scale-bias, lerp, sign tests), `std/3d.udsp` (transform, project, light, clip codes, backface, matrix multiply), later `std/audio.sdsp`. |
| `INC/srldsp/` | Runtime header `srldsp.h`: image structs, run, set uniforms. |
| `src/` | Runtime C. SCSP kernels go through avr; SCU kernels through a new SCU loader. |
| `module.mk` | Rules `%.sdsp` and `%.udsp` to `$(BUILD)/<name>.h`. A project lists `DSP_SOURCES = light.sdsp xform.udsp` and includes the headers. |
| `tests/` | Host tests (CI job `srldsp-host-test`). |

The host build links `modules_extra/avr/test/scspdsp_sim.c` and `modules_extra/avr/src/avr_effect.c` directly, so `run` and `report` use the same simulator and composer as avr.

## 3. Hardware model the compiler encodes

All target rules sit in one table per target (`tool/target_scsp.cpp`, `tool/target_scu.cpp`). The probe results land there, nowhere else.

### SCSP (per sample: 128 steps)

| Resource | Count | Notes |
| --- | --- | --- |
| MPRO steps | 128 | DSP runs to the last non-zero step |
| COEF | 64 | 13-bit signed, gain range [-1, 1) |
| MADRS | 32 | 16-bit word offsets |
| TEMP | 128 | 24-bit, address = (n + DEC) & 0x7F, so it rotates one slot per sample |
| MEMS | 32 | 24-bit |
| EFREG | 16 | Cleared each sample, `+=` only |
| MIXS / EXTS | 16 / 2 | Read only |

Rules each step obeys:

1. One field each for TRA, TWA, IRA, IWA, COEF, MASA, SHIFT. Two operands that need different values of one field cannot share a step.
2. MRD and MWT only on odd steps.
3. Data read by MRD at step N is written to MEMS by IWT at step N+2 or later. MAME allows N+1. The compiler uses N+2 (the manual's rule) until the hardware says otherwise.
4. The shifter output in step N is the ACC from step N-1. A result must be stored (TWT, MWT, EWT, FRCL, ADRL) in the very next step, or it is lost.
5. SHIFT is one field: every store in a step uses the same mode (clamp, x2 clamp, x2 wrap, wrap). ADRL from the shifter needs wrap.
6. NOFL bit position is a target setting (8 now; 15 if the probe says so).

### SCU (per program: 256 words)

| Resource | Count | Notes |
| --- | --- | --- |
| Program RAM | 256 words | |
| Data RAM | 4 banks x 64 words, 32-bit | CT0-CT3 6-bit pointers, `mcN` post-increments |
| Registers | RX, RY, P (48), A (48), LOP (12), TOP, RA0, WA0 | |

One word holds an ALU op, an X-bus op, a Y-bus op and a D1-bus op, or a MVI, or a DMA, or a jump/loop/end. The checker enforces the slot rules that `scu-dsp-asm` already parses, plus: one `mcN` per bank per word, no read of a bank while DMA uses it, a delay slot after jumps, LOP/BTM/LPS loop shape, one `END`/`ENDI`. D1 source `ALH` returns ALU bits 47..16, which is the 16.16 product; that is why `SRL_FIXED_FORMAT` 16.16 costs nothing and other formats cost extra shifts (the compiler reports the count).

## 4. Shared core of the language

- Comments `//` and `/* */`, integer and decimal literals, `-D NAME=value` on the command line.
- `const NAME = expr;` folds at compile time. `let name = expr;` names a value once (no reassignment, so live ranges are clear).
- `fn name(args) { ... }` inline functions, no recursion. The standard kernels are written with them.
- `for i in 0..n { ... }` unrolls at compile time. `if` on constants picks code at compile time.
- `param` / `uniform` values that the game sets at run time get stable logical numbers in the header.
- Operators `+ - * >> << & | ^`, unary `-`, and `.x .y .z .w` on vectors.
- Errors print `file:line:col: rule: detail`, naming both sides of a conflict. Every build writes a `.lst` with each step or word and the source line it came from.

## 5. SCSP dialect: stream kernels for avr

### Model

avr runs a kernel on the SCSP DSP as **lanes**. Each sample, every lane reads one element from its input arrays in sound RAM, computes, and writes one element to its output arrays. The counter preamble from avr engine 2 (`avr_geo2`) supplies the element index, parks the program at the end of the batch, and tells the SH-2 when it is done. The compiler writes the preamble; kernels never see it.

A batch of n elements takes n samples (735 elements = one 60 Hz frame). The value is offload: the SH-2s keep working while the SCSP runs. `report` prints elements per second for each avr mode, so nobody mistakes it for raw speed.

### Types

| Type | Meaning | Storage |
| --- | --- | --- |
| `i16` | 16-bit integer element, read and written raw (NOFL) | sound RAM |
| `f16` | SCSP packed float element (24-bit range in 16 bits) | sound RAM |
| `coef` | 13-bit uniform in [-1, 1) | COEF |
| `val` | 24-bit working value | ACC, TEMP, MEMS |

A `coef` of 1.0 or more is an error with a hint (`scale the output with shift x2, or split the constant`). `val * val` is allowed and warns: the second operand goes through Y_REG and keeps 13 bits.

### Example: the avr transform, and a lighting kernel

```
kernel transform(in v: i16[3], out o: i16[3], uniform m: coef[3][4]) {
    for r in 0..3 {
        o[r] = m[r][0]*v[0] + m[r][1]*v[1] + m[r][2]*v[2] + m[r][3];
    }
}

kernel light(in n: i16[3], out shade: i16, uniform l: coef[3], uniform ambient: coef) {
    shade = clamp0(l[0]*n[0] + l[1]*n[1] + l[2]*n[2]) + ambient;
}
```

- `in` and `out` arrays become MADRS entries in the avr window. `uniform` values become COEF entries; `shared uniform` puts one copy in COEF for all lanes, which frees COEF for more lanes.
- The compiler counts steps per lane, then fits as many lanes as the mode allows. The limits are steps (128 minus the preamble and any effect), MADRS (32: inputs plus outputs per lane, plus 2), MEMS (32) and COEF (64). For `transform` that is 20 steps, 6 MADRS and 12 COEF per lane, so 5 lanes in Accelerator, as avr has today.
- `clamp0`, `min`, `max`, `abs` lower to the shifter's clamp modes and sign tricks where they can, and the listing says what each cost.

### What avr needs for this

Today avr's buffers assume 3 components in and 3 out. S2 generalises that: `avrBeginKernel(buf, &SRLDSP_LIGHT, uniforms)`, with buffer layouts taken from the kernel image. The existing `avrBegin` stays as a wrapper over the built-in transform kernel, so current code keeps working.

### `steps { ... }`: exact control

One statement per DSP step, fields joined by `,`. Each field maps to bits and nothing more. `disasm` produces this from SEGA images and from avr's current geometry words. The scheduler treats a `steps` block as one fixed unit.

```
steps {
    coef  g = 0.5;
    madrs tap1 = 2203;
    step  in = mixs[0], acc = in * g;               // XSEL=1, YSEL=COEF, ZERO=1
    step  in = mems[2], acc = in * g + acc, mrd tap1;   // odd step: ok
    step  temp[4] = out shift clamp;                 // TWT of the previous ACC
    step  mems[3] = mem;                             // IWT, N+2 after the MRD
    step  efreg[0] += out, mwt tap1 nofl;            // EWT and MWT share SHIFT
}
```

Grammar of a step:

```
step   = "step" [ "@" int ] field { "," field } ";" | "nop" [ int ] ";" | "align" "odd" ";" ;
field  = "in" "=" ("mems" | "mixs" | "exts") "[" int "]"
       | "acc" "=" xsrc "*" ysrc [ ("+" | "-") bsrc ]
       | "y" "=" "in"
       | "temp" "[" int "]" "=" "out"
       | "efreg" "[" int "]" "+=" "out"
       | "frc" "=" "out" | "adrs" "=" ("in" | "out")
       | ("mrd" | "mwt") maddr { "table" | "nofl" | "+adrs" | "+1" }
       | "mems" "[" int "]" "=" "mem"
       | "shift" ("clamp" | "x2" | "x2wrap" | "wrap") ;
xsrc   = "in" | "temp" "[" int "]" ;
ysrc   = "frc" | coefref | "yhi" | "ylo" ;
bsrc   = "acc" | "temp" "[" int "]" | "0" ;
maddr  = ident | "madrs" "[" int "]" ;
```

`step @N` pins a step number (for porting). `align odd` pads with a NOP when the next memory op would land on an even step. Errors name the rule: `light.sdsp:14:9: TRA: temp[3] (X) and temp[5] (B) in one step`.


### Audio effects (secondary, last PR)

The same dialect also takes `effect` blocks for audio, with `delay` lines (ring or TEMP), `input mixs[...]`, `output efreg[...]` and `std/audio.sdsp` filters. They share the scheduler and allocator with kernels, and `report` checks them against the avr modes (HybridHigh, HybridLow, Effects). This comes after the maths work.

## 6. SCU dialect: 3D and maths

### Types

| Type | Meaning | Storage |
| --- | --- | --- |
| `fixed` | `SRL_FIXED_FORMAT`, default 16.16 | data RAM word |
| `int` | 32-bit integer | data RAM word |
| `vec3`, `vec4` | 3 or 4 `fixed` | data RAM, one bank or split across banks |
| `mat3x4`, `mat4` | row-major `fixed` | data RAM |
| `batch<T>` | array of T in work RAM, passed by the caller | reached by DMA only |

A `fixed` multiply reads the product through D1 source `ALH` (bits 47..16), which is exactly 16.16. With another `SRL_FIXED_FORMAT` the compiler adds shifts and the listing shows the extra words.

### Example: transform and project a batch

```
kernel xform(src: batch<vec3>, dst: batch<vec3>, codes: batch<int>, uniform mv: mat3x4) {
    for each v in src {                       // the compiler picks chunk size and double-buffers the DMA
        let p = mv * v;                       // 9 MUL + adds, packed across the buses
        dst.put(p);
        codes.put(clipcode(p));               // std/3d.udsp: compares and ORs into flags
    }
}
```

- `for each x in batch` is the main loop. The compiler splits the batch into chunks that fit the 64-word banks and overlaps DMA of the next chunk with work on the current one.
- `loop n { }` is a plain runtime loop (LOP with BTM, or LPS for one-word bodies). `if a < b { }` at run time compiles to an ALU compare and a conditional jump, with the delay slot filled.
- The standard 3D library covers `mat * vec`, `mat * mat` (matrix stacks), `dot`, `cross`, `clipcode`, `backface` (winder's test), `light` (dot, clamp, scale) and `project`.
- Divide: the SCU DSP has none. `project` gives two options: hand `z` back for the SH-2's divide unit (fast, the default), or a Newton-Raphson `recip` with a seed table in data RAM (no SH-2 work, more DSP cycles). The listing shows the cycle cost of each.
- `asm { ... }` holds `scu-dsp-asm` source with access to names, constants and uniforms. Winder can move in unchanged and be rewritten piece by piece.

### Packing

Per basic block, a dependency graph is list-scheduled into words, filling the ALU, X-bus, Y-bus and D1-bus slots together (for example `mov mc0,x  mov mul,p  mov mc1,y  ad2  mov alu,a  mov all,mc2`). CT pointers and `mcN` post-increment walk arrays. Inner loops are then modulo-scheduled so one element's multiply overlaps the previous element's add. If modulo scheduling fails for a loop, that loop still compiles with list scheduling.

## 7. Compiler passes

Shared: lex, parse, resolve names, fold constants, check types and ranges, inline `fn`, unroll `for`. Then per dialect:

| Pass | SCSP | SCU |
| --- | --- | --- |
| Lower | expressions to MAC chains (`acc = x*y (+ acc)`), element reads to MRD/IWT pairs, `val * val` through YRL | expressions to MUL, ALU ops and moves; `for each`, `loop` and `if` to blocks; DMA chunks |
| Schedule | chains as contiguous steps; MRD/IWT/MWT slotted into odd steps inside them; store-next-step and shared SHIFT as hard rules; reorder before padding | list scheduling with bus packing; modulo scheduling for inner loops; delay slots filled |
| Allocate | per lane: MADRS, MEMS, COEF (uniforms first, stable numbers), TEMP by live range; then lane count | data RAM banks and slots, CT use, RX/RY/P/A by live range, DMA buffers |
| Check | section 3 limits; avr mode fit through the real composer | 256 words, bank conflicts, DMA rules, one END |
| Emit | `.lst`, C header with the avr kernel image | `.lst`, `.asm` for `scu-dsp-asm`, words in the C header |

Quality bar: the compiled `transform` kernel uses no more steps per lane than avr's hand-built one (20), and the compiled SCU `xform` is within 10% of a hand-written version in cycles.

## 8. Runtime

```c
#include "light.sdsp.h"                       // SRLDSP_LIGHT, LIGHT_UNIFORM_L, ...
avrBeginKernel(&buf, &SRLDSP_LIGHT, uniforms);  // SCSP: runs beside the SH-2s
/* ... other work ... */
avrWait(&buf);

#include "xform.udsp.h"                       // SRLDSP_XFORM, XFORM_UNIFORM_MV, ...
srlDspScuRun(&SRLDSP_XFORM, args);             // SCU: loads program RAM if needed, starts, optional wait
```

Uniforms use logical numbers; avr maps them to real COEF slots when an effect shares the DSP. The `scudsp` module has headers only today, so the SCU loader is new.

## 9. Tests

| Test | Pass when |
| --- | --- |
| SCSP round trip | avr's current geometry words and the 7 SEGA `.EXB` files: `disasm` then `build` gives the same bytes |
| SCSP checker | One failing source per rule in section 3, each with the expected message |
| SCSP transform | Compiled `transform` gives the same outputs as `avr_geo2_test` for n = 1 to 2046, at 20 steps per lane, 5 lanes in Accelerator |
| SCSP std kernels | `light`, scale-bias and lerp match C references on the simulator within 1 LSB |
| SCU round trip | winder and winder2 in `asm { }` build to the same words as `INC/winder_dsp.h` |
| SCU checker | One failing source per SCU rule in section 3 |
| SCU sim | Port of MAME `scudsp.cpp` (BSD-3, notice kept). Hand winder on the sim matches the SH-2 C reference for 1,000 random inputs |
| SCU 3D | `xform`, `clipcode`, `backface` and `light` match C references; cycle counts reported against SH-2 C on the same data |
| Hardware | `Samples/Modules - DSP Kernels` CD image from CI for Sir to run on Ymir or a Saturn |
| Effects (last) | Ports of REVERB01 and DLY within 2 LSB of the SEGA images, at most 110% of their steps |

`DSPSIM.EXE` under DOSBox stays an optional extra check on Sir's PC.

## 10. Phases (one PR each, Sonnet 5.5 high builds, Opus reviews)

| PR | Scope | Done when |
| --- | --- | --- |
| S1 | Module skeleton, `srldspc` front end, SCSP `steps` blocks, emit, `disasm`, `run`, CI job | Round trips of avr geometry and the 7 SEGA images, checker tests |
| S2 | SCSP `kernel`: types, uniforms, lane scheduler, COEF/MADRS/MEMS allocation, `report`, `std/` kernels, avr's lane builder `avrKernelBuild` (done, linear kernels: sums of coefficient x input) | Compiled kernels match C references on the SCSP model at their largest lane count; `transform` fits 5 lanes like avr's geometry |
| S2b | `avrBeginKernel` and kernel buffers in the avr driver (engine 2), Saturn sample, `run` for kernels, nonlinear helpers if the hardware allows | Sample runs on Ymir or a Saturn |
| U1 | SCU `asm` blocks with names, SCU checks, SCU simulator, `run`, `srlDspScuRun` (done; simulator written from the SEGA manual and checked on winder and udiv, see `scu-sim.md`) | winder round trip, winder on the sim matches C |
| U2 | SCU `kernel`: types, vectors and matrices, `for each` with double-buffered DMA, `loop`, `if`, list scheduling with packing, `std/3d.udsp` | 3D tests match C, cycle report |
| U3 | Modulo scheduling for inner loops | `xform` within 10% of hand-written |
| S3 | SCSP `effect` blocks, delays, `std/audio.sdsp`, modulated taps | Effect golden tests |

S1 starts once PR 5 merges. U1 does not depend on avr and can run beside S2 (two workers at most).

## 11. Not in scope

- Floats on either chip.
- SCU work that is not stream-shaped maths (game logic, branches-heavy code). `asm` covers the rare case.
- Making the SCSP faster than the SH-2 per element. It is a coprocessor for offload.

## 12. Pressure test (adversarial review, Opus; no council script here)

| Challenge | Outcome |
| --- | --- |
| The SCSP runs one element per lane per sample, about 220,000 transforms a second at 5 lanes. Is a language worth it? | Yes for offload: those cycles are free while the SH-2s work. The language makes new kernels (lighting, blends, sign tests) take minutes instead of hand-packing 64-bit words, and `report` shows the real throughput. |
| 13-bit uniforms limit precision. | Same as avr today (worst error 1 on the transform test). A higher-precision path (matrices in sound RAM through Y_REG high and low) is a research item, tried on the simulator before it is promised. |
| Generalising avr buffers could break current users. | `avrBegin` stays as a wrapper over the built-in transform, and the transform test must still pass bit for bit. |
| Two chips this different could become two unrelated languages. | The shared core (section 4) is real code: one front end, one function and constant model, one error and listing format, one tool. The dialects differ in types, storage and hardware statements. |
| A C++ constexpr builder would need no new tool. | Rejected. Scheduling in constexpr is slow to compile and gives unreadable errors, and the host tool is needed anyway for `run`, `report` and `disasm`. The generated headers are the C++ side. |
| The SCU has no divide, and projection needs one. | Default hands `z` to the SH-2 divide unit; Newton-Raphson `recip` is the option when the SH-2 must stay free. Both are measured. |
| Modulo scheduling could swallow months. | Its own PR (U3), optional per loop. U2 ships without it. |
| Hardware unknowns (MRD latency, NOFL bit, TABLE wrap). | Conservative rules in one table per chip; the avr probe answers feed it. Round-trip tests are bit-exact, so a wrong rule shows up at once. |
| The tool must build on Sir's laptop. | C++20, standard library only, g++ 11 or newer. CI builds it on every PR. |

## 13. Open

- File extensions `.sdsp` and `.udsp`. Easy to change before S1.
