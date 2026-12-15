# softfloat: IEEE-754 single precision for the SH-2 (no FPU) as a SaturnRingLib extra module.
#
# In your project's makefile:
#   MODULES_EXTRA = softfloat
# Optional, before the shared.mk include:
#   SOFTFLOAT_REPLACE_LIBGCC = 0   # keep libgcc's float routines; only the sf32_* / SRL::SoftFloat API is built
#
# With SOFTFLOAT_REPLACE_LIBGCC = 1 (default) this module defines __addsf3, __subsf3, __mulsf3, __divsf3,
# the __*sf2 comparisons, __floatsisf, __floatunsisf, __fixsfsi, __fixunssfsi, __negsf2 and sqrtf, so every
# plain `float` operation in the project uses these routines instead of libgcc's generic fp-bit code.

SOFTFLOAT_DIR := $(SDK_ROOT)/../modules_extra/softfloat
SOFTFLOAT_REPLACE_LIBGCC ?= 1

ifeq ($(strip $(SOFTFLOAT_REPLACE_LIBGCC)),1)
MODULE_SOURCES += $(SOFTFLOAT_DIR)/src/sf32_libgcc.c
else
MODULE_SOURCES += $(SOFTFLOAT_DIR)/src/sf32.c
endif
MODULE_SOURCES += $(SOFTFLOAT_DIR)/src/sf32_text.c
