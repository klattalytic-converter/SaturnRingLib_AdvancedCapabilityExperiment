# SEQ/TON tools

Two Python 3 scripts for playing Sega Saturn SEQ music (Sega's MIDI-like sequence format) and TON banks (instrument sets) through the SGL sound driver. Written by **Frogbull** ([Frogbull/SaturnRingLib](https://github.com/Frogbull/SaturnRingLib)); the converter is based on [mid2seq](https://github.com/jfsantos/mid2seq) by João Felipe Santos. See `NOTICE.md`.

| Script | What it does |
| --- | --- |
| `saturn_mid2seq.py in.mid OUT.SEQ` | Converts a format-0 MIDI file into a SEQ file. Every instrument is forced onto TON bank 1. |
| `saturn_map_generator.py folder OUT.MAP [--avr-window-base ADDR] [--reserve BYTES]` | Reads the `*.SEQ` and `*.TON` files in `folder`, finds the biggest of each and writes a sound RAM map (`CUSTOM.MAP`) with room for one SEQ and one TON bank (bank 1). |

## Use

1. Put your SEQ and TON files in one folder and run the map generator on it. It prints the sizes it reserved and the addresses.
2. Copy `CUSTOM.MAP`, the SEQ files and the TON files into the project's `cd/data`.
3. In the project makefile set `SRL_USE_SGL_SOUND_DRIVER = 1` and `SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1`. With the second option, `SRL::Sound::Hardware::Initialize()` loads `CUSTOM.MAP` where it would load `BOOTSND.MAP`.
4. At run time copy a SEQ and a TON into sound RAM at the addresses from the map, then play with `slBGMOn((1 << 8) + 0, 0, volume, 0)`; `slBGMOff`, `slBGMPause`, `slBGMCont`, `slBGMTempo` and `slBGMFade` control it. `Samples/Sound - SEQ` does all of this, including reading the offsets back out of `CUSTOM.MAP`.

Changing the SEQ or TON means loading the new data over the old one, with `slBGMOff()` first. The map is fixed at build time, so size it for the biggest file you will load.

## The map

Each entry is 8 bytes: command, 24-bit start address, flags (0x80 here), 24-bit size. The list ends with `0xFFFF`. Addresses are offsets in the 68000's sound RAM, where the driver's data starts at 0xB000 (so `0x25A0B000` from the SH-2 is address 0xB000 in the map).

| Entry | Command | Start | Size |
| --- | --- | --- | --- |
| DSP work area | 0x30 | 0x00C000 | 0x010040 |
| DSP program | 0x20 | 0x01C040 | 0x000540 |
| SEQ bank 0 (kept for compatibility) | 0x10 | 0x024580 | 0x00016E |
| TON bank 0 (kept for compatibility) | 0x00 | 0x0246EE | 0x0088EC |
| SEQ bank 1 | 0x11 | 0x02CFDC | largest SEQ, rounded up to 0x20 |
| TON bank 1 | 0x01 | after SEQ bank 1, rounded up to 0x20 | largest TON, rounded up to 0x20 |

The first four rows are copied from a working map; Frogbull notes the bank 0 block may be unneeded but the driver misbehaved without it. The generator writes a 2-byte terminator. The `CUSTOM.MAP` in Frogbull's sample has 8 bytes of 0xFF at the end instead; both are read the same way by the sample.

## Using it with avr

SEQ playback keeps the TON bank in sound RAM the whole time a song plays, and avr engine 2 needs a 128 KB window in the same 512 KB (`AVR_WINDOW_BASE`, default 0x5E000, highest allowed 0x60000). Frogbull's biggest TON bank (247 KB) ends at 0x73680, inside the window, so the two cannot share sound RAM. Keeping the bank somewhere else and copying it in does not help: the 68K reads it from sound RAM during playback, so it takes that space either way, and the music cannot pause while avr runs. `SRL_SEQ_WITH_AVR` in the project makefile picks one of two modes:

| Mode | What happens |
| --- | --- |
| `clamp` (default) | The TON bank must end at or below `AVR_WINDOW_BASE`. Make the map with `saturn_map_generator.py folder CUSTOM.MAP --avr-window-base 0x5E000` (use the same value as the makefile); it refuses a TON file that is too big and lists each one with the bytes it is over. At make time `modules_extra/avr/module.mk` reads `cd/data/CUSTOM.MAP` with `check_map.sh` and stops the build if any entry ends above the window. The sample refuses, before any DMA, a SEQ or TON file bigger than its bank in the map. |
| `off` | SEQ/TON is switched off while avr is built in: the SGL driver loads `BOOTSND.MAP` and the TON banks use no sound RAM. |

Room for a TON bank with the default 41 KB SEQ reserve (TON starts at 0x37040): 159,680 bytes with the window at 0x5E000, 167,872 bytes at 0x60000. `--reserve BYTES` takes more off that for whatever else lives under the window, for example calypone samples. To shrink a TON: fewer or shorter samples, lower sample rates, 8-bit samples. Mode switches in avr never change the budget, because that would mean unloading music mid-level.

Not done: a build that drops the compatibility SEQ0/TON0 entries (about 36 KB, which would raise the budget by that much). Frogbull saw problems without them, so it is left for someone who can test on a Saturn. Keeping songs in a RAM cartridge as a cache, to switch songs faster than reading the CD, is also open.

## Other sound modules

- **calypone** (`modules_extra/calypone`) replaces the SGL sound driver, so `SRL_ENABLE_AUDIO_SEQ_SUPPORT` and `SRL_USE_SGL_SOUND_DRIVER` do not apply with it. SEQ playback is a feature of the SGL driver.
- **PCM** through `SRL::Sound::Pcm` can play while a SEQ plays (the sample does this with a gun shot).

## Tested

`run_tests.sh` in this folder checks the map generator against the map in Frogbull's sample (same entries), the converter against `FF7.SEQ` (`FF7_Battle.mid` gives it byte for byte), the avr limits, `check_map.sh`, and the make-time check in the avr module. Nothing here has run on a Saturn or an emulator in this fork; Frogbull's sample ran in Mednafen according to its comments.
