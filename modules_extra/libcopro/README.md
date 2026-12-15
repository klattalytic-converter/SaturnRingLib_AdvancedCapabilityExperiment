# libcopro for SaturnRingLib

Lets an SRL game hand work to the SH-1 inside the Saturn's CD-Block. The SH-2 side is a small C
library (`src/copro.c`, `INC/copro.h`) with C++ classes on top (`INC/libcopro.hpp`). Six SH-1
modules ship as packaged binaries (`src/*_module_pkg.c`). The SH-1 firmware extension is
`data/COPRO.ENC`.

## Requirements

- A modchipped Saturn booting a burned disc that has `COPRO.ENC` in its root directory and the
  extension fields in its header. Without them `Copro::System::Init()` returns false. The modules
  have no SH-2 version.
- python3 on the build machine (Python standard library only). The disc patch runs during `make all`.
- Emulators: Yabause 0.9.15 (high-level CD-Block) answers "not found", checked with the sample.
  No emulator that runs the real CD-Block firmware was tried.

## Enable

In the project makefile:

    MODULES_EXTRA = libcopro

`make all` then does the following:

1. SRL copies `data/COPRO.ENC` into `cd/data`, so it lands in the disc's root directory.
2. After SRL has made the ISO, and before it converts the ISO into the raw `.bin`, module.mk runs
   `tools/add_extension.py`. The script writes the FAD of COPRO.ENC to header offset 0xF8 and its
   length to 0xFC, both big-endian.
3. SRL's own `BuildDrop/<CD_NAME>.bin/.cue` now has both fields, plus any CD-DA tracks.
   `BuildDrop/<CD_NAME>-copro.cue` is also written. It is a data-only cue that points at the `.iso`.

`LIBCOPRO_MODULES` lists the SH-1 packages that get linked. The default is all six,
`physics audio r3d geo fluid bench`, about 37 KB in total. Using a class whose package is left out
fails at link time with an undefined `*_module_package`.

Set `LIBCOPRO_PATCH_DISC = 0` in the makefile to skip step 2. `LIBCOPRO_PYTHON` selects the
interpreter. No `post.makefile` is needed. An older `post.makefile` with `post_build: libcopro_disc`
still works.

## API

C++ (`libcopro.hpp`, namespace `Copro`). Each job follows the same pattern: start it, call
`Update()` once per frame until it returns true, then read the result. None of these calls wait
for the SH-1.

| Class | Use |
| --- | --- |
| `System` | `Init()`, `IsReady()`, `Protocol()`, `Release()` (empties libcopro's partitions before big loads) |
| `Physics` | `SetBox`, `AddBall`, `Reset`, `SetTilt`, `SetGravity`, `SetMaterial`, `Kick`, `Step`, `Update`, `Result` |
| `Fluid` | `SetBox`, `SetTilt`, `SetQuality`, `Fill`, `Shake`, `Step`, `Update`, `Result` |
| `Echo` | `SetWalls`, `SetQuality`, `Trace`, `Update`, `Result` |
| `Bench` | `SetData`, `Start`, `Update`, `Checksum` |
| `Renderer3D` | `Init`, `Resident`, `Frame` + `r3d_frame_*`, `Start`, `Poll`/`Update`, `Status` |
| `Geometry` | `Init`, `Resident`, `Start`, `Update`, `Raw` |
| `Overlay` | two RGB555 VDP1 textures that R3D renders into in turn: `Init`, `Ready`, `Render`, `Draw` |
| `Job` | the job channel that Physics, Fluid, Echo and Bench use; works for your own module too |

C (`copro.h`): `copro_init`, `copro_saturn_port`, `copro_module_load`, `copro_module_loaded`,
`copro_claim`, `copro_claimed`, `copro_put`, `copro_get`, `copro_delete`, `copro_sectors`,
`copro_submit`, `copro_poll`, `copro_wait`, `copro_job_ended`, `copro_release` and
`copro_command`. Errors are negative `COPRO_E_*` values. `copro_r3d.h` and `copro_geo.h` hold
the R3D and GEO helpers.

## Sharing the CD-Block

- Partitions and filters 16 to 23 by default: JobIn 16, JobOut 17, Scratch 18, resident data from
  19, R3D/GEO 21 to 23. GFS (`LIBCD.A`, `GFS_CDC.O`: `_GFCD_AllocBuf`, `_GFCD_AllocFilt`) takes the
  lowest free index from 0 to 23. The convention therefore holds while GFS uses fewer than 16 at
  the same time.
- Call libcopro from the master SH-2 main loop only. Never call it from an interrupt handler or
  the slave SH-2. SRL's `Cd` calls are synchronous, so from the main loop no GFS read is ever in
  flight. Do not use libcopro while a library streams from the CD with asynchronous GFS reads
  (TrueMotion, Cinepak or ponesound streaming).
- Every command first waits for CMOK and holds interrupts masked (SR.I = 15) from the CMOK check to
  the answer, as SGL's `CDREG_CmdRsp` does. libcopro clears DRDY after each data transfer and leaves
  the completion flags EHST and ESEL as the CD-Block set them. SGL's CDC layer checks for EHST
  before its next sector command.
- One module sits on the SH-1 at a time (16 KB slot). Starting a job of another module uploads it
  first and wipes the old module's variables. Physics and Fluid send their state again when that
  happens.
- A job takes 5 to 400 ms, depending on the module. Draw the last result in between.

## Verification

- Compiled and linked with SRL's GCC 14.2.0 (`make all` in `Samples/Modules - CoPro`). The module
  sources give no warnings. The disc image and SRL's raw `.bin` both carry FAD 243 and 2400 bytes
  at 0xF8, checked with od.
- The sample was run in Yabause 0.9.15 (headless). It shows "Extension not found", and a GFS file
  read after `Init()` still works.
- Not run anywhere: the SH-1 path (the extension, module upload, jobs). The SH-1 side's CRC check
  of a module package was not verified. Its source is not in this folder.

## Licence

`LICENSE-LysergicWarp.txt` (BSD 3-Clause, LysergicWarp) covers the SH-1 firmware in
`data/COPRO.ENC`. Ship that file with any disc that carries the firmware. The module has no other
licence file, and the source files have no licence headers.
