# truemotion: Duck TrueMotion S movie player

> **Licence note.** `lib/LIBDXL.A`, `lib/LIBHFB.A` and the player sources in `src/` come from the Duck TrueMotion S
> SDK for Sega Saturn (c) 1994-95 The Duck Corporation. The original licence text on the developer disk
> (`LICENSE.TXT`, `DOCS/DUKSEGA.TXT`) called the SDK confidential under NDA. The project owner states that the
> TrueMotion tools and files have since been released to the public as obsolete, so this module is treated as
> distributable. That statement was not independently checked against a Duck Corporation release; if you
> redistribute, keep the copyright notices intact.
> Only the library symbol tables (`nm`) and the documented API were used; the libraries were not disassembled.

Plays TrueMotion S video (with interframe) and its audio (22/44 kHz, 8/16-bit PCM or Duck DK4BIT 4:1,
mono or stereo) from `.AVI` files made with the Duck Video for Windows codecs. Only Duck-coded AVIs work.

## Enable

```make
SRL_USE_SGL_SOUND_DRIVER = 1
MODULES_EXTRA = truemotion
# TRUEMOTION_PCM_STREAM = 6        # SGL driver PCM stream for movie audio, 0..7
# TRUEMOTION_PCM_RING = 0x20000    # sound RAM offset of the PCM ring, 16-byte aligned
```

`module.mk` stops with `$(error)` when `SRL_USE_SGL_SOUND_DRIVER` is not 1, when `SRL_SCSP_OWNER` is set
(avr, calypone), and when `SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1` while the ring is at the default 0x20000.
`make clean` skips these checks. `truemotion/tm_player.h` has `#error` checks for the same driver setting,
for `SRL_SCSP_OWNER_AVR/CALYPONE/PONESOUND`, for the ring range and for the stream number.

## Requirements and resources

- SGL sound driver (loaded by `SRL::Core::Initialize`). Audio uses `SND_StartPcm/SND_StopPcm/SND_GetPcmPlayAdr`
  on one PCM stream (default 6). Keep that stream free: `SRL::Sound::Pcm` channel 3 is said to map to stream 6
  (from the audio analysis, not checked here).
- Sound RAM: PCM ring of up to 4 x 0xB000 = 0x2C000 bytes from `TRUEMOTION_PCM_RING` (default 0x20000-0x4BFFF,
  inside the unused tone bank 1 area of BOOTSND.MAP). 8-bit mono uses only the first 0xB000 bytes. CUSTOM.MAP
  (SEQ support) leaves no free 0x2C000-byte range.
- HWRAM heap (C `malloc`): the movie buffer (`Settings::BufferSize`, default 256 KB, minimum 128 KB) plus about
  280 KB for the libraries' own buffers (Duck documentation figure). The sample has 592,004 bytes free after
  `SRL::Core::Initialize`. All Duck buffers are in HWRAM because GFS (SCU transfer mode) and `DMA_ScuMemCopy`
  write into them; the libraries get them through the cache-through alias (address | 0x20000000).
- VDP1 VRAM: one or two RGB555 textures of the frame size, width rounded up to a multiple of 8
  (2 x 153,600 bytes for 320x240).
- GFS: one open file (`SRL_MAX_CD_BACKGROUND_JOBS = 1` is enough if nothing else keeps a file open).
  The CD is read continuously while a movie plays. Do not issue libcopro commands during playback.
- `SRL::Core::OnVblank`: one handler is added on the first `Open()` and stays registered.
- Master CPU only. One movie at a time.

## API

C++ (`#include <truemotion.hpp>`):

- `TrueMotion::Settings`: `BufferSize`, `Preload`, `PcmStream`, `PcmRingOffset`, `PcmLevel`, `PcmPan`, `Buffers` (1 or 2).
- `TrueMotion::Player`: `bool Open(const char* file, const Settings& = {})` opens and starts playback;
  `void Update()` once per main-loop frame; `bool Draw(Vector3D location = {0, 0, 500}, Vector2D scale = {1, 1})`
  queues the current frame as a VDP1 sprite; `bool IsFinished()`; `void Close()` (also run by the destructor);
  `SetPaused(bool)`, `IsOpen()`, `HasAudio()`, `GetFrame()`, `GetResolution()`, `GetLastError()`.
- File names: `\` or `/` separated; a leading separator starts at the root directory; directory parts change the
  current GFS directory through `SRL::Cd::ChangeDir` and it stays changed.
- `GetLastError()`: 0 ok, -1 file not found, -2 not enough memory, -3 or lower bad file format, -10 a movie is
  already open, -11 bad settings.

C (`#include <truemotion/tm_player.h>`): `tm_default_config`, `tm_open`, `tm_start`, `tm_update`,
`tm_display_target`, `tm_state`, `tm_frame`, `tm_has_audio`, `tm_set_paused`, `tm_close`, `tm_vblank`.
`truemotion/duck.h` declares the Duck library functions (DUCKAPI.TXT).

```cpp
TrueMotion::Player player;
if (player.Open("MOVIE.AVI"))
{
    while (!player.IsFinished())
    {
        player.Update();
        player.Draw();
        SRL::Core::Synchronize();
    }
}
```

## Files

- `lib/LIBHFB.A`, `lib/LIBDXL.A`: Duck COFF libraries, unchanged (`SATURN/SEGALIB/LIB`).
- `src/tm_file.c`: DUKFILE.C without `GFS_Init`. `src/tm_audio.c`: DUKAUDIO.C without the SBL driver and map.
  `src/tm_player.c`: DKAVIFilePlay/playFrames as a state machine. `src/tm_mem.c`: `duck_malloc/calloc/free`
  on SRL `malloc` (replaces DUKMEM.C). `src/tm_srl.cxx`: `SRL::Cd::ChangeDir` and `OnVblank` glue.
- Left out: DUKSLAVE.C, DUKVBLNK.C, DUKMEM.C, DUKSEGA.C, SDATA.ASM, SOUNDATA/*, ENTRY.S, STACK.S, the SBL
  `SPR_*`/`SCL_*` setup and pad code.

## Verification

- Compiles and links with GCC 14.2.0 (`make all`, sample "Samples/Modules - TrueMotion"). All library references
  resolve: `DMA_ScuMemCopy` from LIBSGL.A, `__ashiftrt_r4_*`, `__ashlsi3`, `__movstr`, `__sdivsi3`, `__udivsi3`
  from libgcc, `_ctype_`, `isdigit`, `memcpy`, `strcmp`, `strstr` from newlib, the `duck_*` hooks and `gooseCD`
  from `src/`.
- Ran in Yabause (run_headless.sh): the sample's no-movie path shows its message and keeps running.
- **Not verified:** movie playback, audio, A/V sync. The Duck disk contains no TrueMotion AVI and none could be made
  here (the encoder is a Windows codec).

## Licence

Duck TrueMotion S SDK, (c) 1994-95 The Duck Corporation, originally NDA-confidential, since released publicly (see the licence note above). SGL is (c) SEGA.
