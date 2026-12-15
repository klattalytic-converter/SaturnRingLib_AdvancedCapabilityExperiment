# winder (EXPERIMENTAL)

Two SCU DSP programs that clip height-map vertices against portals (header comments in `asm/`):

- `Winder::Program::Winder` (`winder.asm`, 251 words): tests every vertex against a table of portals.
- `Winder::Program::Winder2` (`winder2.asm`, 233 words): tests every vertex against one portal.

Each vertex's clip flag is the fourth word of its 16-byte record. The report is two words: `1`, then the number of vertices clipped in.

## Loading (`INC/winder.hpp`)

Include `<srl.hpp>` first, then `<winder.hpp>`:

```cpp
Winder::Buffers buffers = { input, vertices, portals, report };
if (Winder::Load(Winder::Program::Winder, buffers)) { Winder::Start(); while (Winder::IsRunning()) { } }
```

`Load` returns `false` and loads nothing unless all four buffers are 8-byte aligned and in high work RAM (0x06000000 to 0x06100000). Cache-through addresses (0x2xxxxxxx) are accepted. Input is 8 words; word 0 is the vertex count.

## END versus ENDI

Both programs finish with `END`, not `ENDI`. `SRL::SCU::DSP::CheckEnd()` waits for the DSP-end interrupt, which only `ENDI` sets, so it never reports them finished. Use `Winder::IsRunning()`.

## Sharing the SCU DSP

The SCU DSP is time-shared with LIBCPK (Cinepak). Reload winder before each use and do not assume program RAM contents.

## Provenance

- `asm/`: copies of upstream `winder.asm` and `winder2.asm`. The "P64" header tag suggests ponut64 as author (not confirmed). No upstream licence is stated.
- `INC/winder_dsp.h`: generated (see `GENERATED.txt`) with buhman/scu-dsp-asm, commit c88a3ec, plus a one-line DMAH fix. The assembler is not shipped (no licence file). Not compared with dspasm.exe.
- `saturnringlib/srl_scu_dsp.hpp` reproduces these words exactly (host test: both programs match; input was a syntax-only translation by `tests/asm2cpp.py`).

## Verification

`Samples/Modules - Winder` builds with the SRL toolchain. It ran in an emulator (headless): winder2 sets edge flags, winder.asm sets only the checked flag, and the meaning of winder.asm's output is not verified. Not run on hardware.
