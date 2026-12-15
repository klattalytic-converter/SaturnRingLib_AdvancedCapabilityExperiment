# Host build of srldspc. Needs g++ 11 or newer (C++20) and gcc. No libraries.
# The SCSP model is shared with avr's tests: ../../avr/test/scspdsp_sim.c (BSD-3, see its NOTICE.md).
CXX ?= g++
CC  ?= gcc
OUT ?= build
SIM := ../../avr/test

CXXFLAGS ?= -O2
CXXFLAGS += -std=c++20 -Wall -Wextra -I$(SIM)
ASMDIR := ../../scudsp/tools/scu-dsp-asm
ASMSRC := lexer parser ast_resolver ast_emitter ast_printer stmt_string
CFLAGS   ?= -O2
CFLAGS   += -std=c11 -Wall -Wextra

OBJS := $(OUT)/lexer.o $(OUT)/scsp.o $(OUT)/kernel_scsp.o $(OUT)/wav.o $(OUT)/run_scsp.o $(OUT)/main.o $(OUT)/scspdsp_sim.o $(OUT)/scu.o $(OUT)/udsp.o $(OUT)/scu_cli.o $(OUT)/scu_asm.o $(addprefix $(OUT)/asm_,$(addsuffix .o,$(ASMSRC)))

$(OUT)/srldspc: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

$(OUT)/%.o: %.cpp $(wildcard *.hpp) | $(OUT)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

# scu-dsp-asm objects: its own headers (lexer.hpp, parser.hpp) must not mix with ours, so they get their own include path
$(OUT)/asm_%.o: $(ASMDIR)/%.cpp $(wildcard $(ASMDIR)/*.hpp) | $(OUT)
	$(CXX) -O2 -std=c++20 -w -I$(ASMDIR) -c -o $@ $<

$(OUT)/scu_asm.o: scuasm/scu_asm.cpp scuasm/scu_asm.hpp $(wildcard $(ASMDIR)/*.hpp) | $(OUT)
	$(CXX) -O2 -std=c++20 -w -I$(ASMDIR) -c -o $@ $<

$(OUT)/scspdsp_sim.o: $(SIM)/scspdsp_sim.c $(SIM)/scspdsp_sim.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT):
	mkdir -p $(OUT)

clean:
	rm -rf $(OUT)

.PHONY: clean
