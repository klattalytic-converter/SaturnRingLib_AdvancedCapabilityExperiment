# srldsp

A small language and tool for programs that run on the Saturn's two DSPs. One language, one dialect per chip:

| | SCSP dialect (`.sdsp`) | SCU dialect (`.udsp`) |
| --- | --- | --- |
| Main job | AVR-style stream maths on the SCSP DSP, effects later | fast 3D and maths on the SCU DSP |
| Status | **`steps` blocks (S1) and stream `kernel`s (S2) work** | assembler, simulator and Saturn loader work (U1); SCU kernels (U2) and modulo scheduling (U3) planned |

The full plan is in [docs/dsp-language-plan.md](docs/dsp-language-plan.md). Programmer's manuals for both dialects are in [docs/manual](docs/manual/README.md). S1 is the tool, the SCSP `steps` layer, `disasm`, `run`, and tests that round-trip every SEGA effect image and avr's geometry program. S2 is the `kernel` layer below: you write what each output is, srldspc schedules the steps, and avr runs several copies side by side. The driver call that starts a kernel from game code (`avrBeginKernel`) and a Saturn sample come next (S2b); audio `effect` blocks come last.

## Use

```
MODULES_EXTRA = srldsp                      # adds <srldsp/srldsp.h> and $(SRLDSPC)
```

```
srldspc.sh check  room.sdsp                 # parse and check (also reads .exb images)
srldspc.sh build  room.sdsp -o build        # build/room.exb, build/room.lst, build/room.sdsp.h
srldspc.sh disasm REVERB01.EXB -o reverb01.sdsp
srldspc.sh run    room.sdsp --in dry.wav --out wet.wav --tail 2
srldspc.sh run    room.sdsp --impulse       # one full-scale sample in, writes room.out.wav
```

`srldspc.sh` (in `tool/`) builds the compiler on first use into `$SRLDSPC_CACHE` (default `/tmp/srldspc`). It needs a host g++ with C++20 and gcc, nothing else. Options: `-D NAME=VALUE`, `-q` (hide warnings), `--nofl-bit 8|15`.

The generated `room.sdsp.h` holds the 1344-byte EXB image and a `SrlDspImage` for it. Pass `SRLDSP_ROOM_DATA` to avr (`avrEffectFromExb`). calypone's `load_dsp_effect` reads a 1280-byte CD file instead (see the [SCSP manual](docs/manual/scsp-dsp.md)).

`run` feeds the WAV's channels to MIXS[0] and MIXS[1], collects EFREG[0] and EFREG[1], and uses the same SCSP model as avr's tests (`modules_extra/avr/test/scspdsp_sim.c`, BSD-3, see `avr/test/NOTICE.md`). A ring that is read in the 16-bit float format starts filled with PACK(0), because a zero word unpacks to +0.5 of full scale, not to silence.

## Kernels: AVR-style stream maths (SCSP)

A kernel says what each output element is, as a sum of `coefficient * input` terms. srldspc turns it into one **lane**: the steps that read one element of every input, compute, and write one element of every output. avr runs as many lanes side by side as the DSP has room for, one element each per sample, behind its counter preamble (`avr_geo2.h`).

```
kernel transform(v: i16[3], m: coef[3][4]) -> o: i16[3] {
    for r in 0..3 {
        o[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3]   // m[r][3] alone: times the constant word
    }
}
```

| Piece | Meaning |
| --- | --- |
| `v: i16[3]`, `-> o: i16` | 16-bit element arrays in sound RAM, one element per lane per sample. Parameters are inputs, outputs follow `->` (several: `-> (o: i16[3], w: i16)`). Scalars have no `[n]` |
| `m: coef[3][4]` | COEF values the game sets at run time, one set per lane. `l: shared coef[3]` gives all lanes one set, which saves COEF slots. Only a coef can be shared |
| `term * term` | a coefficient (coef element or a number such as `0.375`, `-0.25`, a `const`) times one input. Two inputs cannot be multiplied |
| a coef alone | the coef times avr's constant word (256), which is a translation: raw value / 128 output units |
| `\|> clamp \| x2clamp \| x2wrap \| wrap` | last stage of an output, after the sum. COEF stays below 1.0 in size, so use `x2clamp` for gains above 1. Without one the output uses `clamp` |
| `for i in 0..n { }`, `const` | unrolled at compile time; the end is exclusive. `-D NAME=VALUE` overrides a `const` |
| `let`, `fn`, `x \|> f(a)`, `if`, `match` | fold at compile time. A `fn` is inlined (no recursion), `x \|> f(a)` is `f(x, a)`, and `match` needs a `_` arm. They add MAC steps only through the terms they expand to |

`tests/good/bright.sdsp` shows `fn` and the pipe: `shade = n |> dot3(l) |> bias(ambient) |> x2clamp` builds to the same lane as `light` with `|> x2clamp` written out. A file holds one kernel or one `steps` block, not both.

COEF is a fraction of full scale: raw value / 32768, 13 bits (steps of 1/4096). Integers in the avr API are raw values; a decimal point in a kernel means a fraction. Only sums of terms work in S2: no `abs`, `min`, `max` or `clamp0` (the SCSP shifter only saturates), and no `f16` elements. Do those on the SH-2.

```
srldspc.sh report std/transform.sdsp    # steps, MADRS, MEMS and COEF per lane, lanes that fit, what stops the next one
srldspc.sh build  std/light.sdsp -o build   # build/light.lst and build/light.sdsp.h (an AvrKernel for libavr/avr_kernel.h)
```

`std/` has `transform` (5 lanes, as avr's geometry program), `light`, `scale_bias`, `lerp` and `half`. The generated header holds the lane program with canonical slot numbers; `avrKernelBuild` (`modules_extra/avr/src/avr_kernel.c`, no hardware access) moves them for each lane and writes the counter preamble. `avrKernelMaxLanes`, `avrKernelCoefSlot` and `avrKernelMadrs` give the numbers a driver needs. The tests run every kernel on the SCSP model at its largest lane count and compare each output with a C reference.

## The steps layer

One DSP step per line. A newline ends a statement, and so does `;`. Each field maps to bits and does nothing else.

```
name "demo"                     // EXB header text, up to 32 bytes
ring 16k                        // ring size: 8k, 16k, 32k or 64k words (RBL)
const GAIN = 0.5
coef half = GAIN                // named COEF slot (lowest free); coef[7] = 0.25 or coef name @7 = 0.25
madrs tap = 0x1000              // named MADRS slot; integers are raw, a decimal point means a fraction for COEF

steps {
    @0 in = mixs[0], acc = in * half              // X * Y, B omitted means 0
    @1 temp[2] = out                              // store the previous step's ACC (shifted)
    @5 mrd tap adreb nxadr                        // memory operations only on odd steps
    @7 mems[3] = mem, acc = temp[2] * coef[7] - acc, shift x2clamp
    @9 efreg[1] += out, mwt madrs[9] table nofl
    nop 2; align odd                              // skip steps; skip to the next odd step
    raw 0x0000A80000020000                        // a whole word, for anything the fields cannot say
}
```

Fields, comma separated, each at most once per step:

| Field | Meaning |
| --- | --- |
| `in = mems[n] \| mixs[n] \| exts[n]` | input read address (IRA) |
| `acc = X * Y [+/- B]` | X: `in`, `temp[n]`. Y: `frc`, `coef[n]` or a COEF name, `yhi`, `ylo`. B: `acc`, `temp[n]`, `0`. No B means 0 |
| `y = in` | Y_REG = input |
| `temp[n] = out` | TEMP write from the shifter (the previous step's ACC) |
| `efreg[n] += out` | EFREG add from the shifter |
| `frc = out`, `adrs = in \| out` | FRC_REG and ADRS_REG loads. `adrs = out` needs `shift wrap` |
| `mrd`/`mwt madrs[n] [table] [nofl] [adreb] [nxadr]` | ring memory read or write |
| `mems[n] = mem` | MEMS write from the last memory read. Needs a `mrd` at least 2 steps earlier |
| `shift clamp \| x2clamp \| x2wrap \| wrap` | shifter mode (one per step, so every store in a step shares it) |

Errors say what conflicts: `TRA: temp[3] and temp[5] in one step (X and B share the TEMP read address)`. The checker also warns about an `mems = mem` closer than 2 steps to its `mrd`, bits no field uses, and a ring operation with no `ring` size.

## The SCU dialect (`.udsp`, `.asm`)

A `.udsp` file holds integer constants and `asm { }` blocks in scu-dsp-asm syntax (the assembler in `modules_extra/scudsp/tools/scu-dsp-asm` is linked into `srldspc`; a plain `.asm` file works too):

```
const COUNT = 16                  // becomes COUNT = 16 for the assembler, and #define SCALE_COUNT in the header
const ADDR = 0xC00000            // byte address / 8, patched by the SH-2 at load time
asm {
        mvi ADDR,pl
        ...
LOOP:   mov mc0,y
        btm
        end
}
```

Constants take `+ - * / % << >> & | ^ ~`, hex and earlier constants. `-D NAME=VALUE` overrides one. Avoid names the assembler reserves (`A`, `P`, `X`, `Y`, `PC`, register names). Line numbers in errors are the `.udsp` lines. `tests/good/scale.udsp` is a full example.

```
srldspc check  prog.udsp                  # assemble and check
srldspc build  prog.udsp -o build/        # prog.bin (big-endian words), prog.lst, prog.udsp.h
srldspc run    prog.udsp --load 0x06000000:in.bin --dump 0x06000000:64:out.bin [--ram 1:0:4] [--max N] [--mem BASE:BYTES]
srldspc disasm prog.bin                   # text that scu-dsp-asm assembles back to the same words
```

Checks: 256 words, jump targets in the program, an END, a delay slot after every jump (and none that is itself a jump), the repeated word after LPS, DMA counts over 64 (CT wraps), invalid encodings. Warnings: BTM or a plain word as the last word.

`run` simulates the DSP against 1 MiB of work RAM at `0x06000000` (change with `--mem`). It prints instructions executed (one per word, DMA time not counted) and ends on END. See `docs/scu-sim.md` for what the model covers and how it was checked.

On the Saturn, `<srldsp/srldsp_scu.hpp>` (after `<srl.hpp>`) has `SrlDsp::Scu::Run(SRLDSP_PROG, patches, n)`, `AddressPatch()` to fill an `MVI` placeholder with a buffer address, `Load`, `Start` and `IsRunning`. It has not run on hardware.

## Unverified on hardware

SCU: the whole SCU side is a model, not a hardware trace. Winder and the SEGA divide agree with it, but the DMA address-add codes other than 0 and 2, DMA into program RAM, the T0 flag and DMA timing are not modelled. The `srldsp_scu.hpp` loader has not run on a Saturn or an emulator.

The NOFL bit of the MPRO word: 8 (Mednafen, Yabause, libavr, the default here) or 15 (MAME). Run the AVR Probe sample, then pass `--nofl-bit 15` here if it says 15, and change `DSP_NOFL_SHIFT` in avr.

## Tests

```
tests/run_tests.sh      # round trips (7 SEGA images, avr geometry for 1/3/5 streams), refused sources, listings, run,
                        # and every std kernel on the SCSP model against a C reference; SCU: winder/winder2 words equal
                        # INC/winder_dsp.h, the simulator against C models of both (1000 random cases each), the SEGA
                        # udiv sample, scale.udsp, and one refused source per SCU check
```

CI runs it as `srldsp-host-test`.
