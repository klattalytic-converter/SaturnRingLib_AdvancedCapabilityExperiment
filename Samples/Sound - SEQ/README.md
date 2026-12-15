# Sound - SEQ

Plays Sega SEQ music (with a TON instrument bank) through the SGL sound driver, with a PCM gun shot on top. By **Frogbull** ([Frogbull/SaturnRingLib](https://github.com/Frogbull/SaturnRingLib)), ported into this fork. Tools and the map format are described in `tools/scripts/SEQ_TON_MAP_Tools/README.md`.

## Music files

`cd/data` holds the files from Frogbull's sample: `CUSTOM.MAP`, SEQ files `BGM01 SONIC FF7 CRASHB SONG_07P AFTERB DAYTO` and TON banks `BGM01 MUSIC SONG_07 SE`, plus `GUN.PCM`. Where they come from, as Frogbull's comments in `main.cxx` give it:

- `BGM01.SEQ` and `BGM01.TON`: the mid2seq project.
- `SONG_07.TON` and `SONG_07P.SEQ` (patched to use bank 1 only): Funky Fantasy (J). `MUSIC.TON` and `SE.TON`: Shining Wisdom (US). These are taken from commercial games; they are here for the sample at the fork owner's request.
- `SONIC.SEQ`, `AFTERB.SEQ` and `FF7.SEQ`: MIDI files converted by Frogbull with `saturn_mid2seq.py`. `CRASHB.SEQ` and `DAYTO.SEQ` have no source noted.

To use your own music instead, put the `.SEQ` and `.TON` files in `cd/data`, edit the two lists in `main.cxx` to match, then make the map:

```
python3 tools/scripts/SEQ_TON_MAP_Tools/saturn_map_generator.py "Samples/Sound - SEQ/cd/data" "Samples/Sound - SEQ/cd/data/CUSTOM.MAP"
```

Make a SEQ from a format-0 MIDI file with `saturn_mid2seq.py in.mid OUT.SEQ`. This sample does not use avr; with avr, read "Using it with avr" in the tools README (Frogbull's biggest TON bank does not fit beside avr's window).

## Controls

D-pad up/down: volume. Left/right: tempo. Start: stop or start the music. X: next SEQ. Y: next TON. B: pause or resume. A: PCM gun shot. Z: reset volume and tempo.

## Notes

- The makefile sets `SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1`, which makes `SRL::Sound::Hardware::Initialize()` read `CUSTOM.MAP` instead of `BOOTSND.MAP`.
- The sample loads a whole SEQ and a whole TON into the heap before copying them to sound RAM. With Frogbull's biggest files (about 288 KB together) that is more than `SRL_MALLOC_MEMORY = 204800`; raise it, or use smaller banks.
- A SEQ or TON file bigger than its bank in `CUSTOM.MAP` is refused before it is copied.
- Not run on a Saturn or an emulator in this fork.
