# srldsp programmer's manuals

Two manuals, one for each of the Saturn's DSPs. Both follow the layout of SGL's manual: an overview of the hardware, a getting-started guide, a reference entry for every instruction or field, a programming guide, and appendices.

| Manual | Chip | Dialect | Read it for |
| --- | --- | --- | --- |
| [SCU DSP](scu-dsp.md) ([HTML](scu-dsp.html)) | SCU DSP, in the System Control Unit | `.udsp` and `.asm` | 3D transforms, division and other fixed-point code on the SCU |
| [SCSP DSP](scsp-dsp.md) ([HTML](scsp-dsp.html)) | SCSP DSP, in the sound chip | `.sdsp` | sound-RAM effects and AVR stream kernels |

## Status

Both manuals describe the code on `main` as of this change.

- SCU: the assembler, the simulator, `srldspc run` and the Saturn-side loader are in. Nothing has run on hardware yet, and the manual marks each unverified point.
- SCSP: the `steps` layer and the kernel layer are in. The `avrBeginKernel` driver and audio `effect` blocks are planned. The manual says so where it matters.

## Files

- `scu-dsp.md`, `scsp-dsp.md`: the source text, in GitHub-flavoured Markdown.
- `scu-dsp.html`, `scsp-dsp.html`: the same text as HTML, with code set in FiraCode-VF.
- `diagrams/`: block diagrams. The `.svg` file is the source. The `.png` file is rendered from it at 2x, with FiraCode-VF.
- `fonts/FiraCode-VF.ttf`: Fira Code, licensed under the SIL Open Font License 1.1 (copyright 2014 to 2021, The Fira Code Project Authors). The licence allows redistribution.
- `style/manual.css`: the stylesheet for the HTML files.

## Rebuild the HTML

Run these from this folder after you edit a manual. Pandoc is needed.

```
pandoc -f gfm -t html5 -s --css style/manual.css --metadata pagetitle="SCU DSP programmer's manual" scu-dsp.md -o scu-dsp.html
pandoc -f gfm -t html5 -s --css style/manual.css --metadata pagetitle="SCSP DSP programmer's manual" scsp-dsp.md -o scsp-dsp.html
```

## Sources

The SEGA documents the manuals were checked against are marked confidential. The manuals describe the hardware in their own words and cite section numbers. They do not reproduce SEGA's tables or figures.
