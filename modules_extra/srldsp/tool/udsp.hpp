// The SCU dialect (.udsp): constants and asm { } blocks in scu-dsp-asm syntax. Plain .asm files are accepted too.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "diag.hpp"

namespace srldsp::udsp {

using Defines = std::map<std::string, double>;

struct Const {
    std::string name;
    int64_t value = 0;
    int line = 0;
};

struct Program {
    std::string name;                // file stem
    std::string asmSource;           // what the assembler saw: same line numbers as the .udsp file
    std::vector<Const> consts;
    std::vector<uint32_t> words;
    std::vector<int> lines;          // source line of each word
};

// Parses (or, for a plain .asm, takes the text as it is), assembles and checks. Errors and warnings go to `diags`.
bool compile(const std::string &src, bool plainAsm, const std::string &name, const Defines &defs, Diags &diags, Program &out);

std::string listing(const Program &p);
std::string header(const Program &p, const std::string &fileName);

} // namespace srldsp::udsp
