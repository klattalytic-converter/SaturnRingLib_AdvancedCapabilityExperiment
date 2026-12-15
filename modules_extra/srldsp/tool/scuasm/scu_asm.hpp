// Thin wrapper over the scu-dsp-asm library (modules_extra/scudsp/tools/scu-dsp-asm, buhman, see scudsp/NOTICE.md).
// Kept in its own directory because the assembler has headers named lexer.hpp and parser.hpp too.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace srldsp {

// Assembles scu-dsp-asm source. On failure returns false and fills `errors` with the assembler's messages
// ("[line N col M] error at 'x': text", lines count from 1 in `source`).
// `lines`, if given, receives the source line of each word.
bool scuAssemble(const std::string &source, std::vector<uint32_t> &words, std::string &errors, std::vector<int> *lines = nullptr);

} // namespace srldsp
