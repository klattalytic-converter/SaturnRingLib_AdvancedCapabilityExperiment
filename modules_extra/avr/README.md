# avr (libavr): 3x4 vertex transforms on the SCSP DSP

libavr runs 3x4 fixed-point matrix x vector transforms on the SCSP's sound DSP, with the sound 68K as a
timing helper. It transforms up to 5 vertex streams with their own matrix; each stream advances one
vertex per audio sample (44100 per second). The SH-2 starts a batch and collects the results later; it is
free in between. Credit: libavr is by JollyRodgerXP ([Jollyrogerxp/AVR](https://github.com/Jollyrogerxp/AVR)). See `NOTICE.md` and `LICENSE.txt` (MIT).

> **Two engines.** `AVR_ENGINE = 2` (default) has no 68K program: the DSP takes the vertex index from a counter word in sound
> RAM, so avr only needs the SCSP DSP and one 128 KB window of sound RAM and works beside a sound driver (the SGL driver, calypone).
> The API below is the same for both engines. Engine 2 is new and has run on a host model of the DSP only; see "Engine 2" at the
> end and `Samples/Modules - AVR Probe`. `AVR_ENGINE = 1` is the engine described in the rest of this file and needs
> `SRL_USE_SGL_SOUND_DRIVER = 0` and no other SCSP owner. The caller-program feature ("Free DSP steps", `avrDspConfigure`) is
> engine 1 only until effect sections replace it. Design: `docs/avr-modes-design-v2.md`.

## Enable

In the project makefile:

```make
SRL_USE_SGL_SOUND_DRIVER = 0
MODULES_EXTRA = avr
# AVR_RING_RBL = 2      # optional, 0..3, see "Sound RAM"
```

libavr owns the SCSP. `module.mk` stops the build with `$(error)` when `SRL_USE_SGL_SOUND_DRIVER = 1`
or when another module already set `SRL_SCSP_OWNER` (for example calypone). It sets
`SRL_SCSP_OWNER := avr` and adds `-DSRL_SCSP_OWNER_AVR=1 -DAVR_RING_RBL=<n>` to every compile line.
`libavr/avr.h` has `#error` checks for `SRL_USE_SGL_SOUND_DRIVER == 1`, `SRL_SCSP_OWNER_CALYPONE` and
`SRL_SCSP_OWNER_PONESOUND`. `make clean` skips the make checks.

## What it takes over

- 68K: its own 392-byte program at sound RAM 0x400 (prebuilt `bin/avr_68k.bin`, linked with `.incbin`).
- Sound RAM: `avrInit()` clears all 512 KB. Map below.
- SCSP: DSP (MPRO steps 0-103, COEF 0-59, MADRS 0-30, MEMS 0-15, RBC; the rest is free, see "Free DSP steps"), timers A and B, the sound-CPU interrupt registers,
  MVOL = 0 with MEM4MB = 1. No slots are keyed on.
- SMPC SNDOFF/SNDON, through SGL's `slSoundOffWait()`/`slSoundOnWait()`.
- SH-2 (master): SCU DMA level 0 in `avrWait()` (unless built with `-DAVR_NO_DMA`), the on-chip divider in
  `avrPerspectiveDivide()`, interrupts masked for up to one Timer A period (8 samples, about 0.18 ms) in `avrBegin()` and briefly in `avrWait()`.

Do not call any `sl*`/`SND_*` sound function and do not use SRL sound classes (they are not compiled with
`SRL_USE_SGL_SOUND_DRIVER = 0`). Call libavr from the master SH-2 only, not from interrupt handlers.

## Sound RAM (byte offsets from 0x25A00000)

| Range | Use |
|---|---|
| 0x000-0x3FF | 68K vectors |
| 0x400-0x587 | 68K program |
| 0x600-0x61B | block shared by SH-2 and 68K (DEC counter, sync and park flags, ring parameters, fault info) |
| 0x61C-0xFFF | 68K stack (top 0x1000) |
| ring 1 | main ring: inputs in the lower half, outputs in the upper half |
| ring 2 | parking ring: the DSP writes here while no batch runs |

`AVR_RING_RBL` 0, 1, 2 (default), 3: rings of 16, 32, 64, 128 KB. Main ring at 0x4000, 0x8000, 0x10000,
0x20000; the parking ring follows it directly. The rest of sound RAM is unused but cleared.
Input space per ring: half the ring minus 64 words. A buffer takes `15 * stride` words with
`stride = (slen + 65) & ~1` and `slen` = largest `nVerts[]`. With the default ring, one buffer holds up
to 1022 vertices per stream.

## API (`#include <libavr/avr.h>`, C and C++)

| Function | Notes |
|---|---|
| `int avrInit(void)` | SNDOFF, clear sound RAM, load the 68K program, SNDON, sync the 68K's DEC counter with the DSP, load the DSP program. Call after `SRL::Core::Initialize()`. Returns 0, -1 if the 68K or the DSP did not respond (about 4 s timeout), or an `AVR_DSP_ERR_*` code (before any hardware access) if the configured caller program no longer validates. |
| `void avrShutdown(void)` | Waits for a running batch, releases all buffers, parks the DSP and forgets all state. The 68K keeps running. `avrInit()` calls it first when libavr is already initialized. |
| `void avrReset(void)` | Releases all buffers. |
| `void avrRepairVectors(void)` | Rewrites the 68K reset and timer vectors. |
| `int avrCreateBuffer(AvrBuffer *, const AvrBufferDesc *)` | Allocates input/output space in sound RAM (bump allocator, at most 8 buffers). 0 or -1. |
| `void avrDestroyBuffer(AvrBuffer *)` | Frees space only if it was the last buffer created. |
| `void avrUploadStream(AvrBuffer *, int stream, const vertex_aos_t *, int n)` | Copies `n` vertices (`int16_t x, y, z`) of stream 0..4 into sound RAM; `n` is clipped to `nVerts[stream]`, the rest of the stream is zeroed. Data stays until the buffer is destroyed. |
| `int avrBegin(AvrBuffer *, const int16_t *const matrices[5])` | Loads the matrices and starts the DSP. Stream `s < nStreams` uses `matrices[s]` (NULL: `matrices[0]`), other streams use `matrices[0]`. Returns at once. Waits first if another batch is still running. 0 or -1. |
| `int avrBeginUniform(AvrBuffer *, const int16_t *matrix)` | Same matrix for all streams. |
| `int avrWait(AvrBuffer *)` | Waits until the 68K parked the DSP, then copies the results to `outXyz[c][outOffset[s] + i]`. 0, or -1 on timeout (about 0.6 s) or if the buffer is not the running one. |
| `void avrPerspectiveDivide(int16_t *x, int16_t *y, const int16_t *z, int n, int16_t focal, int16_t z_near)` | `x = x * focal / max(z, z_near)` and the same for y, saturated to int16. `z_near < 1` is treated as 1. |

`AvrBufferDesc`: `nStreams`, `nVerts[5]`, `outXyz[3]` (x, y, z output arrays), `outOffset[5]` (first output
index of each stream). `AvrBuffer` is filled by libavr and must stay at the same address while it exists.

C++ wrapper `#include <libavr.hpp>`: `AVR::Init()`, `AVR::Buffer` (owns one `AvrBuffer`; `Create`, `Destroy`,
`Upload`, `Begin(matrix)`, `Begin(matrices)`, `Wait`, `IsValid`, `Get`; not copyable).

### Matrix and number format

`int16_t m[12]`, row-major 3x4, Q1.15: `x' = (m0*x + m1*y + m2*z) / 32768 + m3 / 128`, same for y' (m4..m7)
and z' (m8..m11). The SCSP keeps only the top 13 bits of each coefficient, so steps are 8/32768 (1/4096)
and translation steps are 1/16 unit; translation range is about +-256. Results saturate at +-32767.
Bit-exact model of one output: `acc = sum((v_i * (m_i >> 3)) >> 4) + (m3 >> 3) * 16`, clamp to 24 bits,
result `acc >> 8` (see `DspRow()` in the sample).

### Output copy

`avrWait()` uses SCU DMA level 0 for streams whose output pointer is in HWRAM (0x06000000) and 4-byte
aligned; other outputs (LWRAM, odd `outOffset`) and the last element of odd-sized streams are copied by the
CPU. After the DMA the master SH-2's cache lines of the destination are purged; the slave SH-2's cache is not.

## Free DSP steps (caller-owned DSP program)

The DSP runs all 128 MPRO steps every sample. libavr's program takes 104 steps (4 + 20 per stream, 5 streams).
Left free: 24 steps, COEF 60-63, MADRS 31, MEMS 16-31, all 128 TEMP words, all 16 EFREG. libavr never writes
TEMP, EFREG, FRC_REG, Y_REG or ADRS_REG and never reads MIXS/EXTS (checked by `test/host_dsp_user_test.c`).
A caller program goes into the free steps at `avrInit()` (`#include <libavr/avr.h>`):

| Function | Notes |
|---|---|
| `int avrDspConfigure(const AvrDspConfig *cfg)` | Call before `avrInit()`. Validates and stores `cfg` (NULL: default program). The arrays stay caller-owned and must stay valid; `avrInit()` validates them again. `AVR_DSP_ERR_BUSY` while initialized. |
| `int avrDspValidate(const AvrDspConfig *cfg, int *badStep)` | The same check without side effects; `*badStep` = first failing step or -1. |
| `int avrDspSetUserCoef(int index, int16_t value)` | Writes COEF `60 + index` (index 0-3) at any time after `avrInit()`. 0 or -1. |

`AvrDspConfig`: `avrFirstStep` (AVR block = `[avrFirstStep, avrFirstStep + 104)`, even, 0-24, default 0),
`mpro` (128 words indexed by step, or NULL), `coef` (4 values for COEF 60-63, or NULL). Field encoders
`AVR_DSP_TRA()` .. `AVR_DSP_COEF()`, `AVR_DSP_IRA_MIXS(n)`, `AVR_DSP_IRA_EXTS(n)` and
`AVR_DSP_BOUNDARY_STEP(first)` are in `libavr/avr_dsp_user.h`. Rules, each with its error code:

- Words inside the AVR block must be 0 (`AVR_DSP_ERR_OVERLAP`). An odd or out-of-range `avrFirstStep` gives
  `AVR_DSP_ERR_PLACEMENT`; even placement keeps libavr's memory steps on odd steps.
- No MRD, MWT or IWT (`AVR_DSP_ERR_MEMORY`). Sound RAM is not usable: libavr's ring addresses follow DEC over
  its vertex data, and while no batch runs libavr points RBP at the parking ring, which the AVR program fills
  with garbage. So no delay lines in sound RAM; TEMP (DEC-relative, 128 words) is the only delay memory.
- YSEL = COEF only with COEF 60-63 (`AVR_DSP_ERR_COEF`).
- The first step after the AVR block (`AVR_DSP_BOUNDARY_STEP`, step 104 by default, step 0 when the block
  ends at 127) still sees libavr's accumulator: no EWT, TWT, FRCL, ADRL, and BSEL only with ZERO
  (`AVR_DSP_ERR_BOUNDARY`).
- Reserved bits 7, 15, 44, 63 and IRA 0x32-0x3F are refused (`AVR_DSP_ERR_FIELD`).
- Reading MEMS 0-15 is allowed but holds AVR data. Y_REG, FRC_REG, ADRS_REG are caller-owned.

Not handled by libavr: getting EFREG to the speakers. `avrInit()` leaves MVOL at 0 and keys no slots; the
caller sets MVOL and the EFSDL/EFPAN of the slots matching the EFREG it writes, and calls `avrRepairVectors()`
after slot writes (upstream: slot writes corrupt the 68K vectors). MIXS needs keyed slots, which upstream lists as
not allowed; EXTS (CD-DA) needs none. The caller program does not run during `avrInit()` (the sync program
occupies all steps). It keeps running while the DSP is parked.

Example (the sample does this): stereo comb filter on EXTS0/1 into EFREG0/1, 5 steps from step 104, TEMP
delay of 48 samples, COEF 60 = dry gain, COEF 61 = feedback.

```c
static uint64_t fx[AVR_DSP_TOTAL_STEPS];
static const int16_t fxCoef[4] = { 0x4000, 0x3000, 0, 0 };
uint64_t *p = &fx[AVR_DSP_BOUNDARY_STEP(0)], y = AVR_DSP_YSEL(AVR_DSP_YSEL_COEF);
p[0] = AVR_DSP_XSEL | AVR_DSP_IRA(AVR_DSP_IRA_EXTS(0)) | y | AVR_DSP_COEF(60) | AVR_DSP_ZERO;
p[1] = AVR_DSP_TRA(48) | y | AVR_DSP_COEF(61) | AVR_DSP_BSEL;
p[2] = AVR_DSP_EWT | AVR_DSP_EWA(0) | AVR_DSP_TWT | AVR_DSP_TWA(0) |
       AVR_DSP_XSEL | AVR_DSP_IRA(AVR_DSP_IRA_EXTS(1)) | y | AVR_DSP_COEF(60) | AVR_DSP_ZERO;
p[3] = AVR_DSP_TRA(64 + 48) | y | AVR_DSP_COEF(61) | AVR_DSP_BSEL;
p[4] = AVR_DSP_EWT | AVR_DSP_EWA(1) | AVR_DSP_TWT | AVR_DSP_TWA(64);
AvrDspConfig cfg = { 0, fx, fxCoef };
if (avrDspConfigure(&cfg) == AVR_DSP_OK) avrInit();
```

Each TEMP write walks all 128 words over 128 samples (address = TWA + DEC), so n delay lines each hold fewer
than 128 / n samples.

Host test: `cd test && gcc -std=c11 -DAVR_RING_RBL=2 -I../src -I../INC host_dsp_user_test.c ../src/avr_dsp_program.c ../src/avr_dsp_user.c && ./a.out`
(int-to-pointer warnings from the hardware headers are expected on a 64-bit host). It checks that the default
program, COEF and MADRS hash to the value from the code before this feature (`AVR_RING_RBL` 2, little-endian
host), the AVR resource use listed above, relocation, the sample effect merge and every rule.

`test/scspdsp_sim.{h,c}` is a host model of the SCSP DSP (after MAME's `scspdsp.cpp`, BSD-3-Clause), and
`test/scspdsp_sim_test.c` runs libavr's geometry program on it (results within 1 of the exact matrix product), plus
ring delay, PACK/UNPACK and TABLE/ADREB/NXADR addressing. It is the base for the avr v2 work in
`plans/avr-modes-design-v2.md`. Build line in the file header.

## Sample

`Samples/Modules - AVR`: icosahedron (streams 0-2) and cube (streams 3-4) with two matrices, drawn as
lines. The SH-2 computes the bit-exact reference while the DSP runs; the screen shows the maximum
difference. Pad A switches the drawn result between AVR and SH-2. If `avrInit()` fails the sample uses the
SH-2 result only. It also merges the comb filter above into steps 104-108 (line 2 of the screen shows
`merged` or `rejected`); build with `-DAVR_SAMPLE_DSP_USER=0` to leave it out.

## Rebuilding the 68K program

`68k/build.sh` (needs `gcc-m68k-linux-gnu binutils-m68k-linux-gnu`, or `M68K_PREFIX=m68k-elf`). It writes
`bin/avr_68k.bin` and `bin/avr_68k.bin.sha256`. The program reads the ring parameters from the shared
block, so it does not depend on `AVR_RING_RBL`.

## Verification status

- Compiled and linked with SRL flags (GCC 14.2, C `-std=c2x`, C++ `-std=c++23`), no warnings; `make all`
  builds the sample ISO and bin/cue. `AVR_RING_RBL` 0, 1, 2, 3 compile and link.
- Guard tests passed: SGL driver on, `SRL_SCSP_OWNER` already set (both module orders), header checks,
  `AVR_RING_RBL=4`.
- 68K program rebuilt with m68k-linux-gnu-gcc 13.3: 392 bytes, sha256 in `bin/avr_68k.bin.sha256`;
  the bytes inside the linked ELF match the file.
- Yabause 0.9.15 (headless, default settings): `avrInit()` returns -1 (the 68K starts, the DSP is not
  emulated in the default sound core); the sample falls back to the SH-2 path and draws correctly.
  With `Sound/NewScsp=true` and an SDL audio driver: `avrInit()` succeeds and every `avrWait()` returns 0,
  but the results are wrong. The 68K's DEC counter moves about 9600 per 60 frames instead of about 44100,
  so Yabause does not deliver the 68K timer interrupts at the hardware rate; the unchanged upstream code
  gives wrong results there too.
- Free DSP steps: host test passes (gcc 13, x86-64); the sample builds with `make all` and shows `merged` in
  Yabause (where `avrInit()` fails as above, so the merged program never ran). Not verified: the effect's
  audio output and AVR results with the merged program on hardware or an emulator with DSP timing.
- Not run on hardware. DSP arithmetic and pipeline timing: checked against the Mednafen and Yabause DSP
  sources only.

## Engine 2

```make
MODULES_EXTRA = avr
# AVR_WINDOW_BASE = 0x5E000   # byte offset of the 128 KB window in sound RAM, a multiple of 0x2000
```

- Takes over only the SCSP DSP (MPRO, COEF, MADRS, RBC) and the window. It does not touch the 68K, the timers, the
  interrupt registers or the rest of sound RAM. `module.mk` sets `SRL_SCSP_DSP_OWNER := avr` so a second DSP user fails at
  make time. The default window (0x5E000 to 0x7E000) sits at the top of calypone's sample area. Choose `AVR_WINDOW_BASE` so it does not
  overlap the sound driver's data.
- Beside calypone: call `pcm_reserve_top(avrWindowBase())` before loading samples; calypone's `load_dsp_effect()` then returns
  `SDRV_ERR_DSP_OWNER`, because avr owns the DSP program (effect sections will merge both later).
- `avrInit()` sets MEM4MB, clears MPRO, loads the geometry program and parks it. It returns 0 (no hardware wait).
- A batch is started with one write of the start value into the counter word at window word 0x11 and ends when that word's
  index (`word >> 4`) reaches 2047. The program keeps running while parked and rewrites one pad word per region.
  If the start write lands between the DSP's read and write of the counter in the same sample it is lost; `avrBegin` sees
  the counter still parked and writes again (up to 8 times, `avrStartRetries()` counts them).
- At least 16 vertices are processed per batch (shorter buffers are padded with zeros), at most 2046 per stream. Streams
  share one counter, so a batch takes as many samples as the longest stream.
- Memory: 30 regions of `n + 1` words per buffer, in the window from word 0x1800 on.
- Not verified on hardware: the NOFL bit position, TABLE address wrap and the start-write race. `Samples/Modules - AVR Probe`
  checks them and the whole path on the Saturn or in an emulator that models the DSP.
- Host tests: `test/scspdsp_sim_test.c` and `test/avr_geo2_test.c` run the program on a C model of the DSP (counter, park,
  any DEC, a lost start write).

### Effect sections and the composer (host-tested, not wired into `avrInit` yet)

`src/avr_effect.{h,c}` reads a SEGA `.EXB` image into an `AvrEffect` (steps, COEF, MADRS and MEMS used, ring size, which
MIXS/EXTS/EFREG it touches) and `avrCompose()` puts it next to the geometry program for 0..5 streams: steps above the
geometry, COEF, MADRS and MEMS numbers moved above its own. `test/avr_effect_test.c` runs each effect alone and beside the
geometry on the DSP model; EFREG output and ring contents are bit-identical and the vertices stay right.

What fits beside n streams (steps, COEF, MADRS, MEMS of the 128, 64, 32, 32 available; ring size code in brackets):

| Image | Steps | COEF | MADRS | MEMS | Ring | Fits beside n streams |
| --- | --- | --- | --- | --- | --- | --- |
| REVERB01 | 36 | 22 | 10 | 9 | 1 (16K words) | 0 to 3 |
| DLY | 26 | 14 | 3 | 4 | 1 | 0 to 4 |
| 3BANDANA | 58 | 38 | 0 | 0 | none | 0 to 2 |
| BOOTSE | 76 | 41 | 13 | 9 | 2 | 0 to 1 |
| REVERB02, SURROUND, VC_PS | 84 to 98 | 31 to 48 | 4 to 32 | 4 to 23 | 2 | 0 |

So "HybridLow" is REVERB01 with 3 streams, and DLY leaves 4. Switching modes at run time, the CD flag and a ring beside the
geometry window are the next step (the geometry data must sit above the ring words).

## Kernels from srldspc (modules_extra/srldsp)

`src/avr_kernel.c` and `INC/libavr/avr_kernel.h` build the DSP program for a stream kernel compiled by `srldspc`: the counter preamble of geometry v2, then n copies (lanes) of the kernel's lane program with their slots moved. No hardware access; the host test in `srldsp/tests` runs every standard kernel on the SCSP model. The driver call that starts a kernel from game code comes in a later step.
