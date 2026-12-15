# libavr (SCSP DSP vertex transform) as a SaturnRingLib extra module: MODULES_EXTRA = avr.
# libavr owns the SCSP: it loads its own 68K program, clears sound RAM and uses the SCSP DSP,
# SCSP timers A/B and the sound CPU interrupt registers.

AVR_DIR := $(SDK_ROOT)/../modules_extra/avr

# The guards below are skipped for clean goals, so clean works even when they would fail.
ifeq ($(filter clean clean-preserve-audio,$(MAKECMDGOALS)),)
ifeq ($(strip $(SRL_USE_SGL_SOUND_DRIVER)),1)
    $(error avr: set SRL_USE_SGL_SOUND_DRIVER = 0, the SGL sound driver also needs the 68K and sound RAM)
endif
ifneq ($(strip $(SRL_SCSP_OWNER)),)
    $(error avr: the SCSP is already claimed by module '$(strip $(SRL_SCSP_OWNER))')
endif
endif
# Claim the SCSP. A second module that claims it too fails at make time.
SRL_SCSP_OWNER := avr

# Ring size: 0 = 2 x 16 KB, 1 = 2 x 32 KB, 2 = 2 x 64 KB, 3 = 2 x 128 KB of sound RAM.
AVR_RING_RBL ?= 2

CCFLAGS += -DSRL_SCSP_OWNER_AVR=1 -DAVR_RING_RBL=$(strip $(AVR_RING_RBL))

MODULE_SOURCES += $(AVR_DIR)/src/avr_dsp_program.c \
                  $(AVR_DIR)/src/avr_dsp_user.c \
                  $(AVR_DIR)/src/avr_init.c \
                  $(AVR_DIR)/src/avr_buffer.c \
                  $(AVR_DIR)/src/avr_exec.c \
                  $(AVR_DIR)/src/avr_68k_data.S

# avr_68k_data.S finds bin/avr_68k.bin through this path.
MODULE_EXTRA_INC += -I$(AVR_DIR)

# avr_68k_data.S is assembled at link time by the compiler driver, which does not pass -I to the
# assembler, so .incbin "bin/avr_68k.bin" is not found without this.
SRL_CUSTOM_LDFLAGS += -Wa,-I$(AVR_DIR)
