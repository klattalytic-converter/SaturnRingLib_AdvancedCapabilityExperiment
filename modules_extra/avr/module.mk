# libavr (SCSP DSP vertex transform) as a SaturnRingLib extra module: MODULES_EXTRA = avr.
# Engine 2 (default) uses only the SCSP DSP and a sound RAM window. Engine 1 owns the whole SCSP (own 68K program,
# timers A/B, all of sound RAM).

AVR_DIR := $(SDK_ROOT)/../modules_extra/avr

# AVR_ENGINE = 2 (default): no 68K program. libavr uses the SCSP DSP and one 128 KB window of sound RAM (AVR_WINDOW_BASE),
# and works beside a sound driver (the SGL driver, calypone). AVR_ENGINE = 1: the old design with its own 68K timer
# program, all of sound RAM and the SCSP; it cannot run beside a sound driver.
AVR_ENGINE ?= 2

ifeq ($(strip $(AVR_ENGINE)),1)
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

CCFLAGS += -DAVR_ENGINE=1 -DSRL_SCSP_OWNER_AVR=1 -DAVR_RING_RBL=$(strip $(AVR_RING_RBL))

MODULE_SOURCES += $(AVR_DIR)/src/avr_dsp_program.c \
                  $(AVR_DIR)/src/avr_dsp_user.c \
                  $(AVR_DIR)/src/avr_init.c \
                  $(AVR_DIR)/src/avr_buffer.c \
                  $(AVR_DIR)/src/avr_exec.c \
                  $(AVR_DIR)/src/avr_math.c \
                  $(AVR_DIR)/src/avr_68k_data.S

# avr_68k_data.S finds bin/avr_68k.bin through this path.
MODULE_EXTRA_INC += -I$(AVR_DIR)

# avr_68k_data.S is assembled at link time by the compiler driver, which does not pass -I to the
# assembler, so .incbin "bin/avr_68k.bin" is not found without this.
SRL_CUSTOM_LDFLAGS += -Wa,-I$(AVR_DIR)
else ifeq ($(strip $(AVR_ENGINE)),2)
# The DSP is the only shared resource: two modules that both load DSP programs fail at make time.
ifneq ($(strip $(SRL_SCSP_DSP_OWNER)),)
    $(error avr: the SCSP DSP is already claimed by module '$(strip $(SRL_SCSP_DSP_OWNER))')
endif
SRL_SCSP_DSP_OWNER := avr

# Byte offset of the 128 KB window in sound RAM, a multiple of 0x2000. It must not overlap the sound driver's data.
AVR_WINDOW_BASE ?= 0x5E000

CCFLAGS += -DAVR_ENGINE=2 -DSRL_SCSP_DSP_OWNER_AVR=1 -DAVR_WINDOW_BASE=$(strip $(AVR_WINDOW_BASE))u

MODULE_SOURCES += $(AVR_DIR)/src/avr_dsp_program.c \
                  $(AVR_DIR)/src/avr_geo2.c \
                  $(AVR_DIR)/src/avr_kernel.c \
                  $(AVR_DIR)/src/avr2.c \
                  $(AVR_DIR)/src/avr_math.c

MODULE_EXTRA_INC += -I$(AVR_DIR)
else
    $(error avr: AVR_ENGINE must be 1 or 2)
endif
