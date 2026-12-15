# DSP language design (SCSP-DSP and SCU-DSP), for Sir's OK

## Is there one already?

No. What exists today:

- `avr` has field macros for MPRO words (`AVR_DSP_XSEL`, `AVR_DSP_COEF(n)` and so on), a validator and a merge of a caller program into the free steps. You still write one 64-bit word per step by hand.
- `calypone` loads finished SEGA `.EXB` images (`load_dsp_effect`). It has no way to write a new effect.
- For the SCU-DSP there is an assembler (`scu-dsp-asm`, now in `scudsp`) and SEGA's `DSPASM`/`DSPSIM`. Both work at instruction level.

So this is new work. It builds on the avr effect sections from the v2 design.

## Reading of "two versions of one language"

One language, one compiler, two dialects, as C and C# share syntax but differ in how much they do for you.

| | Core | Plus |
| --- | --- | --- |
| Level | Hardware-shaped, like C | Signal-shaped, like C# |
| One statement is | one DSP step (SCSP) or one instruction (SCU) | an expression or a named block |
| You write | registers (`temp`, `mems`, `coef`, `efreg`), memory ops, step order | `delay` lines, `input`/`output`, filters, mixes, `let` |
| Compiler does | checks the legal field combinations and the odd-step rule, nothing else | scheduling, register allocation, COEF/MADRS/TEMP/MEMS assignment, budget check |
| Use it for | exact control, porting SEGA images, avr's geometry | new effects and SCU programs, fast |

Plus lowers to Core, and Core lowers to the machine. A Plus file may contain `core { ... }` blocks, so one effect can mix both. If you meant something else by "two versions" (say, one for SCSP and one for SCU), tell me. The plan below covers both targets either way.

## Pipeline

source -> AST -> typed IR -> schedule and allocate -> emit.

- Shared front end: lexer, parser, types. Numbers use fixed-point formats, including the `SRL_FIXED_FORMAT` choice from `scudsp` on the SCU side. The SCSP's own formats (13-bit COEF, 24-bit data, 16-bit float memory) are fixed by hardware.
- SCSP back end emits an avr effect section: MPRO steps plus COEF, MADRS, MEMS, TEMP, EFREG use. The composer places it. It also emits a C header and a binary `.EXB`-style image for calypone.
- SCU back end emits `scu-dsp-asm` source. The packer fills the parallel slots (ALU, X-bus, Y-bus, D1-bus) of each instruction word, which is where hand-written SCU code loses most speed.
- Host tool: one C++20 program `srldspc`, built on first use by a script, as `scudsp-asm.sh` does for the assembler. No Python needed on Sir's PC.

## Illustrative syntax (not final)

Plus, SCSP, a reverb with a pre-filter:

```
effect room(level: coef = 0.35) {
    input  sfx = mixs[0];
    output efreg[0], efreg[1];
    delay  a[2203], b[3011];          // ring words, the compiler sizes RBL
    let wet = lowpass(sfx, 0.2) + 0.6 * a[2203];
    a <- wet;
    b <- wet + 0.5 * b[3011];
    efreg[0] += level * a[1117];
    efreg[1] += level * b[1423];
}
```

Core, the same kind of step written by hand:

```
step 1:  mrd  madrs[2] table nofl;       // memory ops only on odd steps
step 3:  iwt  mems[4];                   // MRD at N is usable at N + 2
step 4:  acc = mems[4] * coef[7] + 0;
step 5:  mwt  madrs[3] shift clamp;
```

SCU, Plus (packs buses itself):

```
program clip(in: ram0, out: ram1) {
    loop 64 {
        v  = in[i] * m + t;           // MUL on the X/Y buses, ADD on the ALU in the same word
        out[i] = v;                   // D1-bus move in the same word
    }
}
```

## Checks the compiler enforces

SCSP: 128 steps, 64 COEF, 32 MADRS, 32 MEMS, 128 TEMP, 16 EFREG; memory ops only on odd steps; no IWT before MRD + 2; ring size is a power of two between 8K and 64K words. Budgets are reported per mode (Accelerator, HybridHigh, HybridLow, Effects), so an effect that does not fit HybridLow says so at build time. SCU: 256 program words, 4 data RAM banks of 64 words, DMA length limits, one `END`/`ENDI` rule.

## Tests

- Both back ends run on host simulators. The SCSP model exists (`modules_extra/avr/test/scspdsp_sim.c`). The SCU model is new, small, and cross-checked against `DSPSIM.EXE` in DOSBox for the SEGA samples.
- Golden tests: the compiler rebuilds REVERB01, DLY and 3BANDANA from source. The same input must give the same output as the SEGA image on the simulator.
- winder and avr's geometry program get rewritten in the language as proof. They must match the current words, or differ only where the compiler schedules better, with a note why.

## Order

It comes after avr step 3 (effect sections exist), so it targets a real format.

1. Core dialect, SCSP target, emitter, golden tests on SEGA images. One PR.
2. Plus dialect for SCSP: delays, filters, mixing, scheduler. One PR.
3. Core dialect for SCU, host simulator. One PR.
4. Plus dialect for SCU with bus packing, winder rewrite. One PR.

Open: the language's name (working name `srldsp`), and whether Plus may call C++ constexpr values (`SRL_FIXED_FORMAT` constants) or stays self-contained. I would keep it self-contained and pass constants with `-D`.
