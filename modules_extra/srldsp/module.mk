# srldsp: a small language for SCSP-DSP and SCU-DSP programs, as a SaturnRingLib extra module.
#
# In the project makefile:
#   MODULES_EXTRA = srldsp
#
# The module adds the header <srldsp/srldsp.h> and the host tool srldspc, which builds itself on first use (needs a
# host g++ with C++20 and gcc). To turn a source into a header, run:
#   $(SRLDSPC) build src/room.sdsp -o src        # writes room.exb, room.lst and room.sdsp.h
# or list the header as a prerequisite and let the pattern rule below make it:
#   src/main.o: src/room.sdsp.h

SRLDSP_DIR := $(SDK_ROOT)/../modules_extra/srldsp

SRLDSPC := $(SRLDSP_DIR)/tool/srldspc.sh

%.sdsp.h: %.sdsp
	$(SRLDSPC) build $< -o $(dir $<)
