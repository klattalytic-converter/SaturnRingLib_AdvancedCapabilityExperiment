# Credits and licence

libavr is the work of **JollyRodgerXP**: <https://github.com/Jollyrogerxp/AVR>. The vertex transform program, the buffers and the user-program API in this module start from that project.

Licence: MIT. The licence text is kept unchanged in `LICENSE.txt` (its copyright line reads "saturn-examples contributors", as in the copy this module started from). Keep that file and this notice when you copy or redistribute the module.

## What this fork changed

- Engine 2 (`src/avr2.c`, `src/avr_geo2.*`): no 68K helper; the vertex index comes from a counter word in sound RAM. Engine 1 is the original 68K design.
- Effect sections and composer (`src/avr_effect.*`), stream kernels built by `srldspc` (`src/avr_kernel.c`).
- Host model of the SCSP DSP and its tests (`test/`); the model follows MAME's `scspdsp.cpp`, see `test/NOTICE.md`.
- `AVR Probe` sample for checking DSP behaviour on an emulator or a Saturn.

These changes are not from the original author and are not endorsed by them.
