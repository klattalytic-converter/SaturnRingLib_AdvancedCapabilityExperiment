# Third-party material in scudsp

## scu-dsp-asm (`tools/scu-dsp-asm/`)

An assembler and disassembler for SCU DSP mnemonics in SEGA syntax, by buhman.

- Source: https://github.com/buhman/scu-dsp-asm, release 3, commit c88a3ec75c9076565cd7ea918708f6f98cfd11f6.
- The repository has no licence file. It is used and shipped here with the permission of this fork's owner,
  on the condition that the author is credited. Any other use needs the author's own permission.
- One local change, in `tools/scu-dsp-asm/parser.cpp`, function `parser_t::dma()`: the DMA hold flag is passed as a
  `dma::hold_t` instead of a `bool`. With the bool, every `DMAH` assembled as a plain `DMA` (`DMAH2 D0,MC0,8` gave
  `0xc0010008`, correct is `0xc0014008`). Also not copied: `dsp-notes.ods` (same content as `dsp-notes.csv`),
  `release.sh`, `.gitignore`.

## SEGA SCU DSP tools (`tools/sega/`)

`DSPASM.EXE` and `DSPSIM.EXE`, the SEGA assembler and simulator for DOS, with their sample programs
(`udiv.asm`, `dsp_normal.asm`) and `dsplang.xml` (Notepad++ syntax colours). SEGA's tools are no longer
proprietary, per the fork's owner. They run in DOSBox. scu-dsp-asm's tests use `DSPASM.EXE` as the reference.
