// srldspc commands for the SCU dialect.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "udsp.hpp"

namespace srldsp {

struct ScuArgs {
    std::string cmd, file, output;
    udsp::Defines defs;
    bool quiet = false;
    std::vector<std::string> loads;   // ADDR:FILE  copied into the simulated memory before the run
    std::vector<std::string> dumps;   // ADDR:BYTES:FILE  written after the run
    std::vector<std::string> rams;    // BANK:START:COUNT  data RAM words printed after the run
    uint32_t memBase = 0x06000000u, memSize = 0x100000u;
    uint64_t maxSteps = 10000000;
};

// .udsp and .asm sources, and .bin word files for disasm.
bool isScuFile(const std::string &path);
int scuMain(const ScuArgs &a);

} // namespace srldsp
