# SEQ/TON tools

Two Python 3 scripts for playing Sega Saturn SEQ music (Sega's MIDI-like sequence format) and TON banks (instrument sets) through the SGL sound driver. Written by **Frogbull** ([Frogbull/SaturnRingLib](https://github.com/Frogbull/SaturnRingLib)); the converter is based on [mid2seq](https://github.com/jfsantos/mid2seq) by João Felipe Santos. See `NOTICE.md`.

| Script | What it does |
| --- | --- |
| `saturn_mid2seq.py in.mid OUT.SEQ` | Converts a format-0 MIDI file into a SEQ file. Every instrument is forced onto TON bank 1. |
| `saturn_map_generator.py folder OUT.MAP` | Reads the `*.SEQ` and `*.TON` files in `folder`, finds the biggest of each and writes a sound RAM map (`CUSTOM.MAP`) with room for one SEQ and one TON bank (bank 1). |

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

## Memory it uses with the other sound modules

- **avr** (`modules_extra/avr`): its DSP window defaults to 128 KB at sound RAM offset 0x5E000. The TON bank 1 area of a large bank ends past that (the TON from Frogbull's sample set ends at 0x73680), so the two overlap. Keep the TON banks small, or move the window with `AVR_WINDOW_BASE` above the end the generator prints.
- **calypone** (`modules_extra/calypone`): replaces the SGL sound driver, so `SRL_ENABLE_AUDIO_SEQ_SUPPORT` and `SRL_USE_SGL_SOUND_DRIVER` do not apply with it. SEQ playback is a feature of the SGL driver.
- **PCM** through `SRL::Sound::Pcm` can play while a SEQ plays (the sample does this with a gun shot).

## Tested

`run_tests.sh` in this folder checks the map generator against the map in Frogbull's sample (same entries for the same file sizes) and converts a generated MIDI file. Nothing here has run on a Saturn or an emulator in this fork; Frogbull's sample ran in Mednafen according to its comments.
