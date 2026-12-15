# scudsp: fixed-point format selection and SCU-DSP helpers as a SaturnRingLib extra module.
#
# In the project makefile:
#   MODULES_EXTRA = scudsp
#   SRL_FIXED_FORMAT = 16.16     # optional, this is the default
#
# SRL_FIXED_FORMAT is integer bits . fraction bits, and the two always add up to 32. Accepted spellings:
# 28.4 4.28 16.16 24.8 8.24 30.2 2.30, with or without a leading Q, with . or _ between the numbers
# (Q16_16 and 16.16 are the same). The module turns it into:
#   -DSCUDSP_FIXED_FRAC_BITS=<fraction bits>   for C and C++ (see INC/scudsp/fixed.hpp)
#   SCUDSP_FRAC_BITS                           a make variable, for assembling SCU-DSP programs with the same format

SCUDSP_DIR := $(SDK_ROOT)/../modules_extra/scudsp

SCUDSP_FORMATS := 28.4 4.28 16.16 24.8 8.24 30.2 2.30
SCUDSP_FORMAT  := $(subst _,.,$(subst Q,,$(strip $(if $(strip $(SRL_FIXED_FORMAT)),$(SRL_FIXED_FORMAT),16.16))))

ifeq ($(filter $(SCUDSP_FORMAT),$(SCUDSP_FORMATS)),)
    $(error scudsp: SRL_FIXED_FORMAT '$(strip $(SRL_FIXED_FORMAT))' is not one of: $(SCUDSP_FORMATS))
endif

SCUDSP_INT_BITS  := $(word 1,$(subst ., ,$(SCUDSP_FORMAT)))
SCUDSP_FRAC_BITS := $(word 2,$(subst ., ,$(SCUDSP_FORMAT)))

CCFLAGS += -DSCUDSP_FIXED_FRAC_BITS=$(SCUDSP_FRAC_BITS)

# Assembler for SCU-DSP programs (host tool, builds on first use): $(SCUDSP_ASM) [-s] in.asm out
SCUDSP_ASM := $(SCUDSP_DIR)/tools/scudsp-asm.sh
