# srldsp

A small language and tool for programs that run on the Saturn's two DSPs. One language, one dialect per chip:

| | SCSP dialect (`.sdsp`) | SCU dialect (`.udsp`) |
| --- | --- | --- |
| Main job | AVR-style stream maths on the SCSP DSP, effects later | fast 3D and maths on the SCU DSP |
| Status | **steps blocks work** (this release) | not started (plan: U1 to U3) |

The full plan is in [docs/dsp-language-plan.md](docs/dsp-language-plan.md). This release is step S1: the tool, the SCSP `steps` layer, `disasm`, `run`, and tests that round-trip every SEGA effect image and avr's geometry program. The `kernel` and `effect` layers that schedule steps for you come in S2.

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

The generated `room.sdsp.h` holds the 1344-byte EXB image and a `SrlDspImage` for it. Pass `SRLDSP_ROOM_DATA` to avr (`avrEffectFromExb`) or to calypone's `load_dsp_effect`.

`run` feeds the WAV's channels to MIXS[0] and MIXS[1], collects EFREG[0] and EFREG[1], and uses the same SCSP model as avr's tests (`modules_extra/avr/test/scspdsp_sim.c`, BSD-3, see `avr/test/NOTICE.md`). A ring that is read in the 16-bit float format starts filled with PACK(0), because a zero word unpacks to +0.5 of full scale, not to silence.

## The steps layer

One DSP step per statement. Each field maps to bits and does nothing else.

```
target scsp;
name "demo";                    // EXB header text, up to 32 bytes
ring 16k;                       // ring size: 8k, 16k, 32k or 64k words (RBL)
const GAIN = 0.5;
coef  half = GAIN;              // named COEF slot (lowest free); coef[7] = 0.25; or coef name @7 = 0.25;
madrs tap  = 0x1000;            // named MADRS slot; integers are raw, a decimal point means a fraction for COEF

steps {
    step @0 in = mixs[0], acc = in * half;           // X * Y, B omitted means 0
    step @1 temp[2] = out;                           // store the previous step's ACC (shifted)
    step @5 mrd tap adreb nxadr;                     // memory operations only on odd steps
    step @7 mems[3] = mem, acc = temp[2] * coef[7] - acc, shift x2clamp;
    step @9 efreg[1] += out, mwt madrs[9] table nofl;
    nop 2;  align odd;                               // skip steps; skip to the next odd step
    step raw 0x0000A80000020000;                     // a whole word, for anything the fields cannot say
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
| `mrd`/`mwt madrs[n] [table] [nofl] [adreb] [nxadr]` | ring memory read or write (`+adrs` and `+1` also spell adreb and nxadr) |
| `mems[n] = mem` | MEMS write from the last memory read. Needs a `mrd` at least 2 steps earlier |
| `shift clamp \| x2clamp \| x2wrap \| wrap` | shifter mode (one per step, so every store in a step shares it) |

Errors say what conflicts: `TRA: temp[3] and temp[5] in one step (X and B share the TEMP read address)`. The checker also warns about an `mems = mem` closer than 2 steps to its `mrd`, bits no field uses, and a ring operation with no `ring` size.

## Unverified on hardware

The NOFL bit of the MPRO word: 8 (Mednafen, Yabause, libavr, the default here) or 15 (MAME). Run the AVR Probe sample, then pass `--nofl-bit 15` here if it says 15, and change `DSP_NOFL_SHIFT` in avr.

## Tests

```
tests/run_tests.sh      # round trips (7 SEGA images, avr geometry for 1/3/5 streams), refused sources, listings, run
```

CI runs it as `srldsp-host-test`.
