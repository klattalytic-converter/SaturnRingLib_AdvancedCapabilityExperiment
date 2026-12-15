# SECS (Small Entity Component System) as a SaturnRingLib extra module. Header-only.
#
# Copy this folder to <SRL>/modules_extra/secs, then in your project's makefile:
#   MODULES_EXTRA = secs
# shared.mk adds INC/ to the include path, so `#include <secs.hpp>` works. There is nothing
# to compile. See README.md for the limits (one translation unit, 32 component types).

SECS_DIR := $(SDK_ROOT)/../modules_extra/secs
