// SCU DSP: decoder, listing text, checker and simulator.
// The simulator is written from the SEGA SCU User's Manual (instruction list) and from the behaviour winder.asm depends on;
// it is not a port of another emulator and is validated only against winder and the SEGA udiv sample (see docs/scu-sim.md).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "diag.hpp"

namespace srldsp::scu {

constexpr int kProgWords = 256;
constexpr int kBankWords = 64;

enum class Kind { Op, Mvi, Dma, Jmp, Btm, Lps, End, Endi, Bad };

struct Insn {
    Kind kind = Kind::Bad;
    bool transfersControl = false;   // jmp, btm, mvi ...,pc: runs one more instruction, then jumps
    bool hasTarget = false;          // jmp and mvi imm,pc with a constant target
    int target = 0;
    bool dmaToProgram = false;
    bool dmaCountImm = false;
    int dmaCount = 0;
};

Insn decode(uint32_t word);

// Text in scu-dsp-asm syntax; assembling it gives back the same word. Invalid words give "; invalid 0x...".
std::string disasm(uint32_t word);

struct CheckOptions {
    int maxWords = kProgWords;
};

// `at(i)` gives the source position of word i for messages (line 0 if unknown).
void check(const std::vector<uint32_t> &words, Diags &diags, const std::vector<Loc> &at, const CheckOptions &opt = {});

// ---- simulator -------------------------------------------------------------------------------------------------

struct Region {
    uint32_t base = 0;                // byte address
    std::vector<uint8_t> bytes;       // big-endian words, like the SH-2 sees them
};

struct Result {
    bool ok = false;                  // false: see error
    std::string error;
    std::vector<std::string> notes;   // behaviour the model does not cover and the program used anyway
    uint64_t instructions = 0;        // one per word executed (the delay slot and loop bodies included)
    uint64_t dmaWords = 0;
    bool endi = false;                // stopped by ENDI (the end interrupt would have fired)
};

class Sim {
public:
    Sim();
    void load(const std::vector<uint32_t> &words);   // program RAM, rest zero
    void reset();                                    // registers, RAM banks and flags to zero, PC to 0
    Region &addRegion(uint32_t base, uint32_t bytes);
    // Runs from PC until END/ENDI or maxInstructions words.
    Result run(uint64_t maxInstructions);

    uint32_t ram[4][kBankWords] = {};
    uint8_t ct[4] = {};
    uint8_t pc = 0, top = 0;
    uint16_t lop = 0;
    int32_t rx = 0, ry = 0;
    int64_t p = 0, ac = 0, alu = 0;                  // p, ac, alu: 48-bit values kept sign-extended
    uint32_t ra0 = 0, wa0 = 0;                       // word addresses (byte address >> 2)
    bool fz = false, fs = false, fc = false, ft0 = false;

    bool readWord(uint32_t byteAddr, uint32_t &out) const;
    bool writeWord(uint32_t byteAddr, uint32_t v);

private:
    uint32_t prog_[kProgWords] = {};
    std::vector<Region> regions_;
    struct Pending { bool jump = false; uint8_t to = 0; } pending_;
    bool lpsBack_ = false;
    uint8_t lpsAt_ = 0;
    bool step(Result &r);
    bool cond(uint32_t w) const;
};

} // namespace srldsp::scu
