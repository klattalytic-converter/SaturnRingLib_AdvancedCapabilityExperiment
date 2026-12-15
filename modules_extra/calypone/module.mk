# CalyPonè (ponèSound with Tethys driver additions) as a SaturnRingLib extra module: MODULES_EXTRA = calypone.
# CalyPonè owns the SCSP: it loads its own 68K program (data/SDRV.BIN, copied to the disc root),
# clears sound RAM and uses every SCSP slot, the SCSP DSP and the master volume register.
# Streaming (calypone/pcmstm.h) needs SRL_MAX_CD_BACKGROUND_JOBS = 2 or more.

CALYPONE_DIR := $(SDK_ROOT)/../modules_extra/calypone

ifeq ($(filter clean clean-preserve-audio,$(MAKECMDGOALS)),)
ifeq ($(strip $(SRL_USE_SGL_SOUND_DRIVER)),1)
    $(error calypone: set SRL_USE_SGL_SOUND_DRIVER = 0, the SGL sound driver also needs the 68K and sound RAM)
endif
ifneq ($(strip $(SRL_SCSP_OWNER)),)
    $(error calypone: the SCSP is already claimed by module '$(strip $(SRL_SCSP_OWNER))')
endif
endif
SRL_SCSP_OWNER := calypone

CCFLAGS += -DSRL_SCSP_OWNER_CALYPONE=1

MODULE_SOURCES += $(CALYPONE_DIR)/src/pcmsys.c \
                  $(CALYPONE_DIR)/src/pcmstm.c \
                  $(CALYPONE_DIR)/src/calypone_srl.cxx
