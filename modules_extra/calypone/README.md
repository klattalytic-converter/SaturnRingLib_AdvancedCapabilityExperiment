# CalyPonè (`modules_extra/calypone`)

SCSP sound driver for SRL: Ponut64's ponèSound ([ponut64/SCSP_poneSound](https://github.com/ponut64/SCSP_poneSound);
68K driver plus SH-2 library) with SCSP slot and DSP features from Neosquid's Tethys
([Teuthida255/Tethys](https://github.com/Teuthida255/Tethys)). See `NOTICE.md` for credits. It plays 8-bit and 16-bit PCM, ADX (4-bit compressed, decoded by the 68K),
PCM/ADX streams from CD, and sets the CD-DA level. Supported module; SRL's own sound API stays the main tool.

## Requirements

- `SRL_USE_SGL_SOUND_DRIVER = 0`. CalyPonè owns the 68K, all of sound RAM, all 32 slots, the SCSP DSP and the
  master volume register. It cannot run together with the SGL sound driver (`SRL::Sound`, Cinepak audio) or
  with the `avr` module.
- Streaming (`calypone/pcmstm.h`) needs `SRL_MAX_CD_BACKGROUND_JOBS = 2` or more (the header stops the build otherwise).
- `data/SDRV.BIN` (the 68K driver) is copied to the disc root at build time. `load_drv()` loads it from there.

## Enable

```make
SRL_USE_SGL_SOUND_DRIVER = 0
MODULES_EXTRA = calypone
```

`module.mk` stops the build when `SRL_USE_SGL_SOUND_DRIVER = 1` or when another module already set
`SRL_SCSP_OWNER` (for example `avr`). It sets `SRL_SCSP_OWNER := calypone` and adds `-DSRL_SCSP_OWNER_CALYPONE=1`.
`calypone/pcmsys.h` has `#error` checks for `SRL_USE_SGL_SOUND_DRIVER == 1`, `SRL_SCSP_OWNER_AVR` and a missing
`SRL_SCSP_OWNER_CALYPONE`. `make clean` skips the make checks.

## Use

```c++
#include <calypone/pcmsys.h>

SRL::Core::Initialize(...);
load_drv(ADX_MASTER_1536);                       // after Core::Initialize; returns SDRV_OK (0) or SDRV_ERR_*
short tone  = load_16bit_pcm("TONE.PCM", 15360); // raw signed big-endian PCM, returns the sound number or -1
short chime = load_adx("CHIME.ADX");             // mono ADX, sample rate must match the ADX master rate
pcm_play(tone, PCM_SEMI, 200);                   // volume 0..255 (TL = 255 - volume)
```

`load_drv()` blocks for a few frames (it calls `SRL::Core::Synchronize()`). The 68K then builds its ADX tables,
which took 115 frames in Yabause; sounds can be loaded and queued meanwhile and start when the driver is ready.
The driver runs once per frame from `SRL::Core::OnVblank`, which `load_drv()` hooks.

The ponèSound documentation in `doc/documentation.md` applies to every ponèSound function. API (all C, `extern "C"`):

- Driver: `load_drv`, `sdrv_running`, `set_master_volume`, `pcm_reset`, `sdrv_vblank_rq` (called by the vblank hook).
- Loading: `load_16bit_pcm`, `load_8bit_pcm`, `load_adx`. File names are disc-root names (`"NAME.EXT"`).
- Playback: `pcm_play`, `pcm_parameter_change`, `pcm_cease`. Control types: `PCM_VOLATILE`, `PCM_PROTECTED`, `PCM_SEMI`,
  `PCM_FWD_LOOP`, `PCM_RVS_LOOP`, `PCM_ALT_LOOP`.
- CD-DA: `CDDA_SetVolume`, `CDDA_SetChannelVolPan`, `CDDA_Play`, `CDDA_PlaySingle`, `CDDA_Stop`.
- Streaming (`calypone/pcmstm.h`): `pcm_stream_init`, `pcm_stream_host`, `start_pcm_stream`, `stop_pcm_stream`,
  `start_adx_stream`, `stop_adx_stream`, `add_adx_front_buffer`, `add_adx_back_buffer`, `change_pcm_stream_param`,
  `change_adx_stream_param`, `new_file_request`, `new_special_request`.
- Packed sound banks (`calypone/snd.hpp`, C++, needs the `decompression` module): `SRL::Calypone::LoadSnd("CAT.SND", sounds, max)`
  loads every sound in a `.snd` file and fills `sounds[]` with the sound numbers. It uses the new C function
  `load_pcm_memory(data, size, sampleRate, is8Bit)`, which registers PCM data that is already in memory.
  Enable with `MODULES_EXTRA = decompression calypone`.
- Added from Tethys (raw SCSP register fields; a newly loaded sound has all of them off, which gives the
  ponèSound behaviour):
  - `pcm_set_envelope(n, attack, decay1, decay2, decay_level, release)`: EG rates and level, 0..31 each, key rate
    scaling off. Release runs after `pcm_cease` on a looping sound or when a sound ends.
  - `pcm_set_lfo(n, frequency 0..31, pitch_wave, pitch_depth 0..7, amplitude_wave, amplitude_depth 0..7)`, waves
    `PCM_LFO_SAW`, `PCM_LFO_SQUARE`, `PCM_LFO_TRIANGLE`, `PCM_LFO_NOISE`.
  - `pcm_set_fm(n, level 0..15, x_select 0..63, y_select 0..63)`: SCSP FM modulation input (MDL/MDXSL/MDYSL).
    The driver picks slots dynamically, so only self-modulation settings are predictable.
  - `pcm_set_source(n, PCM_SOURCE_SAMPLE | PCM_SOURCE_NOISE | PCM_SOURCE_SILENCE, bit_invert 0..3)`.
  - `pcm_set_dsp_send(n, mixer_input 0..15, level 0..7)`: send the sound to DSP input MIXS[mixer_input].
  - `pcm_clear_slot_parameters(n)`.
  - `load_dsp_effect("NAME.EFF")`: loads a Tethys/Calypso effect image (1280 bytes: COEF, MADRS and MPRO as
    stored at 0x25B00700-0x25B00BFF). Images whose program reads or writes sound RAM are refused with
    `SDRV_ERR_DSP_MEMORY`, because CalyPonè reserves no DSP ring buffer.
  - `dsp_set_effect_level(output 0..15, level 0..7, pan 0..31)`: level and pan of DSP output EFREG[output].

Sound RAM: driver and its data 0x00000-0x0C807, communication struct at 0x0C808, sounds from 0x0C828 to 0x7F000,
68K stack below 0x7FC00.

## Rebuilding the 68K driver

`68k/build.sh` (needs `gcc-m68k-linux-gnu`/`binutils-m68k-linux-gnu`, or `M68K_PREFIX=m68k-elf`) writes
`data/SDRV.BIN` and `68k/SDRV.BIN.sha256`. The shipped binary is built from `68k/main.c` in this folder with
Ubuntu GCC 13.3.0 (8332 bytes). `68k/sdrv-ponesound-upstream.bin` is the unmodified upstream binary, for reference
only: its communication struct sits at a different address, so it does not work with this SH-2 code.

## Verification

- Compiled and linked with SRL flags, no warnings (`-W`), in `Samples/Modules - CalyPone`.
- Ran in Yabause 0.9.15 (`tools/scripts/run_headless.sh`): driver loads and runs; PCM, ADX, 8-bit PCM and the DSP
  image load; pad A/B/C key a slot (the sample reads the KYONB bits back), the looping sound keys off again.
  Yabause runs headless without audio output, so nothing was heard.
- Build guards tested (SGL driver on, `avr` before or after `calypone`, header checks, streaming with one CD job).
- Not verified: hardware, audio output, streaming (`pcmstm`), CD-DA, FM and DSP effect output.

## Licence

MIT (ponèSound, (c) 2020 ponut64; Tethys parts, (c) 2024 Teuthida, the GitHub account of Neosquid). See `LICENSE` and `NOTICE.md`.

## Sound banks (.snd)

A `.snd` file holds several PCM sounds, each LZSS-compressed when that makes it smaller. The format and packer come
from [Ponesound-SRL](https://github.com/bimmerlabs) (MIT, maschine). Describe the sounds in a `SOUND.json`:

```json
{
  "CAT.SND": {
    "MEOW1.PCM": { "SampleRate": "15360", "BitDepth": "1" },
    "MEOW2.PCM": { "SampleRate": "15360", "BitDepth": "1" }
  }
}
```

`BitDepth` is `1` for 8-bit PCM and `0` for 16-bit PCM. Put `SOUND.json` and the `.PCM` files in one folder and run

```
python3 modules_extra/calypone/tools/PcmCompress.py <that folder> <project>/cd/data
```

The `.snd` file name must be capitals in 8.3 form (`CAT.SND`), or GFS will not find it.

## Beside avr

avr (engine 2) needs no 68K and works beside calypone. It keeps a 128 KB window of sound RAM at `avrWindowBase()` (default
0x5E000). Call `pcm_reserve_top(avrWindowBase())` before loading samples so none land in it, and use one DSP program owner:
with avr in the build, `load_dsp_effect()` returns `SDRV_ERR_DSP_OWNER`. PCM, ADX, FM and the effect sends
(`pcm_set_dsp_send`, `dsp_set_effect_level`) keep working. Not yet run on hardware.
