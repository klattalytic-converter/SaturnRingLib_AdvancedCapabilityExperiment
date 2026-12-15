# Credits and licence

CalyPonè is built from two projects, and their authors deserve the credit for what it can do:

- **Ponut64**: ponèSound, <https://github.com/ponut64/SCSP_poneSound>. The 68K sound driver and the SH-2 library (`68k/`, `src/pcmsys.c`, `INC/calypone/pcmsys.h`) start from it. MIT, copyright 2020 ponut64.
- **Neosquid**: Tethys, <https://github.com/Teuthida255/Tethys> (GitHub account Teuthida255; the copyright line reads "Teuthida"). The SCSP slot and DSP features, the effect image format and parts of the 68K driver come from it. MIT, copyright 2024 Teuthida.

Both licence texts are kept unchanged in `LICENSE`. Keep that file and this notice when you copy or redistribute the module. The originals' own READMEs are in `doc/upstream-README.md` and `doc/tethys-README.md`.

## What this fork changed

- `.snd` sound banks, the SRL integration and build guards, `pcm_reserve_top()` and `pcm_sample_limit()` so that a sample area can stay out of avr's window, and the DSP owner switch (`SRL_SCSP_DSP_OWNER`) so that avr can own the SCSP DSP.

These changes are not from the original authors and are not endorsed by them.
