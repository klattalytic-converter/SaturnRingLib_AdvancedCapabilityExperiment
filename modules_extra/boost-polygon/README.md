# boost-polygon

Boost.Polygon 1.93.0 as a SaturnRingLib extra module. Headers only: nothing is compiled except your own code.

- What it does: boolean operations (union, intersection, difference, xor), resizing, point-in-polygon and other
  queries on planar polygons with integer coordinates. Upstream: https://github.com/boostorg/polygon (Lucanus
  Simonson, Andrii Sydorchuk).
- What is in `INC/`: the 53 Polygon headers and the 9 Boost.Config headers that `#include <boost/polygon/polygon.hpp>`
  opens with the SRL compiler flags, and `srl_boost_config.hpp` and `srl_boost_stdio.h`. No other Boost library is needed.
  `BOOST_VERSION.txt` lists the sources, the headers left out and how the list was made. Every Boost file is
  byte-identical to upstream.
- Replaces the earlier `modules_extra/boost` (an umbrella of seven Boost libraries). Its other libraries, and the
  boost_srl_support.cxx and SGL macro patch they needed, are not part of this module: nothing here uses them.

## Needs

- SRL with its default C++23 flags (no exceptions, no RTTI). The containers inside Polygon (`std::vector`, `std::map`,
  `std::set`, `std::list`) allocate with `operator new`, so they use the SRL heap.
- `module.mk` adds three things to the project: `-DBOOST_USER_CONFIG="srl_boost_config.hpp"`, an
  `-include srl_boost_stdio.h`, and `-lstdc++ -lm` on the link line.
  - The `-include` is required. Polygon includes `<string>` and `<iostream>`, libstdc++'s `<cstdio>` does
    `#include <stdio.h>`, and SRL's `modules/dummy/stdio.h` (it only defines `printf`) is found before newlib's, so
    without it compilation stops with `error: 'FILE' has not been declared in '::'`. `INC/srl_boost_stdio.h` holds
    only `#include_next <stdio.h>`. The module's `INC` comes after `modules/dummy` in the include path, so the search
    continues into the compiler's own folders and newlib's `stdio.h` is read first.
  - `-lstdc++`: the red-black tree and list code (`tree.o`, `list.o` of libstdc++.a) behind `std::map`, `std::set` and
    `std::list`. The sample needs it.
  - `-lm`: `resize` and `bloat` of a `polygon_set_data`, `euclidean_distance`, `perimeter` and the segment and
    rectangle distances call `sqrt`, `floor`, `sin`, `cos`, `atan2`. The sample does not use them and does not link
    anything from libm; a library archive costs nothing when it is not referenced.

## Enable

1. The folder stays at `<SRL>/modules_extra/boost-polygon`.
2. In the project makefile: `MODULES_EXTRA = boost-polygon`
3. `#include <boost/polygon/polygon.hpp>`. It can come before or after `<srl.hpp>`.

## Use

```cpp
#include <srl.hpp>
#include <vector>
#include <boost/polygon/polygon.hpp>

namespace gtl = boost::polygon;
using namespace boost::polygon::operators;

typedef gtl::point_data<int> Point;
typedef gtl::polygon_data<int> Polygon;
typedef gtl::polygon_set_data<int> PolygonSet;

const Point squareA[4] = { Point(0, 0), Point(0, 40), Point(40, 40), Point(40, 0) };
const Point squareB[4] = { Point(20, 20), Point(20, 60), Point(60, 60), Point(60, 20) };
Polygon a, b;
gtl::set_points(a, squareA, squareA + 4);
gtl::set_points(b, squareB, squareB + 4);
PolygonSet setA, setB;
setA += a;
setB += b;

PolygonSet both = setA | setB;              // also: & (intersection)  - (difference)  ^ (xor)
std::vector<Polygon> outlines;
both.get(outlines);                         // polygons with holes: get a std::vector<gtl::polygon_with_holes_data<int>>
int area = static_cast<int>(gtl::area(both));
bool inside = gtl::contains(a, Point(30, 30));   // a point on the border counts as inside
```

- `polygon_set_data<int>::get()` returns closed rings: the first point is repeated as the last one (the union above
  gives 9 points for 8 corners). `polygon_90_set_data<int>::get()` does not repeat it.
- For `int` coordinates Polygon's `area_type` and `coordinate_distance` are `long double` (`isotropy.hpp`,
  `coordinate_traits<int>`), so `gtl::area()` and `gtl::euclidean_distance()` return a `long double`. On the SH-2 that
  is an 8-byte software floating point type, the same as `double`.
- `Samples/Modules - Boost Polygon/src/main.cxx` has a complete example: union, intersection and difference of two
  squares, union and intersection of two triangles with a 45 degree edge, and point-in-polygon tests.

## Limits

- Operations on `polygon_45_set_data` and `polygon_45_data` (the 45-degree specialisation) do not compile. Their
  boolean code uses `try`/`catch` and `throw` (`polygon_45_set_data.hpp:1581`, `:1702`, `boolean_op_45.hpp:819`), and
  GCC with `-fno-exceptions` stops when one is instantiated: `polygon_45_set_data.hpp:1583:9: error: exception
  handling disabled, use '-fexceptions' to enable`. Use `polygon_set_data` (any angle) or `polygon_90_set_data`
  (axis-parallel edges only). Including the headers is fine.
- The arbitrary-angle code uses `double` and `long double` in places, which is software floating point on the SH-2.
  The sample links libgcc's double-precision routines (`_mul_df`, `_div_df`, `_addsub_df` and others). Speed is not
  measured.
- Voronoi diagrams (`voronoi*.hpp`), `gtl.hpp` and `gmp_override.hpp` are not included, see `BOOST_VERSION.txt`.
- `assert()` inside Polygon does nothing, because SRL's `modules/dummy/assert.h` defines it as a no-op.
- `-DBOOST_POLYGON_NO_DEPS` makes Polygon independent of Boost.Config (tried with a compile of the full-API test,
  no `boost/config` headers on the include path, no errors). It is not used here.

## Size

`sh2eb-elf-size` of the linked ELF (`make compile_objects`, same result with and without `DEBUG=1`), compared with a
sample that only initialises SRL and prints one line:

| | text | data | bss |
|---|---|---|---|
| minimal SRL sample | 65648 | 1064 | 273712 |
| `Samples/Modules - Boost Polygon` | 152892 | 1064 | 284768 |
| difference | +87244 | 0 | +11056 |

The test listed under Verification links to text 274112 (it also pulls in libm). The module folder is 1.4 MB on
disk (62 Boost headers).

## Verification

Toolchain: GCC 14.2.0 `sh2eb-elf`, flags from `saturnringlib/shared.mk`.

- Compiled and linked: `Samples/Modules - Boost Polygon` (`make all`, bin/cue built), and a test that uses
  `polygon_set_data`, `polygon_90_set_data`, `rectangle_data`, the boolean operators, `grow_and`, `shrink`, `bloat`,
  `resize`, `scale_up`, `scale_down`, `move`, `contains`, `winding`, `perimeter` and the distance functions (that
  test file is not shipped). Not compiled: anything on `polygon_45_set_data`, see Limits.
- Ran in Yabause 0.9.15 (headless, built-in HLE BIOS, `tools/scripts/run_headless.sh`, screenshot 8 s after start).
  The sample printed the expected numbers, checked by hand and by a PC build of the same code:
  squares union `polys=1 verts=8 area=2800`, intersection `1 / 4 / 400`, A-B `1 / 6 / 1200`; triangles union
  `1 / 7 / 3400`, intersection `1 / 3 / 200`; point tests `30,30 in A=1 B=1  50,50 in A=0`, `40,10 on A edge=1`,
  `10,10 in C=1 D=0`; last line `checks failed: 0`.
- Not run on real hardware. Heap use and run time were not measured. The other functions of the full-API test were
  linked, not run.

## Licence

Boost Software License 1.0 (`LICENSE_1_0.txt`). The Polygon headers carry "Copyright 2008 Intel Corporation" and the
Boost licence notice.
