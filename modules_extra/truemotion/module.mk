# Duck TrueMotion S movie player as a SaturnRingLib extra module: MODULES_EXTRA = truemotion.
# lib/LIBDXL.A and lib/LIBHFB.A come from the Duck TrueMotion S SDK, (c) 1994-95 The Duck Corporation (see README.md, Licence).
# Movie audio is a client of the SGL sound driver (SND_StartPcm on one PCM stream), so the driver must be loaded.

TRUEMOTION_DIR := $(SDK_ROOT)/../modules_extra/truemotion

ifeq ($(filter clean clean-preserve-audio,$(MAKECMDGOALS)),)
ifneq ($(strip $(SRL_USE_SGL_SOUND_DRIVER)),1)
    $(error truemotion: set SRL_USE_SGL_SOUND_DRIVER = 1, movie audio uses the SGL driver PCM streams)
endif
ifneq ($(strip $(SRL_SCSP_OWNER)),)
    $(error truemotion: the SCSP is claimed by module '$(strip $(SRL_SCSP_OWNER))', but movie audio needs the SGL sound driver)
endif
endif

# PCM stream of the SGL driver (0..7) and sound RAM offset of the PCM ring (16-byte aligned).
# 16-bit stereo uses 4 x 0xB000 bytes from the ring offset. The default 0x20000 lies in BOOTSND.MAP's
# unused tone bank 1 area; it collides with CUSTOM.MAP (SEQ support), so pick a free range there.
TRUEMOTION_PCM_STREAM ?= 6
TRUEMOTION_PCM_RING ?= 0x20000

ifeq ($(strip $(SRL_ENABLE_AUDIO_SEQ_SUPPORT)),1)
ifeq ($(strip $(TRUEMOTION_PCM_RING)),0x20000)
ifeq ($(filter clean clean-preserve-audio,$(MAKECMDGOALS)),)
    $(error truemotion: SRL_ENABLE_AUDIO_SEQ_SUPPORT = 1 loads CUSTOM.MAP over sound RAM 0x0C000-0x7367F; set TRUEMOTION_PCM_RING to a free range)
endif
endif
endif

CCFLAGS += -DSRL_MODULE_TRUEMOTION=1 \
           -DTRUEMOTION_PCM_STREAM=$(strip $(TRUEMOTION_PCM_STREAM)) \
           -DTRUEMOTION_PCM_RING=$(strip $(TRUEMOTION_PCM_RING))

MODULE_SOURCES += $(TRUEMOTION_DIR)/src/tm_file.c \
                  $(TRUEMOTION_DIR)/src/tm_mem.c \
                  $(TRUEMOTION_DIR)/src/tm_audio.c \
                  $(TRUEMOTION_DIR)/src/tm_player.c \
                  $(TRUEMOTION_DIR)/src/tm_srl.cxx

# LIBDXL needs DMA_ScuMemCopy from LIBSGL.A, which comes earlier on the link line, so LIBSGL.A is listed again.
LIBS += $(TRUEMOTION_DIR)/lib/LIBHFB.A $(TRUEMOTION_DIR)/lib/LIBDXL.A $(SGLLDIR)/LIBSGL.A
