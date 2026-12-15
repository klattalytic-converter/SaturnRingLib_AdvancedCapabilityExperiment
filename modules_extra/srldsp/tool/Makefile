# Host build of srldspc. Needs g++ 11 or newer (C++20) and gcc. No libraries.
# The SCSP model is shared with avr's tests: ../../avr/test/scspdsp_sim.c (BSD-3, see its NOTICE.md).
CXX ?= g++
CC  ?= gcc
OUT ?= build
SIM := ../../avr/test

CXXFLAGS ?= -O2
CXXFLAGS += -std=c++20 -Wall -Wextra -I$(SIM)
CFLAGS   ?= -O2
CFLAGS   += -std=c11 -Wall -Wextra

OBJS := $(OUT)/lexer.o $(OUT)/scsp.o $(OUT)/kernel_scsp.o $(OUT)/wav.o $(OUT)/run_scsp.o $(OUT)/main.o $(OUT)/scspdsp_sim.o

$(OUT)/srldspc: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS)

$(OUT)/%.o: %.cpp $(wildcard *.hpp) | $(OUT)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(OUT)/scspdsp_sim.o: $(SIM)/scspdsp_sim.c $(SIM)/scspdsp_sim.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OUT):
	mkdir -p $(OUT)

clean:
	rm -rf $(OUT)

.PHONY: clean
