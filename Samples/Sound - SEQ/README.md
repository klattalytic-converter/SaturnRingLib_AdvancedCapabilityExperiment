# Sound - SEQ

Plays Sega SEQ music (with a TON instrument bank) through the SGL sound driver, with a PCM gun shot on top. By **Frogbull** ([Frogbull/SaturnRingLib](https://github.com/Frogbull/SaturnRingLib)), ported into this fork. Tools and the map format are described in `tools/scripts/SEQ_TON_MAP_Tools/README.md`.

## Music files

The sample looks for these in `cd/data`: `CUSTOM.MAP`, SEQ files `BGM01.SEQ SONIC.SEQ FF7.SEQ CRASHB.SEQ SONG_07P.SEQ AFTERB.SEQ DAYTO.SEQ` and TON banks `BGM01.TON MUSIC.TON SONG_07.TON SE.TON` (the lists at the top of `main.cxx`). Without them it prints "Missing CUSTOM.MAP" and plays nothing. Frogbull's set took the TON banks from Funky Fantasy (J) and Shining Wisdom (US), and the BGM01 pair from the mid2seq project; this fork does not carry them.

To use your own music: put the `.SEQ` and `.TON` files in `cd/data`, edit the two lists in `main.cxx` to match, then make the map:

```
python3 tools/scripts/SEQ_TON_MAP_Tools/saturn_map_generator.py "Samples/Sound - SEQ/cd/data" "Samples/Sound - SEQ/cd/data/CUSTOM.MAP"
```

Make a SEQ from a format-0 MIDI file with `saturn_mid2seq.py in.mid OUT.SEQ`.

## Controls

D-pad up/down: volume. Left/right: tempo. Start: stop or start the music. X: next SEQ. Y: next TON. B: pause or resume. A: PCM gun shot. Z: reset volume and tempo.

## Notes

- The makefile sets `SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1`, which makes `SRL::Sound::Hardware::Initialize()` read `CUSTOM.MAP` instead of `BOOTSND.MAP`.
- The sample loads a whole SEQ and a whole TON into the heap before copying them to sound RAM. With Frogbull's biggest files (about 288 KB together) that is more than `SRL_MALLOC_MEMORY = 204800`; raise it, or use smaller banks.
- Not run on a Saturn or an emulator in this fork.
