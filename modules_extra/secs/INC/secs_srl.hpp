#pragma once

// SRL glue for SECS. This file is not part of upstream SECS.
//
// srl_memory.hpp pulls in srl_base.hpp, which defines the std::__throw_* stubs that
// <vector> and <deque> need when exceptions are off, so it comes before them.
#include <srl_memory.hpp>

// Upstream SECS calls realloc. srl_malloc.cxx provides it and masks interrupts while it runs.
extern "C" void* realloc(void* ptr, size_t size);
