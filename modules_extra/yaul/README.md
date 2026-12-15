# yaul: Yaul (libyaul 0.3.1) components for SRL

Parts of Yaul that can run next to SGL and SRL. The module leaves out Yaul's start-up,
kernel, interrupt set-up and hardware drivers (SCU, VDP1, VDP2, SMPC, CD-block, sound),
because SGL and SRL own that hardware. It replaces the older `yaul-libs` module.

## Components

| Name | Header | What it is |
| --- | --- | --- |
| `gamemath` | `gamemath.h`, `gamemath/...` | `fix16_t` 16.16 fixed point, `angle_t`, vectors, 3x3 and 4x3 matrices, quaternions, planes, colour types, integer helpers; C and C++ API |
| `bcl` | `bcl.h` | `bcl_lz_decompress`, `bcl_rle_decompress`, `bcl_huffman_decompress`, `bcl_prs_decompress` (buffer to buffer) |
| `tga` | `tga.h` | `tga_read`, `tga_image_decode`, `tga_image_decode_tiled`, `tga_cmap_decode`, `tga_error_stringify` for a TGA file already in memory |
| `crc` | `crc.h` | `crc_calculate`: CRC-8, polynomial 0x07, initial value 0 |
| `prng` | `prng.h` | `prng_xorshift32_seed`/`prng_xorshift32`, `prng_xorwow_seed`/`prng_xorwow` |
| `fiber` | `fiber.h` | cooperative fibers: `fiber_init`, `fiber_stack_allocator_set`, `fiber_fiber_init`, `fiber_fiber_deinit`, `fiber_yield` |
| `menu` | `menu.h`, `scroll_menu.h`, `yaul_srl/dbgio.h` | text menus (`menu_*`, `scroll_menu_*`) drawn with `SRL::Debug::Print`; `yaul_srl_dbgio_home(x, y)` sets where the next menu is drawn |

`fiber` pulls in `gamemath` automatically. libmic3d is not shipped yet: it needs an SGL back end.

Every object of a selected component is linked. Code size (`.text`, SRL flags, -O2): gamemath
about 10 KB, menu 2.6 KB, tga 2.4 KB, bcl 1.2 KB, fiber 0.4 KB, crc 0.3 KB, prng 0.2 KB.

## Enable

In the project makefile:

    MODULES_EXTRA   = yaul
    YAUL_COMPONENTS = gamemath bcl tga crc prng fiber menu

`YAUL_COMPONENTS` defaults to `gamemath bcl tga`. An unknown name, or `mic3d`, stops the build
with an error. Include the headers directly from C or C++; they carry their own `extern "C"`.

## Requirements

- Only libfiber allocates memory: by default `fiber_fiber_init` takes its stack from `memalign`
  and `fiber_fiber_deinit` returns it with `free`. The module relies on SRL core providing C
  `malloc`/`memalign`/`free` on `SRL::Memory`; it ships no allocator of its own.
  `fiber_stack_allocator_set(alloc, free)` replaces both, for example with static buffers.
- The other components work on caller-supplied buffers.

## Rules

- libfiber: master SH-2 only. Cooperative only: never call `fiber_yield` from an interrupt
  handler or an SRL callback such as `SRL::Core::OnVblank`. A fiber entry function must never
  return. Call `fiber_init()` once before the first `fiber_fiber_init`. Stack sizes are
  rounded up to a power of two and clamped to 16..4096 bytes. A new fiber starts with the
  interrupt mask that was current when `fiber_fiber_init` ran. MACH/MACL are not switched
  (`fiber_context_mac_save`/`restore` exist for that); the switch leaves GBR and VBR to SGL.
- Interrupts run on the stack of whichever fiber is running. Measured in Yabause: the SGL
  VBlank interrupt with SRL's VBlank handling used 264 bytes of a fiber stack, and a fiber
  calling `SRL::Debug::Print` with a format argument used 584 bytes. Give every fiber at least
  1 KB unless you have measured less.
- No fix16 division in interrupt handlers or SRL VBlank callbacks: gamemath divides with the
  SH-2 DIVU, which SGL and SRL also use from mainline code, and there is no locking.
- libmenu: `menu_update` prints with `SRL::Debug::Print`; only `\n` is interpreted, Yaul's
  escape sequences are not.

## Blocked Yaul functions

The vendored `cpu/` headers declare functions for hardware that SGL or SRL own. In game code
these fail to compile with a message that names the owner: `cpu_reg_gbr_set`, `cpu_reg_vbr_set`,
`cpu_frt_*` setters and `cpu_frt_init`, `cpu_intc_ihr_set`/`clear`, `cpu_intc_priority_a/b_set`,
`cpu_dual_*` (slave CPU and stacks), `cpu_divu_interrupt_priority_set`, `cpu_divu_ovfi_set`.
The module does not ship Yaul's other hardware headers, so their functions are not declared.
`make yaul_guard_test`, run in a project that enables the module with the SRL compiler on
`PATH`, checks this with `tests/guard_test.c`, which is not part of normal builds.

## Verification

- Compiled and linked with SRL's flags (sh2eb-elf GCC 14.2, `-std=c2x` / `-std=c++23`).
  Remaining warnings come from upstream `tga.c` (three `-Wmaybe-uninitialized`, one `-Wsign-compare`).
- Ran in Yabause 0.9.15 (headless, no real hardware): `Samples/Modules - Yaul` (gamemath
  results, bcl LZ, tga, crc, prng, two fibers yielding every frame, menu on the pad), and a
  scratch test of libfiber's default allocator path, VBlank interrupts on a fiber stack,
  `fiber_fiber_deinit` and re-initialisation.
- `make yaul_guard_test`: 22 of 22 blocked calls rejected in C and in C++.
- Not verified on a real Saturn.

## Upstream limitations kept as is

- `fix16` sin/cos use a 1024-entry table without interpolation (0.35 degree steps):
  `sin(30.0_deg)` returns 0.4982.
- `fix16_t::to_string` truncates: 3.5 / -1.25 prints -2.799.

## Updating from Yaul

See `IMPORT.txt` (upstream version, local patches) and `tools/import.py`.

## Licence

Yaul is MIT licensed, see `LICENSE-Yaul.txt`. The local patches and SRL glue files are under
the same licence.
