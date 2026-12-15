# AVR modes, design v2 (for Sir's OK before code)

Replaces `avr-modes-design.md`. Built on Sir's answers of 2026-12-15: modes switch at runtime, sound must keep playing (PCM/FM/SEQ intact, beside calypone or the SGL driver), sound effects get the DSP first, CD audio last behind a runtime flag.

## Why v1 avr can't do this

v1 walks each vertex stream with the DSP ring counter (DEC). The SH-2 can't read DEC, so a 68K timer program counts samples for it and parks the DSP after each batch by switching RBC (the ring base) to a spare ring. Three things follow:

1. The 68K belongs to avr, so calypone and the SGL driver can't run. `avrInit()` also clears all sound RAM and sets MVOL to 0.
2. Reverb needs its delay lines in the same ring. Every DEC-relative write sweeps the whole ring once per lap, so it would overwrite the uploaded vertices, and each park would move the reverb's ring.
3. A Hybrid mode can only use TEMP delays, about 2.9 ms. That is too short for reverb.

## The change: geometry without DEC or the 68K

The geometry math stays the same: 20 steps per stream, 12 COEF per matrix, Q1.15. Only the addressing changes.

- Vertex inputs and outputs use TABLE=1 addressing, which ignores DEC and adds ADRS_REG (ADREB). These are absolute addresses inside a 128 KB window that starts at RBP. The effect ring takes the bottom RBL words of that window, and avr's buffers sit above it. Ring writes are masked to RBL, so they never reach the buffers. Uploads stay valid until the buffer is freed, as they do now.
- A vertex counter word in sound RAM replaces the 68K. Each sample the DSP reads it, adds 1 with saturation, writes it back and loads its index into ADRS_REG. All streams share it. The step cost is about 8 steps, 2 memory ops, 2 COEF, 1 MADRS and 1 MEMS.
- Start a batch: the SH-2 writes one start value, chosen so the counter saturates after `n` vertices. The pad slot at index `n` then takes the repeated writes, so saturation is the park.
- Done: the SH-2 polls the counter word for the saturated value, then copies the outputs.
- Lost write: the DSP's read and write of the counter are about 1 µs apart in a 22.7 µs sample. If the SH-2's start write lands between them, the counter still reads "parked" 2 samples later, and avr writes it again. The retry is bounded.
- Limits: at most 2047 vertices per stream per batch. Region addresses stay inside the window without wrapping, so masking details don't matter.

avr then needs no 68K, no timers, no slots, no MVOL change and no sound RAM clear outside its window. It owns only the DSP (MPRO, COEF, MADRS, TEMP, MEMS, EFREG, RBC) and its window.

## Coexisting with the sound drivers

- calypone: its 68K never touches the DSP. Samples are bump-allocated up to `PCMEND` (0x7F000). Changes:
  - Add a call that lowers the sample limit, so avr gets an 8 KB-aligned window at the top of sound RAM, for example 0x5E000-0x7E000 for 128 KB.
  - `load_dsp_effect()` hands its image to avr when avr is built in.
  - Sound effects already reach the DSP with `pcm_set_dsp_send()` (slot to MIXS), and effect returns with `dsp_set_effect_level()` (EFSDL/EFPAN).
- SGL driver: reserve avr's window in the sound area map, and don't call SGL's DSP functions while avr runs.
- Dry audio (DISDL) and dry CD audio (slots 16/17 EFSDL) bypass the DSP program. They play in every mode, including during a mode switch.
- Build flags: `SRL_SCSP_OWNER` stays for the 68K owner. avr sets a new `SRL_SCSP_DSP_OWNER := avr`, and the `$(error)` that blocks calypone or the SGL driver goes.

## Modes

At 60 fps, each stream gives 735 vertices per frame.

| Mode | Streams | Vertices/frame | Sound effects (MIXS) | CD (EXTS) | Ring |
| --- | --- | --- | --- | --- | --- |
| Accelerator | 5 | 3675 | dry only | dry only | none |
| HybridHigh | 4 | 2940 | TEMP-only: filters, EQ, short chorus or flanger, up to about 36 steps and 14 COEF | gate flag, if steps remain | none |
| HybridLow | 3 (4 with one shared matrix) | 2205 (2940) | ring reverb or echo, up to about 56 steps and 26 COEF | usually off | 32 KB for REVERB01 |
| Effects | 0 | - | any program up to 128 steps | yes | up to 128 KB |

Budget check: 64 COEF, 32 MADRS, 32 MEMS and 128 steps. The counter uses about 8 steps and the w constant 4 steps.

- Accelerator: 112 steps, 62 COEF, 32 MADRS.
- HybridHigh: 92 steps, 50 COEF, 26 MADRS. That leaves 36 steps, 14 COEF and 6 MADRS for effects.
- HybridLow: 72 steps, 38 COEF, 20 MADRS. That leaves 56 steps, 26 COEF and 12 MADRS.
  - REVERB01 needs 36 steps, 18 COEF, 10 MADRS, 9 MEMS and a 16K-word ring. It fits, with 20 steps and 8 COEF to spare for a filter.
  - DLY (26 steps, 10 COEF, 3 MADRS) also fits.
  - 4 streams fit only if they share one matrix and store x, y and z interleaved (4 MADRS per stream with NXADR). That uses 128 steps, with nothing to spare.

So yes, Hybrid splits in two. HybridHigh keeps the vertex rate and limits the effects to TEMP. HybridLow gives up one or two streams for real reverb.

## Priorities and the CD flag

- The composer fills each mode in this order: sound-effect sections first, then geometry streams, then the CD section, which gets only what is left.
- Effect parameters such as filter cutoff or reverb level are COEF writes. They change per frame at no extra cost.
- CD flag, two levels:
  - `avrSetCdEffect(on)` writes the CD send COEF. It is instant and the steps stay reserved.
  - A mode switch with the CD section left out frees its steps for the other sections.

## Runtime switching

`avrSetMode(&desc)` runs these steps:

1. Wait for the running batch.
2. Write NOPs to MPRO, so effect returns go silent and dry audio carries on.
3. Set RBC.
4. Zero the new ring and TEMP. The SCU DMA does the ring, which takes a few ms for 32 KB.
5. Write COEF and MADRS, then MPRO.

The whole switch takes a few milliseconds, which suits level changes. Buffers made before the switch must be made again if the window layout changed.

## Effect sections

An effect is a relocatable section: MPRO steps plus the COEF, MADRS, MEMS, TEMP and EFREG it uses, and which inputs it reads (MIXS lines, EXTS).

- The composer renumbers those fields, places each section on an even step, checks the budgets and returns an error code when a section doesn't fit.
- A host tool converts SEGA EXB images into sections. They are public per Sir, and `sgl/DSP` has 7 of them; measured budgets are in the plan.
- VC_PS loads ADRS_REG itself. That works because the geometry reloads ADRS_REG every sample.

## Verification

1. Write a host SCSP-DSP simulator in C, for CI. It models step order, MRD-to-IWT latency, TABLE/ADREB/ADRL, saturation, TEMP and DEC. MAME's `scspdsp.cpp` (BSD-3) is the reference for the semantics. It tests the counter, the park, the lost-write retry and reverb beside geometry, bit-exact.
2. Build a small test ROM, counter and park only. Sir runs it on Ymir and then on hardware. This tests the real-hardware unknowns before the rest gets built on them.
3. Then the full modes, with calypone playing samples the whole time.

## Adversarial review (no council script here, so self-review)

| Attack | Answer |
| --- | --- |
| MAME may not match hardware: TABLE masking, a 12-bit ADRS_REG, ADRL timing | Addresses never rely on wrap, ADRS_REG is reloaded every sample, and step 2 above tests this on Ymir and hardware first. |
| The start write can be lost | Verify after 2 samples and retry. Detection is unambiguous, because a lost write leaves the parked value. |
| Polling sound RAM slows the 68K driver | Poll with a delay between reads. It is a few dozen reads per batch, as in v1. |
| calypone loses sample memory | Accelerator needs about 60 KB at the default size, and HybridLow adds a 32 KB ring. The window size is configurable. |
| The SGL driver might write DSP registers | Only through its DSP calls. This is documented. Sir's test confirms it. |
| A mode switch clicks | Effect returns are silent during the switch, the ring is zeroed before use, and dry audio is untouched. |
| Why not merge the 68K helper into calypone? | That locks out SGL-driver users and couples two 68K programs. The counter design works with any driver. |
| HybridLow's vertex rate is low | That is the cost of reverb in 128 steps. With a shared matrix, 4 streams fit. |

## Build order, one PR each

1. Host DSP simulator and tests.
2. Geometry v2, the counter and Accelerator mode. This drops the 68K helper and adds calypone's window API. Then the test ROM goes to Sir.
3. Effect sections and the EXB importer. Then Effects mode, HybridHigh with a TEMP filter, runtime switching and the CD flag.
4. HybridLow with ring reverb, and notes on using avr beside the SGL driver.

## Addendum (2026-12-15): effect language

Sir asked for a high-level language for custom SCSP-DSP programs, in two dialects, and SCU-DSP in the same family. Nothing like it exists in avr or calypone (only MPRO field macros and a validator). The design is in `dsp-language-design.md`. It builds on the effect sections here, so it comes after build step 3.
