# Boost.Polygon 1.93.0, headers only. In the project makefile: MODULES_EXTRA = boost-polygon

BOOST_POLYGON_DIR := $(SDK_ROOT)/../modules_extra/boost-polygon

# Do not remove the -include. Polygon includes <string> and <iostream>, libstdc++'s <cstdio> does
# #include <stdio.h>, and SRL's modules/dummy/stdio.h (printf only) is found before newlib's, so FILE and
# the rest are missing. Reading newlib's stdio.h first fixes that.
MODULE_EXTRA_INC += -DBOOST_USER_CONFIG=\"srl_boost_config.hpp\" -include srl_boost_stdio.h

# std::map, std::set and std::list need tree.o and list.o from libstdc++.a; resize, bloat and the
# distance functions need libm. LIBS is linked as COFF, both libraries are ELF.
LIBS += -Wl,-belf32-sh -lstdc++ -lm -Wl,-bcoff-sh
