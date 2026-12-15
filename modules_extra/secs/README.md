# secs

SECS (Small Entity Component System) as a SaturnRingLib extra module. Header only.

- Upstream: https://github.com/robertoduarte/SECS, MIT licence, copyright 2025 Roberto Daniel Alves Duarte.
  The copy here comes from the `SECS-main` zip supplied for this project (no version tag).
- It is an archetype-based ECS: every combination of component types gets its own set of arrays, and an
  entity is a row in those arrays, reached through a small versioned handle (`SECS::EntityReference`).

## Needs

- SRL with its default C++23 flags (no exceptions, no RTTI). Nothing else.
- The SRL heap. Component arrays use `new[]`; the row index list uses `SRL::Memory::HighWorkRam::Realloc`.

## Enable

1. The folder stays at `<SRL>/modules_extra/secs`.
2. In the project makefile: `MODULES_EXTRA = secs`
3. `#include <secs.hpp>` after `<srl.hpp>`, from one `.cxx` file only (see Limits).

## Use

Lambda parameters must be pointers.

```cpp
#include <srl.hpp>
#include <secs.hpp>

struct Position { int16_t x, y; };
struct Velocity { int16_t dx, dy; };

auto ball = SECS::World::CreateEntity([](Position* p, Velocity* v) { *p = {2, 22}; *v = {1, 0}; });

SECS::World::EntityIterator it;   // visits every entity that has at least these components
it.Iterate([](Position* p, Velocity* v) { p->x += v->dx; p->y += v->dy; });

bool alive = ball.Access([](Position* p) { /* use p */ });   // false once destroyed
ball.Destroy();
```

`CreateEntity<Position, Velocity>()` creates an entity with uninitialised components; fill them in with `Access()`.
`Samples/Modules - SECS/src/main.cxx` has a complete example.

## Limits and upstream problems

- One translation unit. Component ids come from a counter that advances in order of first use inside each
  translation unit. Two files that touch the components in a different order get different ids for the same
  type. Checked with the SRL compiler: `Position` was 0 and `Velocity` 1 in one file, the other way round in the
  other. Keep all SECS code in one `.cxx`, or fix the order in one shared header.
- At most 32 component types in a program (the id mask is a `size_t`, 32 bits on the SH-2). Entity indices are
  16 bit, so about 65 000 live entities at most.
- The examples in upstream's `README.md` and `USAGE_EXAMPLES.md` take references (`[](Position& p)`). That does
  not compile: `incomplete type 'LambdaTraits' used in nested name specifier`. Use pointers.
- `Access()` does not notice a component type the entity lacks. The lambda gets a non-null pointer into the
  wrong array. Cause: `internalIndex[MaxComponentTypes] = { Unused }` in `Archetype.hpp` only sets element 0.
  Not patched.
- A copy of an `EntityReference` stays valid after the original calls `Destroy()` when that entity was the last
  row of its archetype (`RemoveRow` skips `Release()` then). The handle that called `Destroy()` is invalidated.
  Not patched.
- Not thread safe.

The last two were reproduced on x86-64 and on the SH-2 build (see Verification).

## Changes from upstream

`secs-srl.patch` (apply with `patch -p1` to a copy of upstream's `secs.hpp` and `impl/`) creates
`INC/secs_srl.hpp` and edits `INC/impl/Archetype.hpp` in one place. Every other file is identical to upstream.

- `Archetype.hpp` includes `secs_srl.hpp` first. That pulls in `srl_memory.hpp`, which supplies the
  `std::__throw_*` stubs `<vector>` needs without exceptions, and declares C `realloc()`, which SGL's
  `stdlib.h` does not. Upstream did not compile when `secs.hpp` came before `srl.hpp`
  (`error: 'realloc' was not declared in this scope`).
- `realloc()` itself is unchanged: SRL's `modules/sgl/SRC/srl_malloc.cxx` defines it on the SRL heap, the same
  heap as `new[]`.

## Verification

Toolchain: GCC 14.2.0 `sh2eb-elf`, flags from `saturnringlib/shared.mk`. Last checked with `Samples/Modules - SECS`.

- Compiled: yes, with `srl.hpp` first and with `secs.hpp` first. The sample's object has an undefined `realloc`;
  in the linked ELF it is the one in `srl_malloc.o` (link map).
- Linked: yes, `Samples/Modules - SECS` (`make compile_objects DEBUG=1`).
- Ran on a PC (x86-64, g++ 13.3): the sample's `main.cxx` and a behaviour test (create, iterate, `Access`,
  `Destroy`, growth to 101 entities), with a stand-in `srl.hpp` that prints the debug text screen.
- Ran under QEMU (`qemu-sh4eb -cpu sh7750r`, user mode) as SH-2 machine code built with the SRL flags and the same
  stand-in `srl.hpp`, newlib's `malloc` standing in for the SRL heap: the sample's screen dump and the behaviour
  test match the PC run, including both upstream bugs above. `MaxComponentTypes` is 32 there, 64 on the PC.
- Component ids differ between translation units: compiled with the SRL compiler, two test files that touch
  `Position` and `Velocity` in opposite order gave `Position` id 0 in one and 1 in the other (compiler assembly
  output).
- Ran in Yabause 0.9.15 (headless, built-in HLE BIOS, `tools/scripts/run_headless.sh`, 8 s after start):
  `Samples/Modules - SECS` shows "secs 3 entities, 1 with Health", later "secs hero destroyed, Access = 0" and
  "checks failed: 0", with two moving markers. That run used the SRL TLSF heap and the SH-2 global constructors.
- Not run on real hardware.

## Licence

MIT, see `LICENSE` (upstream text, unchanged).
