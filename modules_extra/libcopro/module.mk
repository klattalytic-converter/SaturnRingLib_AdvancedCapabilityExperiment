# libcopro as a SaturnRingLib extra module: enable it with MODULES_EXTRA = libcopro.
#
# SRL compiles MODULE_SOURCES with the project and adds INC/ to the include path. data/COPRO.ENC
# (the disc extension) is copied to cd/data, so it lands in the disc's root directory.

LIBCOPRO_DIR := $(SDK_ROOT)/../modules_extra/libcopro

# SH-1 module packages linked into the game (all six by default, about 37 KB). A project can list
# only the ones it uses: physics (Copro::Physics), audio (Copro::Echo), r3d (Copro::Renderer3D),
# geo (Copro::Geometry), fluid (Copro::Fluid), bench (Copro::Bench).
LIBCOPRO_MODULES ?= physics audio r3d geo fluid bench

MODULE_SOURCES += $(LIBCOPRO_DIR)/src/copro.c \
                  $(LIBCOPRO_DIR)/src/copro_saturn.c \
                  $(LIBCOPRO_DIR)/src/copro_r3d.c \
                  $(LIBCOPRO_DIR)/src/copro_geo.c \
                  $(LIBCOPRO_DIR)/src/bench_core.c \
                  $(foreach m,$(LIBCOPRO_MODULES),$(LIBCOPRO_DIR)/src/$(m)_module_pkg.c)

# The disc header patch (tools/add_extension.py) runs after SRL made the ISO and before SRL turns
# it into the raw .bin/.cue, so SRL's own .cue and the extra $(CD_NAME)-copro.cue both carry it.
# Set LIBCOPRO_PATCH_DISC = 0 in the project makefile to skip it (the disc then has no extension).
LIBCOPRO_PATCH_DISC ?= 1

ifdef OS
LIBCOPRO_PYTHON ?= python
else
LIBCOPRO_PYTHON ?= $(firstword $(shell command -v python3 2>/dev/null) $(shell command -v python 2>/dev/null))
endif

.PHONY: libcopro_disc libcopro_clean

ifeq ($(strip $(LIBCOPRO_PATCH_DISC)),1)
create_bin_cue: libcopro_disc
endif

libcopro_disc: create_iso
ifeq ($(strip $(LIBCOPRO_PYTHON)),)
	$(error libcopro: python3 is needed to write the disc extension fields into $(BUILD_ISO); install it or set LIBCOPRO_PATCH_DISC = 0)
else
	"$(LIBCOPRO_PYTHON)" -I "$(LIBCOPRO_DIR)/tools/add_extension.py" "$(BUILD_ISO)"
endif

clean: libcopro_clean

libcopro_clean:
	rm -f "$(BUILD_DROP)/$(CD_NAME)-copro.cue"
