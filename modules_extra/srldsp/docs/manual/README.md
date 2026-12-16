# srldsp programmer's manuals

Two manuals, one for each of the Saturn's DSPs, written for the v4 srldsp language ([syntax.md](../syntax.md)). They are typeset after SEGA's ST-series manuals: Palatino text, Helvetica headings, a general notice page, numbered figures, the page number at the bottom left, and a diagonal watermark.

| Manual | Chip | Dialect | Read it for |
| --- | --- | --- | --- |
| [SCU DSP](scu-dsp.md) ([HTML](scu-dsp.html), [PDF](scu-dsp.pdf)) | SCU DSP, in the System Control Unit | `.udsp` and `.asm` | 3D transforms, division and other fixed-point code on the SCU |
| [SCSP DSP](scsp-dsp.md) ([HTML](scsp-dsp.html), [PDF](scsp-dsp.pdf)) | SCSP DSP, in the sound chip | `.sdsp` | sound-RAM effects and AVR stream kernels |

## Status

Both manuals describe the code at PR 11 (v4 syntax). Every complete example was checked with `srldspc`.

- SCU: the assembler, the simulator, `srldspc run` and the Saturn-side loader are in. Nothing has run on hardware yet, and the manual marks each unverified point.
- SCSP: the `steps` layer and the kernel layer are in. The `avrBeginKernel` driver, `run` for kernels and audio `effect` blocks are planned. The manual says so where it matters.

## Files

- `scu-dsp.md`, `scsp-dsp.md`: the source text, in GitHub-flavoured Markdown.
- `scu-dsp.html`, `scsp-dsp.html`, `scu-dsp.pdf`, `scsp-dsp.pdf`: the typeset output. Built by `build.sh`.
- `diagrams/`: figures. Each `.svg` is the source and each `.png` is rendered from it at 2x. Code in diagrams is set in Intel One Mono.
- `style/manual.css`: page layout, fonts, the watermark and the corner line art. `style/cover-*.html`: the general notice pages.
- `fonts/`: Fira Code (code in the text) and Intel One Mono (code in diagrams), both SIL Open Font License 1.1, and NiseSegaSaturnU for the cover title. The license of NiseSegaSaturnU is not stated in the font file.
- `art/MetalSketch.png`: the line art printed in the bottom corner of each page.

## Rebuild

Run `./build.sh` from this folder after you edit a manual. It needs pandoc, and node with Playwright for the PDFs. `NO_PDF=1 ./build.sh` builds the HTML only.

## Sources

The manuals draw on SEGA's technical documents (ST-069, ST-070, ST-097, ST-124, ST-129, ST-151, ST-240-A, ST-240-B and their addenda, and technical bulletin 51). These documents have been public for years and the owner confirmed that portions may be copied. Copied text is marked as SEGA's and cites its source.
